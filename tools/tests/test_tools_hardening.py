#!/usr/bin/env python3
"""Regression tests for Python tools hardening (stdlib unittest only)."""

from __future__ import annotations

import http.client
import inspect
import json
import os
import shutil
import struct
import sys
import tempfile
import threading
import unittest
import zipfile
from http.server import ThreadingHTTPServer
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(TOOLS_DIR))

import audit_hf162d  # noqa: E402
import build_quest_guidance_db as quest_db  # noqa: E402
import device_annotator  # noqa: E402
import verify_release  # noqa: E402


class DeviceAnnotatorHttpTests(unittest.TestCase):
    def setUp(self) -> None:
        self.tmp = Path(tempfile.mkdtemp(prefix="f2-annotator-test-"))
        self._orig_paths = (
            device_annotator.FEEDBACK_ROOT,
            device_annotator.SHOTS_DIR,
            device_annotator.EXPORTS_DIR,
            device_annotator.SESSION_FILE,
        )
        device_annotator.FEEDBACK_ROOT = self.tmp / "feedback"
        device_annotator.SHOTS_DIR = device_annotator.FEEDBACK_ROOT / "shots"
        device_annotator.EXPORTS_DIR = device_annotator.FEEDBACK_ROOT / "exports"
        device_annotator.SESSION_FILE = device_annotator.FEEDBACK_ROOT / "session.json"
        for d in (device_annotator.SHOTS_DIR, device_annotator.EXPORTS_DIR):
            d.mkdir(parents=True, exist_ok=True)
        self.shots_dir = device_annotator.SHOTS_DIR
        self.exports_dir = device_annotator.EXPORTS_DIR

        self.server = ThreadingHTTPServer(("127.0.0.1", 0), device_annotator.AnnotatorHandler)
        self.port = self.server.server_address[1]
        self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)
        self.thread.start()

    def tearDown(self) -> None:
        self.server.shutdown()
        self.server.server_close()
        self.thread.join(timeout=5)
        (
            device_annotator.FEEDBACK_ROOT,
            device_annotator.SHOTS_DIR,
            device_annotator.EXPORTS_DIR,
            device_annotator.SESSION_FILE,
        ) = self._orig_paths
        shutil.rmtree(self.tmp, ignore_errors=True)

    def request(
        self,
        method: str,
        path: str,
        body: dict | None = None,
        headers: dict | None = None,
        raw_body: bytes | None = None,
    ) -> tuple[int, dict]:
        conn = http.client.HTTPConnection("127.0.0.1", self.port, timeout=10)
        hdrs = dict(headers or {})
        payload = raw_body
        if body is not None:
            payload = json.dumps(body).encode("utf-8")
            hdrs.setdefault("Content-Type", "application/json")
        if method == "POST" and "Host" not in hdrs:
            hdrs["Host"] = f"127.0.0.1:{self.port}"
        conn.request(method, path, body=payload, headers=hdrs)
        try:
            resp = conn.getresponse()
            data = resp.read()
            try:
                parsed = json.loads(data.decode("utf-8"))
            except Exception:
                parsed = {"_raw": data.decode("utf-8", errors="replace")}
            return resp.status, parsed
        finally:
            conn.close()

    def add_session_shot(self, shot_id: str, filename: str) -> None:
        (self.shots_dir / filename).write_bytes(b"\x89PNG\r\n\x1a\nfakepng")
        device_annotator.save_session({"version": 1, "shots": [{"id": shot_id, "filename": filename, "title": filename}]})

    def test_host_origin_and_content_type_guard(self) -> None:
        # Malicious Host header (DNS rebinding) must be rejected on GET.
        status, _ = self.request("GET", "/api/session", headers={"Host": "evil.attacker.example"})
        self.assertEqual(status, 403, f"expected Host check 403, got {status}")

        # Cross-origin POST with text/plain (CORS simple request CSRF) must not clear session.
        self.add_session_shot("s1", "a.png")
        status, _ = self.request(
            "POST",
            "/api/session/clear",
            raw_body=b"{}",
            headers={
                "Host": f"127.0.0.1:{self.port}",
                "Origin": "https://evil.attacker.example",
                "Content-Type": "text/plain",
            },
        )
        self.assertIn(status, (400, 403, 415), f"expected rejection, got {status}")
        self.assertTrue((self.shots_dir / "a.png").is_file(), "CSRF request deleted screenshot")

        # Same-origin JSON POST works normally.
        status, body = self.request("POST", "/api/session/clear", body={}, headers={"Origin": f"http://127.0.0.1:{self.port}"})
        self.assertEqual(status, 200)
        self.assertTrue(body.get("ok"))

    def test_export_shot_rejects_path_traversal_and_absolute_filename(self) -> None:
        secret = self.tmp / "secret.txt"
        secret.write_text("TOP-SECRET-CONTENT", encoding="utf-8")
        _, begun = self.request("POST", "/api/export/begin", body={"sessionNote": "t"})
        self.assertTrue(begun.get("ok"))
        export_id = begun["exportId"]

        for bad_name in (str(secret), "../secret.txt", "sub/inner.png", "..\\secret.txt"):
            status, _ = self.request(
                "POST",
                "/api/export/shot",
                body={"exportId": export_id, "index": 1, "item": {"filename": bad_name}},
            )
            self.assertEqual(status, 400, f"expected 400 for {bad_name!r}, got {status}")

        # Verify no copied secret content appears anywhere in exports dir.
        for p in self.exports_dir.rglob("*"):
            if p.is_file() and p.suffix in (".txt", ".png"):
                self.assertNotIn(b"TOP-SECRET-CONTENT", p.read_bytes())

    def test_export_shot_uses_server_side_session_filename_by_id(self) -> None:
        self.add_session_shot("real-shot", "shot_real.png")
        _, begun = self.request("POST", "/api/export/begin", body={})
        export_id = begun["exportId"]
        status, res = self.request(
            "POST",
            "/api/export/shot",
            body={
                "exportId": export_id,
                "index": 1,
                "item": {"id": "real-shot", "filename": "forged_nonexistent.png", "annotations": []},
            },
        )
        self.assertEqual(status, 200)
        self.assertTrue(Path(res["annotatedPath"]).is_file())
        self.assertTrue(Path(res["annotatedPath"]).read_bytes().startswith(b"\x89PNG"))

    def test_export_chunk_index_validation_and_unique_ids_and_out_of_order_finish(self) -> None:
        self.add_session_shot("s1", "one.png")
        self.add_session_shot("s2", "two.png")
        _, b1 = self.request("POST", "/api/export/begin", body={})
        _, b2 = self.request("POST", "/api/export/begin", body={})
        self.assertNotEqual(b1["exportId"], b2["exportId"], "consecutive begin calls collided on exportId")
        export_id = b1["exportId"]

        for bad_index in (0, -1, True, "2", 100001):
            status, _ = self.request(
                "POST",
                "/api/export/shot",
                body={"exportId": export_id, "index": bad_index, "item": {"id": "s1"}},
            )
            self.assertEqual(status, 400, f"expected 400 for index={bad_index!r}, got {status}")

        # Submit index 2 first, then index 1 (out of order), with annotations.
        status, _ = self.request(
            "POST",
            "/api/export/shot",
            body={
                "exportId": export_id,
                "index": 2,
                "item": {
                    "id": "s2",
                    "screenTag": "second",
                    "width": 1920,
                    "height": 1080,
                    "annotations": [{"x": 10, "y": 10, "w": 20, "h": 20, "comment": "b"}],
                },
            },
        )
        self.assertEqual(status, 200)
        status, _ = self.request(
            "POST",
            "/api/export/shot",
            body={
                "exportId": export_id,
                "index": 1,
                "item": {
                    "id": "s1",
                    "screenTag": "first",
                    "width": 1920,
                    "height": 1080,
                    "annotations": [{"x": 30, "y": 30, "w": 40, "h": 40, "comment": "a"}],
                },
            },
        )
        self.assertEqual(status, 200)

        status, fin = self.request("POST", "/api/export/finish", body={"exportId": export_id})
        self.assertEqual(status, 200)
        self.assertEqual(fin.get("count"), 2)
        exported = json.loads(Path(fin["jsonPath"]).read_text(encoding="utf-8"))
        self.assertEqual([it["screenTag"] for it in exported["items"]], ["first", "second"])

    def test_export_finish_invalid_coordinates_keeps_state_for_retry_and_returns_json_error(self) -> None:
        self.add_session_shot("s1", "one.png")
        _, begun = self.request("POST", "/api/export/begin", body={})
        export_id = begun["exportId"]
        status, _ = self.request(
            "POST",
            "/api/export/shot",
            body={
                "exportId": export_id,
                "index": 1,
                "item": {
                    "id": "s1",
                    "width": 100,
                    "height": 100,
                    "annotations": [{"x": "not-a-number", "y": 0, "w": 10, "h": 10}],
                },
            },
        )
        self.assertEqual(status, 200)

        # finish fails cleanly with JSON (not dropped TCP) and state file survives.
        state_file = self.exports_dir / export_id / ".export_state.json"
        status, body = self.request("POST", "/api/export/finish", body={"exportId": export_id})
        self.assertIn(status, (400, 422, 500))
        self.assertIn("error", body)
        self.assertTrue(state_file.is_file(), "state file deleted despite failed finish")

        # Repair state and finish succeeds.
        meta = json.loads(state_file.read_text(encoding="utf-8"))
        meta["items"][0]["annotations"][0]["x"] = 5
        state_file.write_text(json.dumps(meta), encoding="utf-8")
        status, fin = self.request("POST", "/api/export/finish", body={"exportId": export_id})
        self.assertEqual(status, 200)
        self.assertFalse(state_file.exists())


class QuestDbIniTests(unittest.TestCase):
    def test_parse_ini_sections_has_strict_mode(self) -> None:
        self.assertIn("strict", inspect.signature(quest_db.parse_ini_sections).parameters)

    def test_strict_mode_rejects_duplicate_keys_and_header_junk(self) -> None:
        dup = "[Quest.A]\ngvar=10\ngvar=20\n"
        self.assertEqual(len(quest_db.parse_ini_sections(dup)), 1)  # legacy default unchanged
        with self.assertRaises(ValueError):
            quest_db.parse_ini_sections(dup, strict=True)
        with self.assertRaises(ValueError):
            quest_db.parse_ini_sections("[Quest.A]\nGVar=10\ngvar=20\n", strict=True)
        with self.assertRaises(ValueError):
            quest_db.parse_ini_sections("[Quest.A] trailing junk\ngvar=10\n", strict=True)

    def test_write_quest_guidance_ini_rejects_duplicate_keys(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            shard = Path(td) / "01_test.ini"
            shard.write_text("[Quest.A]\ngvar=10\ngvar=20\n", encoding="ascii")
            out = Path(td) / "out.ini"
            with self.assertRaises(ValueError):
                quest_db.write_quest_guidance_ini(out, [shard])
            self.assertFalse(out.exists(), "corrupt output written despite duplicate keys")

    def test_write_quest_guidance_ini_preserves_bundled_output(self) -> None:
        src_dir = quest_db.QUEST_DB_SRC_DIR
        shards = quest_db.find_quest_shard_files(None)
        self.assertTrue(shards, "no quest shards found")
        with tempfile.TemporaryDirectory() as td:
            out = Path(td) / "quest_guidance.ini"
            count = quest_db.write_quest_guidance_ini(out, shards)
            self.assertEqual(count, 157)
            self.assertEqual(out.read_bytes(), quest_db.BUNDLED_QUESTS_INI.read_bytes())

    def test_custom_out_quests_does_not_target_bundled_portals(self) -> None:
        fn = getattr(quest_db, "resolve_portals_output_path", None)
        self.assertIsNotNone(fn, "resolve_portals_output_path is missing")
        with tempfile.TemporaryDirectory() as td:
            out_q = Path(td) / "sub" / "q.ini"
            target_portals = fn(out_q, None)
            self.assertEqual(target_portals, out_q.parent / "map_portals.dat")
            default_portals = fn(None, None)
            self.assertEqual(default_portals, quest_db.BUNDLED_PORTALS_DAT)


class VerifyReleaseCeParityTests(unittest.TestCase):
    def test_ce_dat_parity_compares_bytes_not_just_nonempty(self) -> None:
        fn = getattr(verify_release, "verify_ce_dat_asset_parity", None)
        self.assertIsNotNone(fn, "verify_ce_dat_asset_parity is missing from verify_release.py")

        with tempfile.TemporaryDirectory() as td:
            src = Path(td) / "ce.dat"
            (src / "fonts").mkdir(parents=True)
            (src / "a.txt").write_bytes(b"hello")
            (src / "fonts" / "f.txt").write_bytes(b"fontbytes")

            apk = Path(td) / "app.apk"
            with zipfile.ZipFile(apk, "w") as zf:
                zf.writestr("assets/ce.dat/a.txt", b"hello")
                zf.writestr("assets/ce.dat/fonts/f.txt", b"fontbytes")

            with zipfile.ZipFile(apk, "r") as zf:
                mismatches = fn(zf, src)
            self.assertEqual(mismatches, [])

            # Modify content but keep same non-zero size and same file name set.
            with zipfile.ZipFile(apk, "w") as zf:
                zf.writestr("assets/ce.dat/a.txt", b"jello")
                zf.writestr("assets/ce.dat/fonts/f.txt", b"fontbytes")
            with zipfile.ZipFile(apk, "r") as zf:
                mismatches = fn(zf, src)
            self.assertIn("assets/ce.dat/a.txt", mismatches)


class AuditDatArchiveTests(unittest.TestCase):
    def _make_dat(self, td: str) -> Path:
        p = Path(td) / "test.dat"
        audit_hf162d.write_dat2(p, {"scripts\\a.int": b"hello world", "data\\b.txt": b"plain text payload"})
        return p

    def test_dat_roundtrip_and_corrupt_bounds_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            p = self._make_dat(td)
            arc = audit_hf162d.DatArchive(p)
            self.assertEqual(arc.read_file("scripts\\a.int"), b"hello world")
            self.assertEqual(arc.read_file("data\\b.txt"), b"plain text payload")

            # Corrupt header file_size field (footer last 4 bytes).
            data = bytearray(p.read_bytes())
            tree_size, file_size = struct.unpack("<II", data[-8:])
            data[-4:] = struct.pack("<I", file_size + 100)
            bad = Path(td) / "bad.dat"
            bad.write_bytes(bytes(data))
            with self.assertRaises((ValueError, OSError, struct.error)):
                audit_hf162d.DatArchive(bad)

            # Corrupt the uncompressed (first sorted) entry real_size to point into tree bytes.
            raw = bytearray(p.read_bytes())
            entry_tree_offset = file_size - tree_size - 8 + 4
            nlen = struct.unpack("<I", raw[entry_tree_offset : entry_tree_offset + 4])[0]
            real_size_pos = entry_tree_offset + 4 + nlen + 1
            orig_real_size = struct.unpack("<I", raw[real_size_pos : real_size_pos + 4])[0]
            raw[real_size_pos : real_size_pos + 4] = struct.pack("<I", orig_real_size + 5000)
            bad2 = Path(td) / "bad2.dat"
            bad2.write_bytes(bytes(raw))
            with self.assertRaises((ValueError, OSError)):
                arc2 = audit_hf162d.DatArchive(bad2)
                first_entry = min(arc2.entries.values(), key=lambda e: e.offset)
                arc2.read_file(first_entry.path.lower())

    def test_write_dat2_is_atomic_and_preserves_existing_on_failure(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            target = Path(td) / "out.dat"
            target.write_bytes(b"ORIGINAL_GOOD_DAT")
            orig_verify = audit_hf162d.verify_dat2_binary_search
            audit_hf162d.verify_dat2_binary_search = lambda _p: (False, "injected self-check failure")
            try:
                with self.assertRaises((RuntimeError, ValueError)):
                    audit_hf162d.write_dat2(target, {"scripts\\ok.int": b"new payload"})
            finally:
                audit_hf162d.verify_dat2_binary_search = orig_verify
            self.assertEqual(target.read_bytes(), b"ORIGINAL_GOOD_DAT")
            leftovers = [x.name for x in target.parent.iterdir() if x.name != "out.dat"]
            self.assertEqual(leftovers, [], f"temporary files left behind: {leftovers}")


if __name__ == "__main__":
    unittest.main(verbosity=2)
