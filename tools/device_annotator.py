#!/usr/bin/env python3
"""
Local Real-Device Screenshot Capture & Region-Annotation Studio for Fallout 2 Handheld.

Zero third-party dependencies (Python 3 standard library only).
Binds strictly to 127.0.0.1 and stores all local captures/exports under
gitignored `device_feedback/` so personal device screenshots never pollute Git.

Usage:
    python -B tools/device_annotator.py
    python -B tools/device_annotator.py --port 8765 --no-open
"""

from __future__ import annotations

import argparse
import base64
import datetime as dt
import hashlib
import json
import mimetypes
import os
import posixpath
import re
import shutil
import socket
import struct
import subprocess
import sys
import threading
import urllib.parse
import uuid
import webbrowser
from http import HTTPStatus
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple


ROOT_DIR = Path(__file__).resolve().parent.parent
TOOLS_DIR = Path(__file__).resolve().parent
UI_HTML_PATH = TOOLS_DIR / "device_annotator_ui.html"
FEEDBACK_ROOT = ROOT_DIR / "device_feedback"
SHOTS_DIR = FEEDBACK_ROOT / "shots"
EXPORTS_DIR = FEEDBACK_ROOT / "exports"
SESSION_FILE = FEEDBACK_ROOT / "session.json"

ALLOWED_IMAGE_EXTS = {".png", ".jpg", ".jpeg", ".webp"}
DEVICE_SCREENSHOT_DIRS = (
    "/sdcard/Pictures/Screenshots",
    "/sdcard/DCIM/Screenshots",
    "/sdcard/Screenshots",
)

STATE_LOCK = threading.Lock()


def find_adb_binary(explicit: str = "") -> Optional[str]:
    """Locate adb executable following tools/deploy_to_handheld.ps1 search order."""
    if explicit:
        p = Path(explicit)
        if p.is_file():
            return str(p.resolve())
        return None

    which = shutil.which("adb")
    if which:
        return which

    candidates: List[Path] = []
    for env_key in ("ANDROID_HOME", "ANDROID_SDK_ROOT"):
        val = os.environ.get(env_key)
        if val:
            candidates.append(Path(val) / "platform-tools" / ("adb.exe" if os.name == "nt" else "adb"))

    local_app = os.environ.get("LOCALAPPDATA")
    if local_app:
        candidates.append(Path(local_app) / "Android" / "Sdk" / "platform-tools" / "adb.exe")

    home = Path.home()
    candidates.append(home / "Android" / "Sdk" / "platform-tools" / ("adb.exe" if os.name == "nt" else "adb"))
    candidates.append(home / "Library" / "Android" / "sdk" / "platform-tools" / "adb")

    for c in candidates:
        if c.is_file():
            return str(c.resolve())
    return None


def run_adb(adb_path: str, args: List[str], timeout: float = 15.0, binary: bool = False) -> subprocess.CompletedProcess:
    kwargs: Dict[str, Any] = {
        "capture_output": True,
        "timeout": timeout,
        "check": False,
    }
    if not binary:
        kwargs["text"] = True
        kwargs["encoding"] = "utf-8"
        kwargs["errors"] = "replace"
    return subprocess.run([adb_path, *args], **kwargs)


def list_adb_devices(adb_path: Optional[str]) -> Dict[str, Any]:
    if not adb_path:
        return {"adbAvailable": False, "adbPath": None, "devices": [], "error": "未找到 adb（请安装 Android platform-tools 或设置 ANDROID_HOME）"}

    try:
        proc = run_adb(adb_path, ["devices", "-l"], timeout=8.0)
    except Exception as exc:
        return {"adbAvailable": True, "adbPath": adb_path, "devices": [], "error": f"执行 adb 失败: {exc}"}

    if proc.returncode != 0:
        return {
            "adbAvailable": True,
            "adbPath": adb_path,
            "devices": [],
            "error": (proc.stderr or proc.stdout or "adb devices 返回非零").strip(),
        }

    devices: List[Dict[str, Any]] = []
    for raw_line in (proc.stdout or "").splitlines():
        line = raw_line.strip()
        if not line or line.startswith("List of devices") or line.startswith("* "):
            continue
        parts = line.split()
        if len(parts) < 2:
            continue
        serial = parts[0]
        state = parts[1]
        meta: Dict[str, str] = {}
        for token in parts[2:]:
            if ":" in token:
                k, v = token.split(":", 1)
                meta[k] = v
        model = meta.get("model", "").replace("_", " ").strip()
        device_name = meta.get("device", "").strip()
        info: Dict[str, Any] = {
            "serial": serial,
            "state": state,
            "model": model or device_name or serial,
            "product": meta.get("product", ""),
            "transportId": meta.get("transport_id", ""),
            "resolution": "",
            "androidVersion": "",
        }
        if state == "device":
            try:
                sz = run_adb(adb_path, ["-s", serial, "shell", "wm", "size"], timeout=4.0)
                if sz.returncode == 0 and sz.stdout:
                    m_ov = re.search(r"Override size:\s*(\d+x\d+)", sz.stdout)
                    m_ph = re.search(r"Physical size:\s*(\d+x\d+)", sz.stdout)
                    if m_ov:
                        info["resolution"] = m_ov.group(1)
                    elif m_ph:
                        info["resolution"] = m_ph.group(1)
                ver = run_adb(adb_path, ["-s", serial, "shell", "getprop", "ro.build.version.release"], timeout=4.0)
                if ver.returncode == 0 and ver.stdout:
                    info["androidVersion"] = ver.stdout.strip()
            except Exception:
                pass
        devices.append(info)

    return {"adbAvailable": True, "adbPath": adb_path, "devices": devices, "error": None}


def probe_image_dimensions(data: bytes) -> Tuple[int, int]:
    """Extract (width, height) from PNG, JPEG, or WebP header without Pillow."""
    # PNG
    if len(data) >= 24 and data[:8] == b"\x89PNG\r\n\x1a\n" and data[12:16] == b"IHDR":
        w, h = struct.unpack(">II", data[16:24])
        return int(w), int(h)

    # WebP (VP8 / VP8L / VP8X)
    if len(data) >= 30 and data[:4] == b"RIFF" and data[8:12] == b"WEBP":
        chunk = data[12:16]
        if chunk == b"VP8X" and len(data) >= 30:
            w = 1 + int.from_bytes(data[24:27], "little")
            h = 1 + int.from_bytes(data[27:30], "little")
            return w, h
        if chunk == b"VP8L" and len(data) >= 25:
            bits = int.from_bytes(data[21:25], "little")
            return (bits & 0x3FFF) + 1, ((bits >> 14) & 0x3FFF) + 1
        if chunk == b"VP8 " and len(data) >= 30:
            w = struct.unpack("<H", data[26:28])[0] & 0x3FFF
            h = struct.unpack("<H", data[28:30])[0] & 0x3FFF
            return int(w), int(h)

    # JPEG SOF markers
    if len(data) >= 4 and data[:2] == b"\xff\xd8":
        i = 2
        n = len(data)
        while i + 4 < n:
            while i < n and data[i] != 0xFF:
                i += 1
            while i < n and data[i] == 0xFF:
                i += 1
            if i >= n:
                break
            marker = data[i]
            i += 1
            if marker in (0xD8, 0xD9, 0x01) or (0xD0 <= marker <= 0xD7):
                continue
            if i + 2 > n:
                break
            seg_len = struct.unpack(">H", data[i : i + 2])[0]
            if marker in (0xC0, 0xC1, 0xC2, 0xC3, 0xC5, 0xC6, 0xC7, 0xC9, 0xCA, 0xCB, 0xCD, 0xCE, 0xCF):
                if i + 7 <= n:
                    h, w = struct.unpack(">HH", data[i + 3 : i + 7])
                    return int(w), int(h)
                break
            if seg_len < 2:
                break
            i += seg_len

    return 0, 0


def sanitize_filename(name: str, fallback: str = "shot") -> str:
    stem = re.sub(r"[^A-Za-z0-9._-]+", "_", name).strip("._-")
    return stem[:80] if stem else fallback


def ensure_dirs() -> None:
    SHOTS_DIR.mkdir(parents=True, exist_ok=True)
    EXPORTS_DIR.mkdir(parents=True, exist_ok=True)


def load_session() -> Dict[str, Any]:
    ensure_dirs()
    if not SESSION_FILE.is_file():
        return {"version": 1, "shots": []}
    try:
        data = json.loads(SESSION_FILE.read_text(encoding="utf-8"))
        if not isinstance(data, dict) or not isinstance(data.get("shots"), list):
            return {"version": 1, "shots": []}
        # Prune entries whose backing file was deleted manually
        valid_shots = []
        for s in data["shots"]:
            fname = s.get("filename", "")
            if fname and (SHOTS_DIR / fname).is_file():
                valid_shots.append(s)
        data["shots"] = valid_shots
        return data
    except Exception:
        return {"version": 1, "shots": []}


def save_session(session: Dict[str, Any]) -> None:
    ensure_dirs()
    tmp = SESSION_FILE.with_suffix(".json.tmp")
    tmp.write_text(json.dumps(session, ensure_ascii=False, indent=2), encoding="utf-8")
    tmp.replace(SESSION_FILE)


def register_shot_bytes(
    image_bytes: bytes,
    ext: str,
    title: str,
    source: str,
    device_model: str = "",
    device_serial: str = "",
    remote_path: str = "",
) -> Tuple[Dict[str, Any], bool]:
    """Save image bytes into SHOTS_DIR and append shot record (dedup by sha256)."""
    ensure_dirs()
    ext_norm = ext.lower() if ext.startswith(".") else f".{ext.lower()}"
    if ext_norm not in ALLOWED_IMAGE_EXTS:
        ext_norm = ".png"

    digest = hashlib.sha256(image_bytes).hexdigest()[:16]
    w, h = probe_image_dimensions(image_bytes)
    now = dt.datetime.now()
    ts_str = now.strftime("%Y%m%d_%H%M%S")

    with STATE_LOCK:
        session = load_session()
        for existing in session["shots"]:
            if existing.get("sha256Prefix") == digest:
                return existing, False

        shot_id = f"shot_{ts_str}_{digest[:6]}"
        safe_title = sanitize_filename(title, "capture")
        filename = f"{ts_str}_{safe_title}_{digest[:6]}{ext_norm}"
        dest = SHOTS_DIR / filename
        dest.write_bytes(image_bytes)

        record = {
            "id": shot_id,
            "filename": filename,
            "title": title or filename,
            "screenTag": "",
            "source": source,
            "deviceModel": device_model,
            "deviceSerial": device_serial,
            "remotePath": remote_path,
            "capturedAt": now.isoformat(timespec="seconds"),
            "width": w,
            "height": h,
            "sha256Prefix": digest,
            "annotations": [],
        }
        session["shots"].append(record)
        save_session(session)
        return record, True


def adb_capture_screen(adb_path: str, serial: str, device_model: str = "") -> Dict[str, Any]:
    proc = run_adb(adb_path, ["-s", serial, "exec-out", "screencap", "-p"], timeout=15.0, binary=True)
    if proc.returncode != 0:
        err = proc.stderr.decode("utf-8", errors="replace").strip() if proc.stderr else "screencap failed"
        raise RuntimeError(f"ADB 抓屏失败: {err}")
    raw = proc.stdout or b""
    # Some older/odd adb transports emit CRLF on stdout if not raw; detect PNG signature strictly
    if not raw.startswith(b"\x89PNG\r\n\x1a\n"):
        if raw.startswith(b"\x89PNG\r\r\n\x1a\r\n"):
            raw = raw.replace(b"\r\n", b"\n")
        else:
            raise RuntimeError(f"抓取到的不是有效 PNG 数据（前 16 字节: {raw[:16]!r}）")

    label = device_model or serial
    title = f"ADB_{sanitize_filename(label, 'device')}"
    rec, _ = register_shot_bytes(
        raw,
        ext=".png",
        title=title,
        source="adb_live",
        device_model=label,
        device_serial=serial,
    )
    return rec


def adb_pull_recent_screenshots(
    adb_path: str,
    serial: str,
    limit: int = 8,
    device_model: str = "",
) -> Dict[str, Any]:
    """Pull up to [limit] most recent screenshots from common Android screenshot folders."""
    limit = max(1, min(30, int(limit)))
    candidates: List[Tuple[str, str]] = []  # (mtime_or_name_key, remote_path)

    for remote_dir in DEVICE_SCREENSHOT_DIRS:
        # List files newest-first via toybox/busybox compatible `ls -1t`
        cmd = f"ls -1t {remote_dir} 2>/dev/null"
        proc = run_adb(adb_path, ["-s", serial, "shell", cmd], timeout=10.0)
        if proc.returncode != 0 or not proc.stdout:
            continue
        for ln in proc.stdout.splitlines():
            fname = ln.strip()
            if not fname or fname.startswith("."):
                continue
            ext = Path(fname).suffix.lower()
            if ext in ALLOWED_IMAGE_EXTS:
                full_remote = posixpath.join(remote_dir, fname)
                candidates.append((fname, full_remote))
        if candidates:
            break  # Found the active screenshots folder

    if not candidates:
        return {"imported": [], "skipped": 0, "message": "设备上未在常见 Screenshots 目录找到截图"}

    imported: List[Dict[str, Any]] = []
    skipped = 0
    for fname, remote_path in candidates[:limit]:
        # Stream bytes via `exec-out cat` (avoids temp files and quoting issues when escaped cleanly)
        quoted = "'" + remote_path.replace("'", "'\\''") + "'"
        proc = run_adb(adb_path, ["-s", serial, "exec-out", f"cat {quoted}"], timeout=20.0, binary=True)
        if proc.returncode != 0 or not proc.stdout:
            continue
        ext = Path(fname).suffix.lower()
        rec, created = register_shot_bytes(
            proc.stdout,
            ext=ext,
            title=Path(fname).stem,
            source="adb_gallery",
            device_model=device_model or serial,
            device_serial=serial,
            remote_path=remote_path,
        )
        if created:
            imported.append(rec)
        else:
            skipped += 1

    return {
        "imported": imported,
        "skipped": skipped,
        "scanned": min(len(candidates), limit),
        "message": f"导入 {len(imported)} 张新截屏（跳过重复 {skipped} 张）",
    }


def build_export_markdown(export_dir: Path, payload: Dict[str, Any], saved_files: List[Dict[str, Any]]) -> str:
    now_str = dt.datetime.now().strftime("%Y-%m-%d %H:%M:%S")
    session_note = (payload.get("sessionNote") or "").strip()
    total_ann = sum(len(item["annotations"]) for item in saved_files)

    lines: List[str] = [
        "# Fallout 2 Handheld 真机测试框选反馈清单",
        "",
        f"- **导出时间**：`{now_str}`",
        f"- **导出目录**：`{export_dir.as_posix()}`",
        f"- **截图数量**：{len(saved_files)} 张 / **批注总计**：{total_ann} 条",
    ]
    if session_note:
        lines.append(f"- **本轮测试说明**：{session_note}")
    lines.extend(["", "---", ""])

    kind_labels = {
        "bug": "Bug 修复",
        "ui": "UI / 布局调整",
        "feat": "功能需求",
        "note": "备注观察",
    }

    for idx, item in enumerate(saved_files, 1):
        title = item.get("screenTag") or item.get("title") or item.get("filename")
        lines.append(f"## {idx}. {title}")
        lines.append("")
        meta_bits = []
        if item.get("deviceModel"):
            meta_bits.append(f"设备：`{item['deviceModel']}`")
        if item.get("width") and item.get("height"):
            meta_bits.append(f"分辨率：`{item['width']}×{item['height']}`")
        if item.get("source"):
            meta_bits.append(f"来源：`{item['source']}`")
        if meta_bits:
            lines.append("- " + " ｜ ".join(meta_bits))
        lines.append(f"- **带框标注图**：`{item['annotatedPath']}`")
        lines.append(f"- **原始截图**：`{item['rawPath']}`")
        lines.append("")

        anns = item.get("annotations", [])
        if not anns:
            lines.append("_（该截图暂无区域框选评论）_")
            lines.append("")
            continue

        lines.append("| 编号 | 优先级 | 类型 | 选区坐标 (px / 相对占比) | 详细修改意见 |")
        lines.append("| :-: | :-: | :-: | :--- | :--- |")
        for a_idx, ann in enumerate(anns, 1):
            prio = str(ann.get("priority") or "P1").upper()
            kind = kind_labels.get(ann.get("kind", "ui"), ann.get("kind", "ui"))
            x = int(round(float(ann.get("x", 0))))
            y = int(round(float(ann.get("y", 0))))
            w = int(round(float(ann.get("w", 0))))
            h = int(round(float(ann.get("h", 0))))
            img_w = max(1, int(item.get("width") or 1))
            img_h = max(1, int(item.get("height") or 1))
            xp = x * 100.0 / img_w
            yp = y * 100.0 / img_h
            wp = w * 100.0 / img_w
            hp = h * 100.0 / img_h
            shape = "箭头" if ann.get("shape") == "arrow" else "选区框"
            coord = f"{shape} `({x},{y},{w}×{h})` / `({xp:.1f}%,{yp:.1f}%,{wp:.1f}%×{hp:.1f}%)`"
            comment = str(ann.get("comment") or "（未填写文字）").replace("\r\n", "\n").replace("\n", "<br>").replace("|", "\\|")
            lines.append(f"| **#{a_idx}** | `{prio}` | {kind} | {coord} | {comment} |")
        lines.append("")

    return "\n".join(lines).strip() + "\n"


def build_ai_prompt(export_dir: Path, md_path: Path, saved_files: List[Dict[str, Any]], session_note: str) -> str:
    total_ann = sum(len(item["annotations"]) for item in saved_files)
    lines = [
        "这是我刚在真机实测中圈画批注的需求与问题清单，请直接读取以下标注图和详细清单并帮我定位修复：",
        "",
        f"- 完整反馈清单：`{md_path.as_posix()}`",
        f"- 导出目录：`{export_dir.as_posix()}`（共 {len(saved_files)} 张图、{total_ann} 条框选评论）",
    ]
    if session_note:
        lines.append(f"- 本轮测试背景：{session_note}")
    lines.append("")
    for idx, item in enumerate(saved_files, 1):
        title = item.get("screenTag") or item.get("title") or item.get("filename")
        lines.append(f"### 图 {idx}：{title}")
        lines.append(f"- 带框图：`{item['annotatedPath']}`")
        for a_idx, ann in enumerate(item.get("annotations", []), 1):
            prio = str(ann.get("priority") or "P1").upper()
            kind = ann.get("kind", "ui")
            comment = str(ann.get("comment") or "").strip().replace("\n", " ")
            lines.append(f"  - **#{a_idx} [{prio}/{kind}]** {comment}")
    lines.append("")
    lines.append("请先用 `read_file` 查看每张带框标注图确认具体 UI 位置，再按优先级逐条给出修改方案并直接落实修复。")
    return "\n".join(lines)


class AnnotatorHandler(BaseHTTPRequestHandler):
    adb_explicit: str = ""

    def log_message(self, format: str, *args: Any) -> None:
        # Keep console quiet unless error
        pass

    def _send_json(self, obj: Any, status: int = HTTPStatus.OK) -> None:
        raw = json.dumps(obj, ensure_ascii=False).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Cache-Control", "no-store")
        self.send_header("Content-Length", str(len(raw)))
        self.end_headers()
        self.wfile.write(raw)

    def _send_bytes(self, raw: bytes, content_type: str, status: int = HTTPStatus.OK) -> None:
        self.send_response(status)
        self.send_header("Content-Type", content_type)
        self.send_header("Cache-Control", "no-store")
        self.send_header("Content-Length", str(len(raw)))
        self.end_headers()
        self.wfile.write(raw)

    def _read_json_body(self) -> Dict[str, Any]:
        length = int(self.headers.get("Content-Length") or 0)
        if length <= 0:
            return {}
        if length > 80 * 1024 * 1024:
            raise ValueError("请求体超过 80MB 上限")
        raw = self.rfile.read(length)
        return json.loads(raw.decode("utf-8"))

    def _is_loopback_host_value(self, host_value: str) -> bool:
        v = host_value.strip().lower()
        if not v or ":" not in v:
            return False
        host_part, _, port_part = v.rpartition(":")
        return host_part in ("127.0.0.1", "localhost") and port_part == str(self.server.server_port)

    def _guard_request(self, is_post: bool) -> bool:
        if not self._is_loopback_host_value(self.headers.get("Host", "")):
            self._send_json({"error": "Forbidden host"}, HTTPStatus.FORBIDDEN)
            return False
        if is_post:
            origin = self.headers.get("Origin")
            if origin:
                pu = urllib.parse.urlparse(origin)
                origin_ok = (
                    pu.scheme in ("http", "https")
                    and (pu.hostname or "").lower() in ("127.0.0.1", "localhost")
                    and (pu.port is None or pu.port == self.server.server_port)
                )
                if not origin_ok:
                    self._send_json({"error": "Forbidden origin"}, HTTPStatus.FORBIDDEN)
                    return False
            ctype = (self.headers.get("Content-Type") or "").split(";", 1)[0].strip().lower()
            if ctype != "application/json":
                self._send_json({"error": "Content-Type must be application/json"}, HTTPStatus.UNSUPPORTED_MEDIA_TYPE)
                return False
        return True

    def do_GET(self) -> None:
        if not self._guard_request(is_post=False):
            return
        self._handle_get()

    def do_POST(self) -> None:
        if not self._guard_request(is_post=True):
            return
        try:
            self._handle_post()
        except (ValueError, TypeError, KeyError, OverflowError) as exc:
            try:
                self._send_json({"error": f"Bad request: {exc}"}, HTTPStatus.BAD_REQUEST)
            except OSError:
                pass
        except Exception as exc:
            try:
                self._send_json({"error": f"Internal error: {exc}"}, HTTPStatus.INTERNAL_SERVER_ERROR)
            except OSError:
                pass

    @staticmethod
    def _parse_export_id(value: Any) -> str:
        export_id = str(value or "")
        if not re.match(r"^feedback_[0-9]{8}_[0-9]{6}_[0-9a-f]{8}$", export_id):
            raise ValueError("Invalid exportId")
        return export_id

    def _resolve_export_raw_src(self, item: Dict[str, Any], idx: int) -> Tuple[str, Path]:
        if not isinstance(item, dict):
            raise ValueError("item must be an object")
        fname = ""
        shot_id = item.get("id")
        if shot_id:
            with STATE_LOCK:
                session = load_session()
            for s in session.get("shots", []):
                if s.get("id") == shot_id and s.get("filename"):
                    fname = str(s["filename"])
                    break
        if not fname:
            fname = str(item.get("filename") or f"shot_{idx}.png")
        if (
            not fname
            or fname in (".", "..")
            or Path(fname).name != fname
            or "/" in fname
            or "\\" in fname
            or ".." in fname
        ):
            raise ValueError("Invalid shot filename")
        raw_src = SHOTS_DIR / fname
        if raw_src.is_symlink() or raw_src.resolve().parent != SHOTS_DIR.resolve():
            raise ValueError("Shot file escapes shots directory")
        return fname, raw_src

    @staticmethod
    def _decode_annotation_png(item: Dict[str, Any]) -> Optional[bytes]:
        ann_data_url = str(item.get("annotatedDataUrl") or "")
        m = re.match(r"^data:image/png;base64,(.+)$", ann_data_url, flags=re.DOTALL)
        if not m:
            return None
        try:
            return base64.b64decode(m.group(1), validate=True)
        except Exception as exc:
            raise ValueError(f"Invalid base64 PNG data: {exc}") from exc

    @staticmethod
    def _write_json_atomic(path: Path, obj: Any) -> None:
        tmp = path.with_name(path.name + ".tmp")
        try:
            tmp.write_text(json.dumps(obj, ensure_ascii=False, indent=2), encoding="utf-8")
            os.replace(tmp, path)
        finally:
            if tmp.exists():
                try:
                    tmp.unlink()
                except OSError:
                    pass

    def _handle_get(self) -> None:
        parsed = urllib.parse.urlparse(self.path)
        path = parsed.path

        if path in ("/", "/index.html"):
            if not UI_HTML_PATH.is_file():
                self._send_bytes(b"Missing device_annotator_ui.html", "text/plain; charset=utf-8", HTTPStatus.NOT_FOUND)
                return
            self._send_bytes(UI_HTML_PATH.read_bytes(), "text/html; charset=utf-8")
            return

        if path == "/api/health":
            adb = find_adb_binary(self.adb_explicit)
            self._send_json({
                "status": "ok",
                "adbAvailable": bool(adb),
                "adbPath": adb,
                "feedbackDir": FEEDBACK_ROOT.as_posix(),
            })
            return

        if path == "/api/adb/devices":
            adb = find_adb_binary(self.adb_explicit)
            self._send_json(list_adb_devices(adb))
            return

        if path == "/api/session":
            with STATE_LOCK:
                session = load_session()
            self._send_json({
                "session": session,
                "feedbackDir": FEEDBACK_ROOT.as_posix(),
            })
            return

        if path.startswith("/shots/"):
            fname = urllib.parse.unquote(path[len("/shots/") :])
            if "/" in fname or "\\" in fname or ".." in fname:
                self._send_json({"error": "Invalid filename"}, HTTPStatus.BAD_REQUEST)
                return
            target = SHOTS_DIR / fname
            if not target.is_file():
                self._send_json({"error": "Not found"}, HTTPStatus.NOT_FOUND)
                return
            ctype, _ = mimetypes.guess_type(str(target))
            self._send_bytes(target.read_bytes(), ctype or "application/octet-stream")
            return

        self._send_json({"error": "Not found"}, HTTPStatus.NOT_FOUND)

    def _handle_post(self) -> None:
        parsed = urllib.parse.urlparse(self.path)
        path = parsed.path

        try:
            body = self._read_json_body()
        except Exception as exc:
            self._send_json({"error": f"JSON 解析失败: {exc}"}, HTTPStatus.BAD_REQUEST)
            return

        if path == "/api/adb/connect":
            adb = find_adb_binary(self.adb_explicit)
            if not adb:
                self._send_json({"error": "未找到 adb"}, HTTPStatus.BAD_REQUEST)
                return
            addr = str(body.get("address") or "").strip()
            if not re.match(r"^[A-Za-z0-9.\-:]+$", addr):
                self._send_json({"error": "请输入有效的无线调试地址（如 192.168.1.88:5555）"}, HTTPStatus.BAD_REQUEST)
                return
            proc = run_adb(adb, ["connect", addr], timeout=10.0)
            msg = ((proc.stdout or "") + "\n" + (proc.stderr or "")).strip()
            ok = proc.returncode == 0 and ("connected" in msg.lower() or "already" in msg.lower())
            self._send_json({"ok": ok, "message": msg, "devices": list_adb_devices(adb)["devices"]}, HTTPStatus.OK if ok else HTTPStatus.BAD_REQUEST)
            return

        if path == "/api/adb/capture":
            adb = find_adb_binary(self.adb_explicit)
            if not adb:
                self._send_json({"error": "未找到 adb，请确认已安装 Android SDK Platform-Tools"}, HTTPStatus.BAD_REQUEST)
                return
            serial = str(body.get("serial") or "").strip()
            model = str(body.get("model") or "").strip()
            if not serial:
                devs = [d for d in list_adb_devices(adb)["devices"] if d["state"] == "device"]
                if not devs:
                    self._send_json({"error": "当前没有在线的 ADB 设备（请插上 USB 或先进行无线 ADB 连接）"}, HTTPStatus.BAD_REQUEST)
                    return
                serial = devs[0]["serial"]
                model = devs[0]["model"]
            try:
                rec = adb_capture_screen(adb, serial, model)
                self._send_json({"ok": True, "shot": rec})
            except Exception as exc:
                self._send_json({"error": str(exc)}, HTTPStatus.INTERNAL_SERVER_ERROR)
            return

        if path == "/api/adb/pull-screenshots":
            adb = find_adb_binary(self.adb_explicit)
            if not adb:
                self._send_json({"error": "未找到 adb"}, HTTPStatus.BAD_REQUEST)
                return
            serial = str(body.get("serial") or "").strip()
            model = str(body.get("model") or "").strip()
            limit = int(body.get("limit") or 8)
            if not serial:
                devs = [d for d in list_adb_devices(adb)["devices"] if d["state"] == "device"]
                if not devs:
                    self._send_json({"error": "当前没有在线的 ADB 设备"}, HTTPStatus.BAD_REQUEST)
                    return
                serial = devs[0]["serial"]
                model = devs[0]["model"]
            try:
                res = adb_pull_recent_screenshots(adb, serial, limit=limit, device_model=model)
                self._send_json({"ok": True, **res})
            except Exception as exc:
                self._send_json({"error": str(exc)}, HTTPStatus.INTERNAL_SERVER_ERROR)
            return

        if path == "/api/shots/upload":
            data_url = str(body.get("dataUrl") or "")
            name = str(body.get("name") or "local_shot.png")
            source = str(body.get("source") or "local_upload")
            m = re.match(r"^data:image/([a-zA-Z0-9+.-]+);base64,(.+)$", data_url, flags=re.DOTALL)
            if not m:
                self._send_json({"error": "无效的图像 DataURL"}, HTTPStatus.BAD_REQUEST)
                return
            img_fmt = m.group(1).lower()
            ext = ".jpg" if img_fmt in ("jpeg", "jpg") else (".webp" if img_fmt == "webp" else ".png")
            try:
                raw = base64.b64decode(m.group(2))
            except Exception as exc:
                self._send_json({"error": f"Base64 解码失败: {exc}"}, HTTPStatus.BAD_REQUEST)
                return
            rec, created = register_shot_bytes(raw, ext=ext, title=Path(name).stem, source=source)
            self._send_json({"ok": True, "shot": rec, "created": created})
            return

        if path == "/api/shots/update":
            shot_id = str(body.get("id") or "")
            if not shot_id:
                self._send_json({"error": "Missing shot id"}, HTTPStatus.BAD_REQUEST)
                return
            with STATE_LOCK:
                session = load_session()
                found = None
                for s in session["shots"]:
                    if s["id"] == shot_id:
                        if "screenTag" in body:
                            s["screenTag"] = str(body["screenTag"])[:120]
                        if "annotations" in body and isinstance(body["annotations"], list):
                            s["annotations"] = body["annotations"]
                        found = s
                        break
                if found is None:
                    self._send_json({"error": "Shot not found"}, HTTPStatus.NOT_FOUND)
                    return
                save_session(session)
            self._send_json({"ok": True, "shot": found})
            return

        if path == "/api/shots/delete":
            shot_id = str(body.get("id") or "")
            with STATE_LOCK:
                session = load_session()
                remaining = []
                deleted_file = None
                for s in session["shots"]:
                    if s["id"] == shot_id:
                        deleted_file = s.get("filename")
                    else:
                        remaining.append(s)
                session["shots"] = remaining
                save_session(session)
            if deleted_file:
                target = SHOTS_DIR / deleted_file
                if target.is_file():
                    try:
                        target.unlink()
                    except OSError:
                        pass
            self._send_json({"ok": True})
            return

        if path == "/api/session/clear":
            with STATE_LOCK:
                session = load_session()
                for s in session["shots"]:
                    p = SHOTS_DIR / s.get("filename", "")
                    if p.is_file():
                        try:
                            p.unlink()
                        except OSError:
                            pass
                save_session({"version": 1, "shots": []})
            self._send_json({"ok": True})
            return

        if path == "/api/export/begin":
            with STATE_LOCK:
                EXPORTS_DIR.mkdir(parents=True, exist_ok=True)
                ts_dir = None
                export_id = ""
                for _ in range(20):
                    candidate = f"feedback_{dt.datetime.now().strftime('%Y%m%d_%H%M%S')}_{uuid.uuid4().hex[:8]}"
                    candidate_dir = EXPORTS_DIR / candidate
                    try:
                        candidate_dir.mkdir(parents=False, exist_ok=False)
                    except FileExistsError:
                        continue
                    ts_dir = candidate_dir
                    export_id = candidate
                    break
                if ts_dir is None:
                    raise RuntimeError("Unable to allocate unique export directory")
                meta = {
                    "exportId": export_id,
                    "exportDir": ts_dir.resolve().as_posix(),
                    "sessionNote": str(body.get("sessionNote") or "").strip(),
                    "items": [],
                }
                self._write_json_atomic(ts_dir / ".export_state.json", meta)
            self._send_json({"ok": True, "exportId": export_id, "exportDir": meta["exportDir"]})
            return

        if path == "/api/export/shot":
            export_id = self._parse_export_id(body.get("exportId"))
            ts_dir = EXPORTS_DIR / export_id
            state_path = ts_dir / ".export_state.json"
            raw_index = body.get("index")
            if type(raw_index) is not int or not (1 <= raw_index <= 100000):
                raise ValueError("index must be an integer in [1, 100000]")
            idx = raw_index
            item = body.get("item") or {}
            fname, raw_src = self._resolve_export_raw_src(item, idx)
            ann_bytes = self._decode_annotation_png(item)
            slug = sanitize_filename(item.get("screenTag") or item.get("title") or Path(fname).stem, f"shot_{idx}")
            raw_dst = ts_dir / f"{idx:02d}_{slug}_raw{raw_src.suffix if raw_src.is_file() else '.png'}"
            ann_dst = ts_dir / f"{idx:02d}_{slug}_annotated.png"

            saved_rec = {
                "index": idx,
                "id": item.get("id", ""),
                "title": item.get("title", ""),
                "screenTag": item.get("screenTag", ""),
                "filename": fname,
                "source": item.get("source", ""),
                "deviceModel": item.get("deviceModel", ""),
                "width": item.get("width", 0),
                "height": item.get("height", 0),
                "rawPath": raw_dst.resolve().as_posix(),
                "annotatedPath": ann_dst.resolve().as_posix(),
                "annotations": item.get("annotations", []),
            }
            with STATE_LOCK:
                if not state_path.is_file():
                    self._send_json({"error": "Export session not found"}, HTTPStatus.NOT_FOUND)
                    return
                meta = json.loads(state_path.read_text(encoding="utf-8"))
                if raw_src.is_file():
                    shutil.copy2(raw_src, raw_dst)
                if ann_bytes is not None:
                    ann_dst.write_bytes(ann_bytes)
                elif raw_src.is_file():
                    shutil.copy2(raw_src, ann_dst)
                kept = [it for it in meta.get("items", []) if int(it.get("index", -1)) != idx]
                kept.append(saved_rec)
                kept.sort(key=lambda it: int(it.get("index", 0)))
                meta["items"] = kept
                self._write_json_atomic(state_path, meta)
            self._send_json({"ok": True, "index": idx, "annotatedPath": saved_rec["annotatedPath"]})
            return

        if path == "/api/export/finish":
            export_id = self._parse_export_id(body.get("exportId"))
            ts_dir = EXPORTS_DIR / export_id
            state_path = ts_dir / ".export_state.json"
            with STATE_LOCK:
                if not state_path.is_file():
                    self._send_json({"error": "Export session not found"}, HTTPStatus.NOT_FOUND)
                    return
                meta = json.loads(state_path.read_text(encoding="utf-8"))
                saved_files = sorted(meta.get("items", []), key=lambda it: int(it.get("index", 0)))
                session_note = meta.get("sessionNote", "")
                # Build everything in memory first; only commit files and drop state on full success.
                md_text = build_export_markdown(ts_dir.resolve(), {"sessionNote": session_note}, saved_files)
                json_text = json.dumps(
                    {
                        "exportedAt": dt.datetime.now().isoformat(timespec="seconds"),
                        "exportDir": ts_dir.resolve().as_posix(),
                        "sessionNote": session_note,
                        "items": saved_files,
                    },
                    ensure_ascii=False,
                    indent=2,
                )
                ai_prompt = build_ai_prompt(ts_dir.resolve(), (ts_dir / "feedback_request.md").resolve(), saved_files, session_note)

                md_path = ts_dir / "feedback_request.md"
                json_path = ts_dir / "feedback_request.json"
                md_tmp = ts_dir / "feedback_request.md.tmp"
                json_tmp = ts_dir / "feedback_request.json.tmp"
                md_tmp.write_text(md_text, encoding="utf-8")
                json_tmp.write_text(json_text, encoding="utf-8")
                os.replace(md_tmp, md_path)
                os.replace(json_tmp, json_path)
                try:
                    state_path.unlink()
                except OSError:
                    pass
            self._send_json({
                "ok": True,
                "exportDir": ts_dir.resolve().as_posix(),
                "markdownPath": md_path.resolve().as_posix(),
                "jsonPath": json_path.resolve().as_posix(),
                "markdown": md_text,
                "aiPrompt": ai_prompt,
                "count": len(saved_files),
            })
            return

        if path == "/api/export":
            items = body.get("items")
            if not isinstance(items, list) or not items:
                self._send_json({"error": "没有可导出的截图"}, HTTPStatus.BAD_REQUEST)
                return
            ts_dir = EXPORTS_DIR / f"feedback_{dt.datetime.now().strftime('%Y%m%d_%H%M%S')}_{uuid.uuid4().hex[:8]}"
            ts_dir.mkdir(parents=True, exist_ok=False)
            saved_files: List[Dict[str, Any]] = []

            for idx, item in enumerate(items, 1):
                fname, raw_src = self._resolve_export_raw_src(item, idx)
                ann_bytes = self._decode_annotation_png(item)
                slug = sanitize_filename(item.get("screenTag") or item.get("title") or Path(fname).stem, f"shot_{idx}")
                raw_dst = ts_dir / f"{idx:02d}_{slug}_raw{raw_src.suffix if raw_src.is_file() else '.png'}"
                ann_dst = ts_dir / f"{idx:02d}_{slug}_annotated.png"

                if raw_src.is_file():
                    shutil.copy2(raw_src, raw_dst)
                if ann_bytes is not None:
                    ann_dst.write_bytes(ann_bytes)
                elif raw_src.is_file():
                    shutil.copy2(raw_src, ann_dst)

                saved_files.append({
                    "index": idx,
                    "id": item.get("id", ""),
                    "title": item.get("title", ""),
                    "screenTag": item.get("screenTag", ""),
                    "filename": fname,
                    "source": item.get("source", ""),
                    "deviceModel": item.get("deviceModel", ""),
                    "width": item.get("width", 0),
                    "height": item.get("height", 0),
                    "rawPath": raw_dst.resolve().as_posix(),
                    "annotatedPath": ann_dst.resolve().as_posix(),
                    "annotations": item.get("annotations", []),
                })

            session_note = str(body.get("sessionNote") or "").strip()
            md_text = build_export_markdown(ts_dir.resolve(), body, saved_files)
            md_path = ts_dir / "feedback_request.md"
            md_path.write_text(md_text, encoding="utf-8")

            json_path = ts_dir / "feedback_request.json"
            json_path.write_text(
                json.dumps(
                    {
                        "exportedAt": dt.datetime.now().isoformat(timespec="seconds"),
                        "exportDir": ts_dir.resolve().as_posix(),
                        "sessionNote": session_note,
                        "items": saved_files,
                    },
                    ensure_ascii=False,
                    indent=2,
                ),
                encoding="utf-8",
            )

            ai_prompt = build_ai_prompt(ts_dir.resolve(), md_path.resolve(), saved_files, session_note)
            self._send_json({
                "ok": True,
                "exportDir": ts_dir.resolve().as_posix(),
                "markdownPath": md_path.resolve().as_posix(),
                "jsonPath": json_path.resolve().as_posix(),
                "markdown": md_text,
                "aiPrompt": ai_prompt,
                "count": len(saved_files),
            })
            return

        self._send_json({"error": "Not found"}, HTTPStatus.NOT_FOUND)


def pick_available_port(preferred: int) -> int:
    for port in (preferred, *range(preferred + 1, preferred + 20), 0):
        with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
            try:
                s.bind(("127.0.0.1", port))
                return int(s.getsockname()[1])
            except OSError:
                continue
    return preferred


def main() -> int:
    parser = argparse.ArgumentParser(description="Fallout 2 Handheld Real-Device Screenshot Annotation Studio")
    parser.add_argument("--port", type=int, default=8765, help="Localhost port (default: 8765)")
    parser.add_argument("--adb", type=str, default="", help="Optional explicit path to adb executable")
    parser.add_argument("--no-open", action="store_true", help="Do not auto-open browser window")
    args = parser.parse_args()

    ensure_dirs()
    AnnotatorHandler.adb_explicit = args.adb

    port = pick_available_port(args.port)
    url = f"http://127.0.0.1:{port}/"
    adb = find_adb_binary(args.adb)

    server = ThreadingHTTPServer(("127.0.0.1", port), AnnotatorHandler)
    print(f"[device-annotator] Listening on {url}")
    print(f"[device-annotator] ADB: {adb or 'NOT FOUND (offline upload/paste still works)'}")
    print(f"[device-annotator] Storage (gitignored): {FEEDBACK_ROOT.as_posix()}")
    print("[device-annotator] Press Ctrl+C to stop.")

    if not args.no_open:
        threading.Timer(0.4, lambda: webbrowser.open(url)).start()

    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\n[device-annotator] Stopped.")
    finally:
        server.server_close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
