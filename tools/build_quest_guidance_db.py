#!/usr/bin/env python3
"""
Fallout 2 Handheld (Vanilla + HF 1.6.2D / RPU 2.4.34)
Offline Map Portal Topology Builder & Quest Guidance Database Compiler.

Implements SPEC.md section 4:
- Parses all 168 .map files in VFS (Big-Endian 32-bit; script extents read by
  (sid >> 24) & 0xFF; stairs/ladders destinationMap <= 0 -> same-map elevation;
  merges elevator.cc 0..23 + mods/elevators.ini 24..28 with Image inheritance
  + zselev01.int/zselev02.int spatial elevator triggers).
- Merges tools/quest_db_src/00_script_portals.ini into
  engine/files/ce.dat/quests/map_portals.dat (# MapPortals v1) and proves 100%
  static BFS reachability across all non-empty story nodes + explicit escape
  routes for modshit, Enclave, and sfsub.
- Procedurally scans .int scripts (--dump-draft <out_dir>) focusing on dialog
  procedures (talk_p_proc / Node*), filtering destroy/combat/damage noise, to
  generate chapter-organized draft shards for all 157 quests.txt entries.
- Validates and compiles tools/quest_db_src/0[1-9]_*.ini shards (--build /
  --only-fragment) into engine/files/ce.dat/quests/quest_guidance.ini.
- Verifies bundled ce.dat/quests/ assets completely offline (--verify-bundled).
"""

import argparse
import json
import os
import re
import struct
import sys
import zlib
from collections import defaultdict, deque
from dataclasses import dataclass, field
from pathlib import Path
from typing import Dict, Iterable, List, Optional, Set, Tuple

REPO_ROOT = Path(__file__).resolve().parents[1]
QUEST_DB_SRC_DIR = REPO_ROOT / "tools" / "quest_db_src"
QUEST_HINTS_SRC_DIR = QUEST_DB_SRC_DIR / "hints"
SCRIPT_PORTALS_INI = QUEST_DB_SRC_DIR / "00_script_portals.ini"
BUNDLED_QUESTS_DIR = REPO_ROOT / "engine" / "files" / "ce.dat" / "quests"
BUNDLED_PORTALS_DAT = BUNDLED_QUESTS_DIR / "map_portals.dat"
BUNDLED_QUESTS_INI = BUNDLED_QUESTS_DIR / "quest_guidance.ini"
BUNDLED_MISANS_TTF = REPO_ROOT / "engine" / "files" / "ce.dat" / "fonts" / "cjk" / "MiSans-Medium.ttf"

HINT_LANGS: Tuple[str, ...] = ("en", "chs", "cht")
BUNDLED_HINTS_FILES: Dict[str, Path] = {
    lang: BUNDLED_QUESTS_DIR / f"quest_hints_{lang}.ini"
    for lang in HINT_LANGS
}
HINT_MAX_LEN_L1 = 120
HINT_MAX_LEN_L3 = 140

VANILLA_MAX_MAPS = 151
VANILLA_MAX_CITIES = 49
VANILLA_MAX_SCRIPTS = 1303
VANILLA_MAX_ELEVATORS = 24
MAX_ELEVATORS = 50
MAX_ELEVATOR_LEVELS = 4
HEX_GRID_SIZE = 40000

# Portal kind codes (SPEC.md section 4.2)
PORTAL_EXIT_GRID = 0
PORTAL_STAIRS = 1
PORTAL_LADDER_UP = 2
PORTAL_LADDER_DOWN = 3
PORTAL_ELEVATOR = 4
PORTAL_SCRIPT = 5
PORTAL_WORLDMAP_EXIT = 6

PORTAL_KIND_NAMES = {
    PORTAL_EXIT_GRID: "ExitGrid",
    PORTAL_STAIRS: "Stairs",
    PORTAL_LADDER_UP: "LadderUp",
    PORTAL_LADDER_DOWN: "LadderDown",
    PORTAL_ELEVATOR: "Elevator",
    PORTAL_SCRIPT: "ScriptPortal",
    PORTAL_WORLDMAP_EXIT: "WorldmapExit",
}

# Built-in elevator table (IDs 0..23) verified from engine/src/elevator.cc
# Format: elev_id -> list of (map_id, elevation, landing_tile)
BUILTIN_ELEVATORS: Dict[int, List[Tuple[int, int, int]]] = {
    0:  [(14, 0, 18940), (14, 1, 18936), (15, 0, 21340), (15, 1, 21340)],
    1:  [(13, 0, 20502), (14, 0, 14912)],
    2:  [(33, 0, 12498), (33, 1, 20094), (34, 0, 17312)],
    3:  [(34, 0, 16140), (34, 1, 16140)],
    4:  [(49, 0, 14920), (49, 1, 15120), (50, 0, 12944)],
    5:  [(50, 0, 24520), (50, 1, 25316)],
    6:  [(42, 0, 22526), (42, 1, 22526), (42, 2, 22526)],
    7:  [(42, 2, 14086), (43, 0, 14086), (43, 2, 14086)],
    8:  [(40, 0, 14104), (40, 1, 22504), (40, 2, 17312)],
    9:  [(9, 0, 13704), (9, 1, 23302), (9, 2, 17308)],
    10: [(28, 0, 19300), (28, 1, 19300), (28, 2, 20110)],
    11: [(28, 2, 20118), (29, 0, 21710)],
    12: [(28, 0, 20122), (28, 1, 20124), (28, 2, 20940), (29, 0, 22540)],
    13: [(12, 1, 16052), (12, 2, 14480)],
    14: [(6, 0, 14104), (6, 1, 22504), (6, 2, 17312)],
    15: [(30, 0, 14104), (30, 1, 22504), (30, 2, 17312)],
    16: [(36, 0, 13704), (36, 1, 23302), (36, 2, 17308)],
    17: [(39, 0, 17285), (36, 0, 19472)],
    18: [(109, 2, 10701), (109, 1, 10705)],
    19: [(109, 2, 14697), (109, 1, 15099)],
    20: [(109, 2, 23877), (109, 1, 25481)],
    21: [(109, 2, 26130), (109, 1, 24721)],
    22: [(137, 0, 23953), (148, 1, 16526)],
    23: [(62, 0, 13901), (63, 1, 17923)],
}

# Pure random-encounter cities excluded when counting story nodes
RANDOM_ENCOUNTER_CITIES: Set[int] = {26, 27, 28, 29, 44}
NON_STORY_SHADOW_MAPS: Set[int] = {149, 150}  # gammovie, rndbess

# Known maps that require explicit escape routes to Worldmap
REQUIRED_ESCAPE_NODES: List[Tuple[int, int, str]] = [
    (22, 0, "modshit"),
    (128, 0, "encdet"),
    (129, 0, "encdock"),
    (130, 0, "encfite"),
    (131, 0, "encgd"),
    (132, 0, "encpres"),
    (133, 0, "encrctr"),
    (134, 0, "enctrp"),
    (169, 0, "sfsub_e0"),
    (169, 1, "sfsub_e1"),
]

# Chapter shard partitioning matching SPEC.md section 4.3 & TASKS.md Wave 4
SHARD_CHAPTER_GROUPS: List[Tuple[str, str, List[int]]] = [
    ("01_ch1_5_early", "Early Game Ch.1-5 (Arroyo, Den, Klamath, Modoc, Vault City)", [1500, 1501, 1502, 1503, 1504]),
    ("02_mid_west", "Mid-West (Gecko, Broken Hills, Vault 15, Vault 13, Redding)", [1505, 1506, 1509, 1511, 1513]),
    ("03_reno_ncr", "New Reno & NCR", [1507, 1510]),
    ("04_sf_navarro", "San Francisco & Navarro", [1514, 1515]),
    ("05_rpu_expansions", "RPU Expansions (Abbey, Umbra Tribe, EPA)", [1517, 1518, 1519]),
]

PROTO_TYPE_DIRS: Dict[int, str] = {
    0: "items",
    1: "critters",
    2: "scenery",
    3: "walls",
    4: "tiles",
    5: "misc",
}


# =============================================================================
# 1. Fallout 2 DAT2 Archive & Multi-Layer VFS Reader
# =============================================================================

@dataclass
class DatEntry:
    path: str
    compressed: bool
    real_size: int
    packed_size: int
    offset: int


class DatArchive:
    def __init__(self, path: Path):
        self.path = path
        self.entries: Dict[str, DatEntry] = {}
        self._load_index()

    def _load_index(self) -> None:
        with open(self.path, "rb") as f:
            f.seek(-8, os.SEEK_END)
            tree_size, file_size = struct.unpack("<II", f.read(8))
            f.seek(file_size - tree_size - 8)
            count = struct.unpack("<I", f.read(4))[0]
            for _ in range(count):
                nlen = struct.unpack("<I", f.read(4))[0]
                raw_name = f.read(nlen).decode("ascii", errors="replace").replace("/", "\\")
                comp, real_sz, pack_sz, off = struct.unpack("<BIII", f.read(13))
                self.entries[raw_name.lower()] = DatEntry(
                    path=raw_name,
                    compressed=(comp == 1),
                    real_size=real_sz,
                    packed_size=pack_sz,
                    offset=off,
                )

    def read_file(self, vfs_path_lower: str) -> bytes:
        ent = self.entries[vfs_path_lower]
        with open(self.path, "rb") as f:
            f.seek(ent.offset)
            raw = f.read(ent.packed_size if ent.compressed else ent.real_size)
        return zlib.decompress(raw) if ent.compressed else raw


def _scan_dir_files(base_dir: Path) -> Dict[str, Path]:
    out: Dict[str, Path] = {}
    if not base_dir.exists():
        return out
    for root, _, files in os.walk(base_dir):
        for fn in files:
            p = Path(root) / fn
            rel = str(p.relative_to(base_dir)).replace("/", "\\")
            out[rel.lower()] = p
    return out


class GameVfs:
    def __init__(self, game_dir: Path):
        self.game_dir = game_dir
        self.layers: List[Tuple[str, Optional[DatArchive], Optional[Dict[str, Path]]]] = []
        self.files: Dict[str, Tuple[Optional[DatArchive], Optional[Path]]] = {}
        self.sources: Dict[str, str] = {}
        self.master_dat: Optional[DatArchive] = None
        self._load_layers()

    def _load_layers(self) -> None:
        if not self.game_dir.is_dir():
            raise FileNotFoundError(f"Game directory does not exist: {self.game_dir}")

        for base_name in ("master.dat", "critter.dat", "sfall.dat"):
            p = self.game_dir / base_name
            if p.is_file():
                dat = DatArchive(p)
                if base_name == "master.dat":
                    self.master_dat = dat
                self._add_layer(base_name, dat=dat)

        mods_order_path = self.game_dir / "mods" / "mods_order.txt"
        mod_names: List[str] = []
        if mods_order_path.is_file():
            for line in mods_order_path.read_text(encoding="utf-8-sig", errors="replace").splitlines():
                s = line.strip()
                if not s or s.startswith("#") or s.startswith(";"):
                    continue
                for sep in ("#", ";"):
                    if sep in s:
                        s = s.split(sep, 1)[0].strip()
                if s:
                    mod_names.append(s)

        for mod_name in mod_names:
            p = self.game_dir / "mods" / mod_name
            if not p.exists():
                continue
            if p.is_dir():
                self._add_layer(mod_name, folder=_scan_dir_files(p))
            else:
                self._add_layer(mod_name, dat=DatArchive(p))

        data_dir = self.game_dir / "data"
        if data_dir.is_dir():
            self._add_layer("data/", folder=_scan_dir_files(data_dir))

    def _add_layer(
        self,
        name: str,
        dat: Optional[DatArchive] = None,
        folder: Optional[Dict[str, Path]] = None,
    ) -> None:
        self.layers.append((name, dat, folder))
        if dat is not None:
            for k in dat.entries:
                self.files[k] = (dat, None)
                self.sources[k] = name
        elif folder is not None:
            for k, p in folder.items():
                self.files[k] = (None, p)
                self.sources[k] = name

    def exists(self, rel_path: str) -> bool:
        return rel_path.replace("/", "\\").lower() in self.files

    def read_bytes(self, rel_path: str) -> bytes:
        key = rel_path.replace("/", "\\").lower()
        dat, p = self.files[key]
        if dat is not None:
            return dat.read_file(key)
        assert p is not None
        return p.read_bytes()


# =============================================================================
# 2. Text Config / MSG / GAM Parsers
# =============================================================================

def _atomic_write_text(out_path: Path, text: str, encoding: str) -> None:
    """Write text to a temporary sibling file and atomically replace [out_path]."""
    out_path.parent.mkdir(parents=True, exist_ok=True)
    tmp_path = out_path.with_name(out_path.name + ".tmp")
    try:
        with open(tmp_path, "w", encoding=encoding, newline="\n") as f:
            f.write(text)
            f.flush()
            os.fsync(f.fileno())
        os.replace(tmp_path, out_path)
    finally:
        if tmp_path.exists():
            try:
                tmp_path.unlink()
            except OSError:
                pass


def parse_ini_sections(text: str, strict: bool = False) -> List[Tuple[str, Dict[str, str]]]:
    sections: List[Tuple[str, Dict[str, str]]] = []
    cur_name: Optional[str] = None
    cur_kv: Dict[str, str] = {}
    for lineno, line in enumerate(text.splitlines(), 1):
        s = line.strip()
        if not s or s.startswith(";") or s.startswith("#"):
            continue
        if s.startswith("["):
            close = s.find("]")
            if close < 0:
                if strict:
                    raise ValueError(f"line {lineno}: unclosed section header {s!r}")
                continue
            if strict:
                tail = s[close + 1 :].strip()
                if tail and not tail.startswith(";") and not tail.startswith("#"):
                    raise ValueError(f"line {lineno}: trailing text after section header {s!r}")
                inner = s[1:close].strip()
                if not inner:
                    raise ValueError(f"line {lineno}: empty section header")
            if cur_name is not None:
                sections.append((cur_name, cur_kv))
            cur_name = s[1:close].strip()
            cur_kv = {}
        elif "=" in s and cur_name is not None:
            k, v = s.split("=", 1)
            # Strip inline ; or # comments
            v_clean = v.split(";", 1)[0].split("#", 1)[0].strip()
            key_norm = k.strip().lower()
            if strict and key_norm in cur_kv:
                raise ValueError(f"line {lineno}: duplicate key {key_norm!r} in section [{cur_name}]")
            cur_kv[key_norm] = v_clean
        elif strict:
            raise ValueError(f"line {lineno}: malformed line outside key=value format: {s!r}")
    if cur_name is not None:
        sections.append((cur_name, cur_kv))
    return sections


def parse_maps_txt(raw: bytes) -> Dict[int, Dict[str, object]]:
    text = raw.decode("cp1252", errors="replace")
    maps: Dict[int, Dict[str, object]] = {}
    for sec_name, kv in parse_ini_sections(text):
        m = re.match(r"^Map\s+(\d+)$", sec_name, re.I)
        if m:
            mid = int(m.group(1))
            maps[mid] = {
                "lookup_name": kv.get("lookup_name", ""),
                "map_name": kv.get("map_name", "").lower(),
                "saved": kv.get("saved", "no").lower().startswith("y"),
                "pipboy_active": kv.get("pipboy_active", "no").lower().startswith("y"),
            }
    return maps


def parse_city_txt(raw: bytes) -> Dict[int, Dict[str, object]]:
    text = raw.decode("cp1252", errors="replace")
    areas: Dict[int, Dict[str, object]] = {}
    for sec_name, kv in parse_ini_sections(text):
        m = re.match(r"^Area\s+(\d+)$", sec_name, re.I)
        if m:
            cid = int(m.group(1))
            entrances = []
            for k, v in kv.items():
                if k.startswith("entrance_"):
                    parts = [p.strip() for p in v.split(",")]
                    if len(parts) >= 7:
                        entrances.append({
                            "state": parts[0],
                            "x": int(parts[1]),
                            "y": int(parts[2]),
                            "map_lookup": parts[3],
                            "elev": int(parts[4]),
                            "tile": int(parts[5]),
                            "rot": int(parts[6]),
                        })
            areas[cid] = {
                "name": kv.get("area_name", ""),
                "start_state": kv.get("start_state", ""),
                "entrances": entrances,
            }
    return areas


def parse_quests_txt(raw: bytes) -> List[Tuple[int, int, int, int, int]]:
    text = raw.decode("cp1252", errors="replace")
    quests: List[Tuple[int, int, int, int, int]] = []
    for line in text.splitlines():
        s = line.split("#", 1)[0].split(";", 1)[0].strip()
        if not s:
            continue
        parts = [p.strip() for p in s.split(",")]
        if len(parts) >= 5:
            quests.append((int(parts[0]), int(parts[1]), int(parts[2]), int(parts[3]), int(parts[4])))
    return quests


def parse_scripts_lst(raw: bytes) -> List[str]:
    text = raw.decode("cp1252", errors="replace")
    out: List[str] = []
    for line in text.splitlines():
        s = line.split(";", 1)[0].split("#", 1)[0].strip()
        if not s:
            continue
        out.append(s.split()[0].lower())
    return out


def parse_gam_vars(raw: bytes) -> List[Tuple[int, str, int]]:
    text = raw.decode("cp1252", errors="replace")
    out: List[Tuple[int, str, int]] = []
    idx = 0
    for line in text.splitlines():
        s = line.strip()
        if not s or s.startswith("//") or s.startswith(";"):
            continue
        m = re.match(r"^([A-Za-z0-9_]+)\s*:=\s*(-?\d+)\s*;", s)
        if m:
            out.append((idx, m.group(1), int(m.group(2))))
            idx += 1
    return out


def decode_msg_bytes(raw: bytes, prefer_cjk: bool = False) -> str:
    if raw.startswith(b"\xef\xbb\xbf"):
        return raw.decode("utf-8-sig", errors="replace")
    if prefer_cjk:
        try:
            return raw.decode("gb18030")
        except UnicodeDecodeError:
            return raw.decode("utf-8", errors="replace")
    return raw.decode("cp1252", errors="replace")


def parse_msg_file(text: str) -> Dict[int, str]:
    entries: Dict[int, str] = {}
    fields: List[str] = []
    i = 0
    n = len(text)
    while i < n:
        ch = text[i]
        if ch in " \t\r\n":
            i += 1
            continue
        if ch == "#":
            nl = text.find("\n", i)
            i = n if nl == -1 else nl + 1
            continue
        if ch == "{":
            j = text.find("}", i + 1)
            if j == -1:
                break
            fields.append(text[i + 1:j])
            i = j + 1
            continue
        nl = text.find("\n", i)
        i = n if nl == -1 else nl + 1
    for k in range(0, len(fields) - 2, 3):
        try:
            fid = int(fields[k].strip())
        except ValueError:
            continue
        entries[fid] = fields[k + 2].replace("\r", "").replace("\n", " ").strip()
    return entries


def load_elevators(game_dir: Path) -> Dict[int, List[Tuple[int, int, int]]]:
    """Merge engine/src/elevator.cc (0..23) + mods/elevators.ini (24..49) with Image inheritance."""
    elev_levels: Dict[int, int] = {eid: len(stops) for eid, stops in BUILTIN_ELEVATORS.items()}
    elev_stops: Dict[int, List[Tuple[int, int, int]]] = {
        eid: list(stops) + [(0, 0, -1)] * (MAX_ELEVATOR_LEVELS - len(stops))
        for eid, stops in BUILTIN_ELEVATORS.items()
    }
    for eid in range(VANILLA_MAX_ELEVATORS, MAX_ELEVATORS):
        elev_levels[eid] = 0
        elev_stops[eid] = [(0, 0, -1)] * MAX_ELEVATOR_LEVELS

    ini_path = game_dir / "mods" / "elevators.ini"
    if ini_path.is_file():
        sec_map = dict(parse_ini_sections(ini_path.read_text(encoding="cp1252", errors="replace")))
        # Pass 1: ButtonCount & ID/Elevation/Tile (matches elevator.cc:762-791)
        for eid in range(MAX_ELEVATORS):
            sk = str(eid)
            if sk not in sec_map:
                continue
            kv = sec_map[sk]
            if eid >= VANILLA_MAX_ELEVATORS and "buttoncount" in kv:
                elev_levels[eid] = max(2, min(MAX_ELEVATOR_LEVELS, int(kv["buttoncount"])))
            for lv in range(MAX_ELEVATOR_LEVELS):
                m_id, el, tl = elev_stops[eid][lv]
                if f"id{lv + 1}" in kv:
                    m_id = int(kv[f"id{lv + 1}"])
                if f"elevation{lv + 1}" in kv:
                    el = int(kv[f"elevation{lv + 1}"])
                if f"tile{lv + 1}" in kv:
                    tl = int(kv[f"tile{lv + 1}"])
                elev_stops[eid][lv] = (m_id, el, tl)
        # Pass 2: Image inheritance copies ButtonCount (matches elevator.cc:799-808)
        for eid in range(MAX_ELEVATORS):
            sk = str(eid)
            if sk not in sec_map:
                continue
            kv = sec_map[sk]
            if "image" in kv:
                src = max(0, min(MAX_ELEVATORS - 1, int(kv["image"])))
                if src != eid:
                    elev_levels[eid] = elev_levels[src]

    result: Dict[int, List[Tuple[int, int, int]]] = {}
    for eid in range(MAX_ELEVATORS):
        cnt = elev_levels[eid]
        if cnt >= 2:
            result[eid] = elev_stops[eid][:cnt]
    return result


# =============================================================================
# 3. Condition Expression Syntax Validator (SPEC.md section 4.4)
# =============================================================================

_TOKEN_SPEC = [
    ("WS",      r"[ \t\r\n]+"),
    ("LPAREN",  r"\("),
    ("RPAREN",  r"\)"),
    ("COMMA",   r","),
    ("OP_CMP",  r"==|!=|>=|<=|>|<"),
    ("BANG",    r"!"),
    ("AMP",     r"&"),
    ("PIPE",    r"\|"),
    ("HEX",     r"0[xX][0-9a-fA-F]+"),
    ("INT",     r"-?\d+"),
    ("IDENT",   r"[A-Za-z_][A-Za-z0-9_]*"),
    ("BAD",     r"."),
]
_TOKEN_RE = re.compile("|".join(f"(?P<{name}>{pat})" for name, pat in _TOKEN_SPEC))

_CMP_FUNC_PREDICATES = {"gvar", "mvar", "lvar", "stat", "skill", "item", "perk", "area_known"}
_CMP_BARE_PREDICATES = {"level", "karma", "time_hour"}
_BIT_PREDICATES = {"gvar_bit", "gvar_nbit", "mvar_bit", "mvar_nbit", "lvar_bit", "lvar_nbit"}
_LOC_PREDICATES = {"map_is", "elev_is"}


class ExprValidationError(ValueError):
    pass


def validate_expr(expr: str, max_gvar: Optional[int] = 796, max_map: Optional[int] = None) -> None:
    """Validate condition expression strictly against SPEC.md section 4.4."""
    expr = expr.strip()
    if not expr:
        raise ExprValidationError("Empty condition expression")
    tokens: List[Tuple[str, str]] = []
    for m in _TOKEN_RE.finditer(expr):
        kind = m.lastgroup
        val = m.group()
        if kind == "WS":
            continue
        if kind == "BAD":
            raise ExprValidationError(f"Illegal character {val!r} in expression {expr!r}")
        assert kind is not None
        tokens.append((kind, val))

    pos = 0

    def peek() -> Optional[Tuple[str, str]]:
        return tokens[pos] if pos < len(tokens) else None

    def consume(expected_kind: Optional[str] = None) -> Tuple[str, str]:
        nonlocal pos
        if pos >= len(tokens):
            raise ExprValidationError(f"Unexpected end of expression in {expr!r}")
        tok = tokens[pos]
        if expected_kind is not None and tok[0] != expected_kind:
            raise ExprValidationError(
                f"Expected {expected_kind}, got {tok[0]}({tok[1]!r}) in {expr!r}"
            )
        pos += 1
        return tok

    def parse_int_val(allow_hex: bool = False) -> int:
        tok = peek()
        if tok is None:
            raise ExprValidationError(f"Expected integer in {expr!r}")
        if tok[0] == "INT":
            consume("INT")
            return int(tok[1], 10)
        if allow_hex and tok[0] == "HEX":
            consume("HEX")
            return int(tok[1], 16)
        raise ExprValidationError(f"Expected integer, got {tok[0]}({tok[1]!r}) in {expr!r}")

    def parse_or() -> None:
        parse_and()
        while peek() is not None and peek()[0] == "PIPE":
            consume("PIPE")
            parse_and()

    def parse_and() -> None:
        parse_not()
        while peek() is not None and peek()[0] == "AMP":
            consume("AMP")
            parse_not()

    def parse_not() -> None:
        if peek() is not None and peek()[0] == "BANG":
            consume("BANG")
            parse_not()
            return
        if peek() is not None and peek()[0] == "LPAREN":
            consume("LPAREN")
            parse_or()
            consume("RPAREN")
            return
        parse_atom()

    def parse_atom() -> None:
        _, ident = consume("IDENT")
        if ident in _BIT_PREDICATES:
            consume("LPAREN")
            idx = parse_int_val(allow_hex=False)
            consume("COMMA")
            mask = parse_int_val(allow_hex=True)
            consume("RPAREN")
            if idx < 0:
                raise ExprValidationError(f"Negative variable index {idx} in {expr!r}")
            if ident.startswith("gvar_") and max_gvar is not None and idx >= max_gvar:
                raise ExprValidationError(f"GVAR index {idx} out of range (0..{max_gvar - 1}) in {expr!r}")
            if mask == 0:
                raise ExprValidationError(f"Zero bitmask in {expr!r}")
            return
        if ident in _LOC_PREDICATES:
            consume("LPAREN")
            val = parse_int_val(allow_hex=False)
            consume("RPAREN")
            if ident == "elev_is" and val not in (0, 1, 2):
                raise ExprValidationError(f"Invalid elevation {val} in {expr!r}")
            if ident == "map_is" and (val < 0 or (max_map is not None and val >= max_map)):
                raise ExprValidationError(f"Invalid map_id {val} in {expr!r}")
            return
        if ident in _CMP_FUNC_PREDICATES:
            consume("LPAREN")
            idx = parse_int_val(allow_hex=False)
            consume("RPAREN")
            if idx < 0:
                raise ExprValidationError(f"Negative index {idx} for {ident} in {expr!r}")
            if ident == "gvar" and max_gvar is not None and idx >= max_gvar:
                raise ExprValidationError(f"GVAR index {idx} out of range (0..{max_gvar - 1}) in {expr!r}")
            consume("OP_CMP")
            parse_int_val(allow_hex=True)
            return
        if ident in _CMP_BARE_PREDICATES:
            consume("OP_CMP")
            parse_int_val(allow_hex=False)
            return
        raise ExprValidationError(f"Unknown predicate {ident!r} in {expr!r}")

    parse_or()
    if pos != len(tokens):
        raise ExprValidationError(
            f"Trailing token {tokens[pos][0]}({tokens[pos][1]!r}) in {expr!r}"
        )


# =============================================================================
# 4. Big-Endian .pro & .map Binary Parser
# =============================================================================

class ProtoCache:
    def __init__(self, vfs: GameVfs):
        self.vfs = vfs
        self.lists: Dict[int, List[str]] = {}
        self.subtype_cache: Dict[int, int] = {}
        self.msgid_cache: Dict[int, int] = {}
        self.critter_names: Dict[int, str] = {}
        self.item_names: Dict[int, str] = {}
        self._load_lists()
        self._load_names()

    def _load_lists(self) -> None:
        for otype, dname in PROTO_TYPE_DIRS.items():
            lst_key = f"proto\\{dname}\\{dname}.lst"
            if not self.vfs.exists(lst_key):
                self.lists[otype] = []
                continue
            raw = self.vfs.read_bytes(lst_key).decode("cp1252", errors="replace")
            self.lists[otype] = [s.split()[0].lower() for line in raw.splitlines() if (s := line.strip())]

    def _load_names(self) -> None:
        for msg_path, dst in [
            ("text\\english\\game\\pro_crit.msg", self.critter_names),
            ("text\\english\\game\\pro_item.msg", self.item_names),
        ]:
            if self.vfs.exists(msg_path):
                dst.update(parse_msg_file(decode_msg_bytes(self.vfs.read_bytes(msg_path), prefer_cjk=False)))

    def _load_proto_header(self, pid: int) -> Tuple[int, int]:
        otype = (pid >> 24) & 0xFF
        pnum = pid & 0xFFFFFF
        lst = self.lists.get(otype, [])
        if pnum < 1 or pnum > len(lst):
            raise ValueError(f"Proto ID out of range: pid=0x{pid:08x} type={otype} num={pnum}")
        dname = PROTO_TYPE_DIRS[otype]
        data = self.vfs.read_bytes(f"proto\\{dname}\\{lst[pnum - 1]}")
        msg_id = struct.unpack_from(">i", data, 4)[0]
        subtype = struct.unpack_from(">i", data, 32)[0] if otype in (0, 2) and len(data) >= 36 else -1
        self.msgid_cache[pid] = msg_id
        self.subtype_cache[pid] = subtype
        return subtype, msg_id

    def get_subtype(self, pid: int) -> int:
        if pid in self.subtype_cache:
            return self.subtype_cache[pid]
        otype = (pid >> 24) & 0xFF
        if otype not in (0, 2):
            self.subtype_cache[pid] = -1
            return -1
        sub, _ = self._load_proto_header(pid)
        return sub

    def get_name(self, pid: int) -> str:
        otype = (pid >> 24) & 0xFF
        if otype not in (0, 1):
            return ""
        try:
            if pid not in self.msgid_cache:
                self._load_proto_header(pid)
            msg_id = self.msgid_cache.get(pid, -1)
        except Exception:
            return ""
        table = self.item_names if otype == 0 else self.critter_names
        return table.get(msg_id, "")


@dataclass
class ParsedMap:
    map_id: int
    map_name: str
    version: int
    ent_tile: int
    ent_elev: int
    map_script_idx: int
    active_elevs: List[int]
    spatial_scripts: List[Tuple[int, int, int, int, int]]  # (elev, tile, radius, sidx, sid)
    objects_by_elev: Dict[int, List[Dict[str, object]]]


def parse_map_bytes(map_id: int, map_name: str, data: bytes, protos: ProtoCache) -> ParsedMap:
    """Parse a Fallout 2 .map file strictly following map.cc / scripts.cc / object.cc / proto.cc."""
    pos = 0
    version = struct.unpack_from(">i", data, pos)[0]
    pos += 4
    if version not in (19, 20):
        raise ValueError(f"Unsupported .map version {version} in {map_name}")
    pos += 16  # map header name[16]
    ent_tile, ent_elev, _ent_rot, loc_vars_cnt, map_script_idx, flags, _darkness, glob_vars_cnt, _map_idx, _last_visit = (
        struct.unpack_from(">iiiiiiiiiI", data, pos)
    )
    pos += 40 + 44 * 4  # rest of MapHeader (total 236 bytes)

    if glob_vars_cnt > 0:
        pos += glob_vars_cnt * 4
    if loc_vars_cnt > 0:
        pos += loc_vars_cnt * 4

    active_elevs: List[int] = []
    for elev in range(3):
        if (flags & (1 << (elev + 1))) == 0:
            active_elevs.append(elev)
            pos += 10000 * 4

    # Scripts: 5 lists, each extent has 16 padded records; record size depends STRICTLY on (sid >> 24) & 0xFF
    scripts_by_sid: Dict[int, int] = {}
    spatial_scripts: List[Tuple[int, int, int, int, int]] = []
    for _stype in range(5):
        scount = struct.unpack_from(">i", data, pos)[0]
        pos += 4
        if scount < 0:
            raise ValueError(f"Negative script count {scount} in {map_name}")
        if scount > 0:
            ext_count = (scount + 15) // 16
            rem = scount
            for _ in range(ext_count):
                expected = min(rem, 16)
                ext_records = []
                for _slot in range(16):
                    sid, _field4 = struct.unpack_from(">ii", data, pos)
                    pos += 8
                    sid_type = (sid >> 24) & 0xFF
                    built_tile = -1
                    radius = 0
                    if sid_type == 1:  # SCRIPT_TYPE_SPATIAL
                        built_tile, radius = struct.unpack_from(">ii", data, pos)
                        pos += 8
                    elif sid_type == 2:  # SCRIPT_TYPE_TIMED
                        pos += 4
                    _sflags, sindex = struct.unpack_from(">Ii", data, pos)
                    pos += 8 + 48  # remaining 12 int32 fields
                    ext_records.append((sid, sid_type, built_tile, radius, sindex))
                _ext_len, _ext_next = struct.unpack_from(">ii", data, pos)
                pos += 8
                for slot in range(expected):
                    sid, sid_type, built_tile, radius, sindex = ext_records[slot]
                    scripts_by_sid[sid] = sindex
                    if sid_type == 1:
                        sp_tile = built_tile & 0x3FFFFFF
                        sp_elev = (built_tile >> 29) & 0x7
                        spatial_scripts.append((sp_elev, sp_tile, radius, sindex, sid))
                rem -= expected

    # Objects across 3 elevations
    total_objs = struct.unpack_from(">i", data, pos)[0]
    pos += 4
    objects_by_elev: Dict[int, List[Dict[str, object]]] = {0: [], 1: [], 2: []}

    def read_object(cur_elev: int) -> Dict[str, object]:
        nonlocal pos
        oid, tile, _x, _y, _sx, _sy, _frame, _rot, _fid, oflags, _oelev, pid, _cid, _ld, _li, _outl, sid, sidx = (
            struct.unpack_from(">iiiiiiiiiIiiiiiiii", data, pos)
        )
        pos += 18 * 4
        inv_len, _inv_cap, _inv_ptr = struct.unpack_from(">iii", data, pos)
        pos += 12
        otype = (pid >> 24) & 0xFF
        pnum = pid & 0xFFFFFF
        extra: Dict[str, object] = {}

        if otype == 1:  # CRITTER
            pos += 44
        else:
            pos += 4  # pud flags
            if otype == 0:  # ITEM
                sub = protos.get_subtype(pid)
                if sub == 3:  # WEAPON
                    pos += 8
                elif sub in (4, 5, 6):  # AMMO, MISC, KEY
                    pos += 4
            elif otype == 2:  # SCENERY
                sub = protos.get_subtype(pid)
                extra["scenery_type"] = sub
                if sub == 0:  # DOOR
                    pos += 4
                elif sub == 1:  # STAIRS
                    dest_bt, dest_map = struct.unpack_from(">ii", data, pos)
                    pos += 8
                    extra["dest_tile"] = dest_bt & 0x3FFFFFF
                    extra["dest_elev"] = (dest_bt >> 29) & 0x7
                    extra["dest_map"] = dest_map
                elif sub == 2:  # ELEVATOR
                    etype, elevel = struct.unpack_from(">ii", data, pos)
                    pos += 8
                    extra["elev_type"] = etype
                    extra["elev_level"] = elevel
                elif sub in (3, 4):  # LADDER_UP / LADDER_DOWN
                    if version == 19:
                        dest_bt = struct.unpack_from(">i", data, pos)[0]
                        pos += 4
                        dest_map = 0
                    else:
                        dest_map, dest_bt = struct.unpack_from(">ii", data, pos)
                        pos += 8
                    extra["dest_tile"] = dest_bt & 0x3FFFFFF
                    extra["dest_elev"] = (dest_bt >> 29) & 0x7
                    extra["dest_map"] = dest_map
            elif otype == 5 and 16 <= pnum <= 23:  # EXIT GRID
                eg_map, eg_tile, eg_elev, eg_rot = struct.unpack_from(">iiii", data, pos)
                pos += 16
                extra["exit_grid"] = (eg_map, eg_tile, eg_elev, eg_rot)

        resolved_sidx = scripts_by_sid.get(sid, sidx) if sid != -1 else sidx

        for _ in range(inv_len):
            pos += 4  # quantity
            read_object(cur_elev)

        return {
            "id": oid,
            "tile": tile,
            "elev": cur_elev,
            "pid": pid,
            "otype": otype,
            "flags": oflags,
            "sid": sid,
            "sidx": resolved_sidx,
            "extra": extra,
        }

    read_total = 0
    for elev in range(3):
        ecnt = struct.unpack_from(">i", data, pos)[0]
        pos += 4
        for _ in range(ecnt):
            objects_by_elev[elev].append(read_object(elev))
            read_total += 1

    if read_total != total_objs:
        raise ValueError(f"Object count mismatch in {map_name}: read {read_total} != {total_objs}")
    if pos != len(data):
        raise ValueError(f"Trailing bytes in {map_name}: pos={pos} != len={len(data)}")

    return ParsedMap(
        map_id=map_id,
        map_name=map_name,
        version=version,
        ent_tile=ent_tile,
        ent_elev=ent_elev,
        map_script_idx=(map_script_idx - 1) if map_script_idx > 0 else -1,
        active_elevs=active_elevs,
        spatial_scripts=spatial_scripts,
        objects_by_elev=objects_by_elev,
    )


# =============================================================================
# 5. Portal Extraction, Script Portal Merging & Static BFS Proof
# =============================================================================

@dataclass
class PortalEdge:
    from_map: int
    from_elev: int
    to_map: int
    to_elev: int
    kind: int
    tile: int
    pid: int
    elev_id: int
    elev_lvl: int
    rpu_only: int
    cond: str = ""

    def dedup_key(self) -> Tuple[int, int, int, int, int, int, int, int]:
        return (
            self.from_map,
            self.from_elev,
            self.to_map,
            self.to_elev,
            self.kind,
            self.tile,
            self.elev_id,
            self.elev_lvl,
        )

    def format_line(self) -> str:
        base = (
            f"E {self.from_map} {self.from_elev} {self.to_map} {self.to_elev} "
            f"{self.kind} {self.tile} {self.pid} {self.elev_id} {self.elev_lvl} {self.rpu_only}"
        )
        return f"{base} {self.cond}" if self.cond else base


def cluster_exit_tiles(tiles: List[int], max_dist: int = 8) -> List[int]:
    """Cluster contiguous exit-grid hexes and return centroid-nearest tile per cluster."""
    if not tiles:
        return []
    uniq = sorted(set(tiles))
    visited: Set[int] = set()
    reps: List[int] = []
    coords = {t: (t % 200, t // 200) for t in uniq}
    for start in uniq:
        if start in visited:
            continue
        comp: List[int] = []
        q = deque([start])
        visited.add(start)
        while q:
            cur = q.popleft()
            comp.append(cur)
            cx, cy = coords[cur]
            for cand in uniq:
                if cand in visited:
                    continue
                ox, oy = coords[cand]
                if max(abs(cx - ox), abs(cy - oy)) <= max_dist:
                    visited.add(cand)
                    q.append(cand)
        avg_x = sum(coords[t][0] for t in comp) / len(comp)
        avg_y = sum(coords[t][1] for t in comp) / len(comp)
        best = min(comp, key=lambda t: ((coords[t][0] - avg_x) ** 2 + (coords[t][1] - avg_y) ** 2, t))
        reps.append(best)
    return sorted(reps)


@dataclass
class PortalConditionRule:
    name: str
    from_map: int
    from_elev: int
    to_map: int
    to_elev: int
    elev_id: int
    cond: str


def load_script_portals_ini(
    ini_path: Path,
    max_gvar: Optional[int] = None,
    valid_maps: Optional[Set[int]] = None,
    valid_scripts: Optional[Set[str]] = None,
) -> Tuple[List[PortalEdge], List[PortalConditionRule]]:
    if not ini_path.is_file():
        raise FileNotFoundError(f"Missing script portals file: {ini_path}")
    text = ini_path.read_text(encoding="ascii")
    portals: List[PortalEdge] = []
    cond_rules: List[PortalConditionRule] = []

    for sec_name, kv in parse_ini_sections(text):
        if sec_name.startswith("Portal."):
            fm = int(kv["from_map"])
            fe = int(kv["from_elev"])
            tm = int(kv["to_map"])
            te = int(kv["to_elev"])
            kind = int(kv.get("kind", str(PORTAL_SCRIPT)))
            tile = int(kv["tile"])
            pid = int(kv.get("pid", "0"))
            eid = int(kv.get("elev_id", "-1"))
            elv = int(kv.get("elev_lvl", "-1"))
            rpu = int(kv.get("rpu_only", "0"))
            cond = kv.get("cond", "").strip()
            script_ref = kv.get("script", "").strip().lower()

            if fe not in (0, 1, 2) or te not in (0, 1, 2):
                raise ValueError(f"[{sec_name}] invalid elevation fe={fe} te={te}")
            if kind not in range(7):
                raise ValueError(f"[{sec_name}] invalid portal kind {kind}")
            if not (0 <= tile < HEX_GRID_SIZE):
                raise ValueError(f"[{sec_name}] invalid tile {tile}")
            if rpu not in (0, 1):
                raise ValueError(f"[{sec_name}] invalid rpu_only {rpu}")
            if rpu == 0:
                if fm >= VANILLA_MAX_MAPS or (tm >= VANILLA_MAX_MAPS):
                    raise ValueError(f"[{sec_name}] rpu_only=0 references RPU map ({fm}->{tm})")
                if eid >= VANILLA_MAX_ELEVATORS:
                    raise ValueError(f"[{sec_name}] rpu_only=0 references RPU elevator {eid}")
            if valid_maps is not None:
                if fm not in valid_maps:
                    raise ValueError(f"[{sec_name}] from_map {fm} not in parsed maps")
                if tm != -1 and tm not in valid_maps:
                    raise ValueError(f"[{sec_name}] to_map {tm} not in parsed maps")
            if valid_scripts is not None and script_ref and script_ref not in valid_scripts:
                raise ValueError(f"[{sec_name}] script {script_ref!r} not in scripts.lst")
            if cond:
                validate_expr(cond, max_gvar=max_gvar)

            portals.append(PortalEdge(fm, fe, tm, te, kind, tile, pid, eid, elv, rpu, cond))

        elif sec_name.startswith("PortalCondition."):
            cond = kv["cond"].strip()
            validate_expr(cond, max_gvar=max_gvar)
            cond_rules.append(
                PortalConditionRule(
                    name=sec_name,
                    from_map=int(kv.get("from_map", "-1")),
                    from_elev=int(kv.get("from_elev", "-1")),
                    to_map=int(kv.get("to_map", "-1")),
                    to_elev=int(kv.get("to_elev", "-1")),
                    elev_id=int(kv.get("elev_id", "-1")),
                    cond=cond,
                )
            )
        else:
            raise ValueError(f"Unknown section [{sec_name}] in {ini_path.name}")

    return portals, cond_rules


@dataclass
class TopologyBuildResult:
    map_city: Dict[int, int]
    map_rpu: Dict[int, int]
    edges: List[PortalEdge]
    parsed_maps: Dict[int, ParsedMap]
    city_entries_all: Dict[int, List[Tuple[int, int, str]]]
    maps_meta: Dict[int, Dict[str, object]]
    cities_meta: Dict[int, Dict[str, object]]
    elevators: Dict[int, List[Tuple[int, int, int]]]
    stats: Dict[str, object]


def build_topology(game_dir: Path, vfs: GameVfs, protos: ProtoCache) -> TopologyBuildResult:
    maps_meta = parse_maps_txt(vfs.read_bytes("data\\maps.txt"))
    cities_meta = parse_city_txt(vfs.read_bytes("data\\city.txt"))
    scripts_list = parse_scripts_lst(vfs.read_bytes("scripts\\scripts.lst"))
    gvars_list = parse_gam_vars(vfs.read_bytes("data\\vault13.gam"))
    elevators = load_elevators(game_dir)

    zselev_ids = {i for i, nm in enumerate(scripts_list) if nm in ("zselev01.int", "zselev02.int")}

    # Parse all existing .map files from active VFS
    parsed_maps: Dict[int, ParsedMap] = {}
    parse_errors: List[Tuple[int, str, str]] = []
    for mid in sorted(maps_meta):
        mname = str(maps_meta[mid]["map_name"])
        key = f"maps\\{mname}.map"
        if not vfs.exists(key):
            continue
        try:
            parsed_maps[mid] = parse_map_bytes(mid, mname, vfs.read_bytes(key), protos)
        except Exception as exc:
            parse_errors.append((mid, mname, repr(exc)))

    if parse_errors:
        raise RuntimeError(f".map parse errors ({len(parse_errors)}): {parse_errors[:5]}")

    # Build Vanilla active-node baseline from master.dat (when available)
    vanilla_active_nodes: Set[Tuple[int, int]] = set()
    vanilla_maps_meta: Dict[int, Dict[str, object]] = {}
    if vfs.master_dat is not None and "data\\maps.txt" in vfs.master_dat.entries:
        vanilla_maps_meta = parse_maps_txt(vfs.master_dat.read_file("data\\maps.txt"))
        for mid in sorted(vanilla_maps_meta):
            mname = str(vanilla_maps_meta[mid]["map_name"])
            key = f"maps\\{mname}.map"
            if key in vfs.master_dat.entries:
                try:
                    vmp = parse_map_bytes(mid, mname, vfs.master_dat.read_file(key), protos)
                    for el in vmp.active_elevs:
                        vanilla_active_nodes.add((mid, el))
                except Exception:
                    pass
    else:
        for mid, mp in parsed_maps.items():
            if mid < VANILLA_MAX_MAPS:
                for el in mp.active_elevs:
                    vanilla_active_nodes.add((mid, el))

    # Build map_id -> city_id from city.txt
    lookup_to_mid: Dict[str, int] = {}
    for mid, minfo in maps_meta.items():
        ln = str(minfo["lookup_name"]).lower()
        lookup_to_mid[ln] = mid
        lookup_to_mid[ln.replace(" ", "_")] = mid
        lookup_to_mid[str(minfo["map_name"]).lower()] = mid

    map_city: Dict[int, int] = {}
    city_entries_all: Dict[int, List[Tuple[int, int, str]]] = defaultdict(list)
    for cid in sorted(cities_meta):
        for ent in cities_meta[cid]["entrances"]:
            ml = str(ent["map_lookup"]).lower()
            mid = lookup_to_mid.get(ml)
            if mid is None:
                mid = lookup_to_mid.get(ml.replace("_", " "))
            if mid is not None and mid in parsed_maps:
                if mid not in map_city:
                    map_city[mid] = cid
                e_elev = int(ent["elev"])
                if e_elev < 0:
                    e_elev = parsed_maps[mid].ent_elev
                city_entries_all[cid].append((mid, e_elev, str(ent["state"])))

    # Mark map rpu_only
    map_rpu: Dict[int, int] = {}
    for mid in sorted(parsed_maps):
        map_rpu[mid] = 1 if mid >= VANILLA_MAX_MAPS else 0

    def edge_is_rpu(fm: int, fe: int, tm: int, te: int, eid: int) -> int:
        if fm >= VANILLA_MAX_MAPS or tm >= VANILLA_MAX_MAPS or eid >= VANILLA_MAX_ELEVATORS:
            return 1
        if vanilla_active_nodes:
            if (fm, fe) not in vanilla_active_nodes:
                return 1
            if tm != -1 and (tm, te) not in vanilla_active_nodes:
                return 1
        return 0

    # Extract static portals from all parsed .map files
    raw_edges: List[PortalEdge] = []
    for mid, mp in sorted(parsed_maps.items()):
        sp_by_elev: Dict[int, List[int]] = defaultdict(list)
        for se, st, _rad, sidx, _sid in mp.spatial_scripts:
            if sidx in zselev_ids:
                sp_by_elev[se].append(st)

        for elev in mp.active_elevs:
            wm_tiles: List[int] = []
            eg_groups: Dict[Tuple[int, int], List[int]] = defaultdict(list)
            for obj in mp.objects_by_elev[elev]:
                if int(obj["flags"]) & 0x01:  # OBJECT_HIDDEN
                    continue
                otype = int(obj["otype"])
                tile = int(obj["tile"])
                pid = int(obj["pid"])
                extra = obj["extra"]
                assert isinstance(extra, dict)

                if otype == 5 and "exit_grid" in extra:
                    eg_map, _eg_tile, eg_elev, _eg_rot = extra["exit_grid"]
                    if eg_map <= 0:
                        wm_tiles.append(tile)
                    elif eg_map in parsed_maps and eg_elev in (0, 1, 2):
                        if not (eg_map == mid and eg_elev == elev):
                            eg_groups[(eg_map, eg_elev)].append(tile)

                elif otype == 2:
                    sub = extra.get("scenery_type", -1)
                    if sub in (1, 3, 4):  # STAIRS, LADDER_UP, LADDER_DOWN
                        dm = int(extra["dest_map"])
                        de = int(extra["dest_elev"])
                        dt = int(extra["dest_tile"])
                        if dt == 0x3FFFFFF or de not in (0, 1, 2):
                            continue
                        # proto_instance.cc:1679,1713,1747 -> destinationMap <= 0 means same map!
                        tm = mid if dm <= 0 else dm
                        if tm not in parsed_maps or (tm == mid and de == elev):
                            continue
                        kind = {1: PORTAL_STAIRS, 3: PORTAL_LADDER_UP, 4: PORTAL_LADDER_DOWN}[sub]
                        rpu = edge_is_rpu(mid, elev, tm, de, -1)
                        raw_edges.append(PortalEdge(mid, elev, tm, de, kind, tile, pid, -1, -1, rpu))

                    elif sub == 2:  # SCENERY_TYPE_ELEVATOR
                        etype = int(extra["elev_type"])
                        if etype not in elevators:
                            continue
                        stops = elevators[etype]
                        # Verify (mid, elev) is a real stop in elevator table & has nearby zselev trigger
                        if not any(m == mid and e == elev for m, e, _ in stops):
                            continue
                        sx, sy = tile % 200, tile // 200
                        nearby_sp = [
                            st for st in sp_by_elev[elev]
                            if abs((st % 200) - sx) <= 6 and abs((st // 200) - sy) <= 6
                        ]
                        if not nearby_sp:
                            continue
                        anchor_tile = min(
                            nearby_sp,
                            key=lambda st: (abs((st % 200) - sx) + abs((st // 200) - sy), st),
                        )
                        for lv_idx, (tm, te, _ttile) in enumerate(stops):
                            if tm == mid and te == elev:
                                continue
                            if tm not in parsed_maps or te not in (0, 1, 2):
                                continue
                            rpu = edge_is_rpu(mid, elev, tm, te, etype)
                            raw_edges.append(
                                PortalEdge(mid, elev, tm, te, PORTAL_ELEVATOR, anchor_tile, pid, etype, lv_idx, rpu)
                            )

            for rep_tile in cluster_exit_tiles(wm_tiles):
                rpu = edge_is_rpu(mid, elev, -1, 0, -1)
                raw_edges.append(PortalEdge(mid, elev, -1, 0, PORTAL_WORLDMAP_EXIT, rep_tile, 0, -1, -1, rpu))

            for (tm, te), tiles in sorted(eg_groups.items()):
                for rep_tile in cluster_exit_tiles(tiles):
                    rpu = edge_is_rpu(mid, elev, tm, te, -1)
                    raw_edges.append(PortalEdge(mid, elev, tm, te, PORTAL_EXIT_GRID, rep_tile, 0, -1, -1, rpu))

    static_edge_count = len(raw_edges)

    # Load and merge 00_script_portals.ini
    script_portals, cond_rules = load_script_portals_ini(
        SCRIPT_PORTALS_INI,
        max_gvar=len(gvars_list),
        valid_maps=set(parsed_maps.keys()),
        valid_scripts=set(scripts_list),
    )

    # Verify script portal rpu_only consistency against Vanilla master.dat elevations
    if vanilla_active_nodes:
        for sp in script_portals:
            if sp.rpu_only == 0:
                if (sp.from_map, sp.from_elev) not in vanilla_active_nodes:
                    raise ValueError(
                        f"Script portal {sp.format_line()} has rpu_only=0 but source ({sp.from_map}, e{sp.from_elev}) is RPU-only!"
                    )
                if sp.to_map != -1 and (sp.to_map, sp.to_elev) not in vanilla_active_nodes:
                    raise ValueError(
                        f"Script portal {sp.format_line()} has rpu_only=0 but target ({sp.to_map}, e{sp.to_elev}) is RPU-only!"
                    )

    # Apply conditional portal overrides to auto-extracted edges
    cond_applied = 0
    for edge in raw_edges:
        for rule in cond_rules:
            if rule.from_map != -1 and edge.from_map != rule.from_map:
                continue
            if rule.from_elev != -1 and edge.from_elev != rule.from_elev:
                continue
            if rule.to_map != -1 and edge.to_map != rule.to_map:
                continue
            if rule.to_elev != -1 and edge.to_elev != rule.to_elev:
                continue
            if rule.elev_id != -1 and edge.elev_id != rule.elev_id:
                continue
            edge.cond = rule.cond
            cond_applied += 1

    # Deduplicate and sort deterministically
    merged_map: Dict[Tuple[int, int, int, int, int, int, int, int], PortalEdge] = {}
    for e in raw_edges + script_portals:
        merged_map[e.dedup_key()] = e
    merged_edges = sorted(
        merged_map.values(),
        key=lambda e: (e.from_map, e.from_elev, e.to_map, e.to_elev, e.kind, e.elev_id, e.elev_lvl, e.tile),
    )

    # Propagate map_city for any unmapped map via undirected adjacency
    if len(map_city) < len(parsed_maps):
        undir: Dict[int, Set[int]] = defaultdict(set)
        for e in merged_edges:
            if e.to_map != -1:
                undir[e.from_map].add(e.to_map)
                undir[e.to_map].add(e.from_map)
        q_mc = deque(map_city.keys())
        while q_mc:
            cur_m = q_mc.popleft()
            for nb in undir[cur_m]:
                if nb not in map_city:
                    map_city[nb] = map_city[cur_m]
                    q_mc.append(nb)

    # Compute static vs merged BFS reachability proof
    def run_bfs_proof(
        edges_to_use: List[PortalEdge],
        vanilla_only: bool = False,
    ) -> Dict[str, object]:
        adj: Dict[Tuple[int, int], List[Tuple[int, int]]] = defaultdict(list)
        rev: Dict[Tuple[int, int], List[Tuple[int, int]]] = defaultdict(list)
        for e in edges_to_use:
            if vanilla_only and e.rpu_only == 1:
                continue
            u = (e.from_map, e.from_elev)
            v = (-1, 0) if e.to_map == -1 else (e.to_map, e.to_elev)
            adj[u].append(v)
            rev[v].append(u)

        # Worldmap enters city.txt ON entrances (or first entrance for areas with only OFF entries)
        for cid, ents in city_entries_all.items():
            if vanilla_only and cid >= VANILLA_MAX_CITIES:
                continue
            on_ents = [(m, el) for m, el, st in ents if st.lower() == "on"]
            use_ents = on_ents if on_ents else [(m, el) for m, el, _ in ents[:1]]
            for m, el in use_ents:
                if vanilla_only and (m >= VANILLA_MAX_MAPS or (m, el) not in vanilla_active_nodes):
                    continue
                adj[(-1, 0)].append((m, el))

        vis_fwd: Set[Tuple[int, int]] = {(-1, 0)}
        qf = deque([(-1, 0)])
        while qf:
            cur = qf.popleft()
            for nxt in adj[cur]:
                if nxt not in vis_fwd:
                    vis_fwd.add(nxt)
                    qf.append(nxt)

        vis_bwd: Set[Tuple[int, int]] = {(-1, 0)}
        qb = deque([(-1, 0)])
        while qb:
            cur = qb.popleft()
            for prev in rev[cur]:
                if prev not in vis_bwd:
                    vis_bwd.add(prev)
                    qb.append(prev)

        story_nodes: List[Tuple[int, int]] = []
        empty_story_nodes: List[Tuple[int, int]] = []
        nonempty_story_nodes: List[Tuple[int, int]] = []
        for mid, mp in sorted(parsed_maps.items()):
            cid = map_city.get(mid, -1)
            if cid in RANDOM_ENCOUNTER_CITIES or mid in NON_STORY_SHADOW_MAPS:
                continue
            if vanilla_only and mid >= VANILLA_MAX_MAPS:
                continue
            for el in mp.active_elevs:
                if vanilla_only and (mid, el) not in vanilla_active_nodes:
                    continue
                story_nodes.append((mid, el))
                objs = mp.objects_by_elev[el]
                has_content = any(
                    int(o["otype"]) == 1 or int(o["sidx"]) >= 0 for o in objs
                ) or any(se == el for se, _, _, _, _ in mp.spatial_scripts)
                if has_content:
                    nonempty_story_nodes.append((mid, el))
                else:
                    empty_story_nodes.append((mid, el))

        unreach_nonempty = [n for n in nonempty_story_nodes if n not in vis_fwd]
        no_escape_nonempty = [n for n in nonempty_story_nodes if n not in vis_bwd]
        return {
            "story_total": len(story_nodes),
            "story_nonempty": len(nonempty_story_nodes),
            "story_empty": len(empty_story_nodes),
            "reachable_nonempty": len(nonempty_story_nodes) - len(unreach_nonempty),
            "unreach_nonempty": unreach_nonempty,
            "no_escape_nonempty": no_escape_nonempty,
            "vis_fwd": vis_fwd,
            "vis_bwd": vis_bwd,
        }

    static_proof = run_bfs_proof(raw_edges, vanilla_only=False)
    merged_proof = run_bfs_proof(merged_edges, vanilla_only=False)
    vanilla_proof = run_bfs_proof(merged_edges, vanilla_only=True)

    # Hard assertions required by T1-A & SPEC.md section 4.1
    if len(parsed_maps) != 168:
        raise RuntimeError(f"Expected 168 parsed .map files, got {len(parsed_maps)}")
    if merged_proof["unreach_nonempty"]:
        raise RuntimeError(f"Non-empty story island(s) remain: {merged_proof['unreach_nonempty']}")
    if merged_proof["no_escape_nonempty"]:
        raise RuntimeError(f"Non-empty story node(s) have no escape to Worldmap: {merged_proof['no_escape_nonempty']}")
    if vanilla_proof["unreach_nonempty"]:
        raise RuntimeError(f"Vanilla subgraph non-empty island(s) remain: {vanilla_proof['unreach_nonempty']}")
    if vanilla_proof["no_escape_nonempty"]:
        raise RuntimeError(f"Vanilla subgraph non-empty node(s) have no escape: {vanilla_proof['no_escape_nonempty']}")

    for m_id, el, label in REQUIRED_ESCAPE_NODES:
        if (m_id, el) not in merged_proof["vis_bwd"]:
            raise RuntimeError(f"Required escape node {label} ({m_id}, e{el}) cannot reach Worldmap!")
        if m_id < VANILLA_MAX_MAPS and (m_id, el) not in vanilla_proof["vis_bwd"]:
            raise RuntimeError(f"Vanilla escape node {label} ({m_id}, e{el}) cannot reach Worldmap!")

    by_kind: Dict[str, int] = defaultdict(int)
    for e in merged_edges:
        by_kind[PORTAL_KIND_NAMES[e.kind]] += 1

    stats = {
        "maps_parsed": len(parsed_maps),
        "parse_errors": 0,
        "active_nodes_total": sum(len(mp.active_elevs) for mp in parsed_maps.values()),
        "story_nodes_total": merged_proof["story_total"],
        "story_nodes_nonempty": merged_proof["story_nonempty"],
        "story_nodes_empty": merged_proof["story_empty"],
        "static_edges": static_edge_count,
        "script_portals_added": len(script_portals),
        "cond_rules_applied": cond_applied,
        "merged_edges_total": len(merged_edges),
        "merged_edges_rpu_only": sum(1 for e in merged_edges if e.rpu_only == 1),
        "merged_edges_vanilla": sum(1 for e in merged_edges if e.rpu_only == 0),
        "edges_by_kind": dict(sorted(by_kind.items())),
        "static_unreach_nonempty": len(static_proof["unreach_nonempty"]),
        "static_no_escape_nonempty": len(static_proof["no_escape_nonempty"]),
        "merged_unreach_nonempty": len(merged_proof["unreach_nonempty"]),
        "merged_no_escape_nonempty": len(merged_proof["no_escape_nonempty"]),
        "vanilla_story_nonempty": vanilla_proof["story_nonempty"],
        "vanilla_unreach_nonempty": len(vanilla_proof["unreach_nonempty"]),
        "vanilla_no_escape_nonempty": len(vanilla_proof["no_escape_nonempty"]),
    }

    return TopologyBuildResult(
        map_city=map_city,
        map_rpu=map_rpu,
        edges=merged_edges,
        parsed_maps=parsed_maps,
        city_entries_all=city_entries_all,
        maps_meta=maps_meta,
        cities_meta=cities_meta,
        elevators=elevators,
        stats=stats,
    )


def write_map_portals_dat(out_path: Path, topo: TopologyBuildResult) -> None:
    lines: List[str] = [
        "# MapPortals v1",
        "# Generated by tools/build_quest_guidance_db.py --build",
        "# M <map_id> <city_id> <rpu_only:0|1>",
        "# E <from_map> <from_elev> <to_map(-1=WM)> <to_elev> <kind:0..6> <tile> <pid> <elev_id> <elev_lvl> <rpu_only> [cond_expr]",
        "# kind: 0=ExitGrid, 1=Stairs, 2=LadderUp, 3=LadderDown, 4=Elevator, 5=ScriptPortal, 6=WorldmapExit",
        "",
    ]
    for mid in sorted(topo.parsed_maps):
        cid = topo.map_city.get(mid, -1)
        rpu = topo.map_rpu.get(mid, 0)
        lines.append(f"M {mid} {cid} {rpu}")
    lines.append("")
    for e in topo.edges:
        lines.append(e.format_line())
    lines.append("")

    content = "\n".join(lines)
    content.encode("ascii")  # enforce pure ASCII
    _atomic_write_text(out_path, content, "ascii")


# =============================================================================
# 6. Procedure-Level .int Script Miner (--dump-draft)
# =============================================================================

NOISY_PROC_NAMES: Set[str] = {
    "destroy_p_proc",
    "damage_p_proc",
    "combat_p_proc",
    "look_at_p_proc",
    "description_p_proc",
}

SYSTEM_PROC_NAMES: Set[str] = {
    "start",
    "critter_p_proc",
    "map_enter_p_proc",
    "map_update_p_proc",
    "map_exit_p_proc",
    "timed_event_p_proc",
    "pickup_p_proc",
    "drop_p_proc",
    "push_p_proc",
    "use_p_proc",
    "use_obj_on_p_proc",
    "use_skill_on_p_proc",
    "spatial_p_proc",
}


@dataclass
class ScriptMiningInfo:
    script_index: int
    script_name: str
    # gvar -> list of (proc_name, is_dialog, written_val_or_None, is_bitmask)
    gvar_writes: Dict[int, List[Tuple[str, bool, Optional[int], bool]]] = field(default_factory=lambda: defaultdict(list))
    gvar_reads: Dict[int, Set[str]] = field(default_factory=lambda: defaultdict(set))
    gvar_bitmasks: Dict[int, Set[int]] = field(default_factory=lambda: defaultdict(set))
    iq_gated: bool = False
    iq_thresholds: Set[int] = field(default_factory=set)
    item_pids_checked: Set[int] = field(default_factory=set)
    hostile_lvars: Set[int] = field(default_factory=set)
    town_enemy_gvars: Set[int] = field(default_factory=set)


# Stack effect table (pop_count, push_count) for common Fallout 2 VM opcodes
# Verified against engine/src/interpreter.h & engine/src/interpreter_extra.cc
VM_OPCODE_STACK_EFFECTS: Dict[int, Tuple[int, int]] = {
    0x8000: (0, 0),  # noop
    0x8002: (0, 0),  # enter_critical_section
    0x8003: (0, 0),  # leave_critical_section
    0x800C: (0, 1),  # a_to_d
    0x800D: (1, 0),  # d_to_a
    0x8012: (1, 1),  # fetch_global
    0x8013: (2, 0),  # store_global
    0x8014: (1, 1),  # fetch_external
    0x8015: (2, 0),  # store_external
    0x801A: (1, 0),  # pop
    0x8027: (1, 0),  # check_proc_arg_count
    0x8028: (1, 1),  # lookup_proc_by_name
    0x802D: (1, 1),  # fetch_proc_address
    0x8031: (2, 0),  # store
    0x8032: (1, 1),  # fetch
    0x8033: (2, 1),  # ==
    0x8034: (2, 1),  # !=
    0x8035: (2, 1),  # <=
    0x8036: (2, 1),  # >=
    0x8037: (2, 1),  # <
    0x8038: (2, 1),  # >
    0x803B: (2, 1),  # *
    0x803C: (2, 1),  # /
    0x803D: (2, 1),  # %
    0x803E: (2, 1),  # and
    0x803F: (2, 1),  # or
    0x8042: (2, 1),  # bwxor
    0x8044: (1, 1),  # floor
    0x8045: (1, 1),  # not
    0x804A: (0, 0),  # start_critical
    0x804B: (0, 0),  # end_critical
    # Common engine opcodes (interpreter_extra.cc)
    0x80A1: (1, 0),  # give_exp_points
    0x80A2: (1, 0),  # scr_return
    0x80A3: (1, 0),  # play_sfx
    0x80A4: (1, 1),  # obj_name
    0x80A6: (1, 1),  # get_pc_stat
    0x80A7: (3, 1),  # tile_contains_pid_obj
    0x80AA: (2, 1),  # has_skill
    0x80AB: (2, 1),  # using_skill
    0x80AC: (3, 1),  # roll_vs_skill
    0x80AD: (3, 1),  # skill_contest
    0x80AE: (3, 1),  # do_check
    0x80AF: (1, 1),  # is_success
    0x80B0: (1, 1),  # is_critical
    0x80B1: (1, 1),  # how_much
    0x80B2: (3, 0),  # mark_area_known
    0x80B4: (2, 1),  # random
    0x80B6: (3, 1),  # move_to
    0x80B7: (4, 1),  # create_object_sid
    0x80B8: (1, 0),  # display_msg
    0x80B9: (0, 0),  # script_overrides
    0x80BB: (3, 1),  # tile_contains_obj_pid
    0x80BC: (0, 1),  # self_obj
    0x80BD: (0, 1),  # source_obj
    0x80BE: (0, 1),  # target_obj
    0x80C0: (0, 1),  # obj_being_used_with
    0x80C3: (1, 1),  # map_var
    0x80C4: (2, 0),  # set_map_var
    0x80C7: (0, 1),  # script_action
    0x80C8: (1, 1),  # obj_type
    0x80C9: (1, 1),  # obj_item_subtype
    0x80CB: (3, 1),  # set_critter_stat
    0x80D2: (2, 1),  # tile_distance
    0x80D3: (2, 1),  # tile_distance_objs
    0x80D4: (1, 1),  # tile_num
    0x80D5: (3, 1),  # tile_num_in_direction
    0x80D8: (2, 0),  # add_obj_to_inven
    0x80D9: (2, 0),  # rm_obj_from_inven
    0x80DC: (2, 1),  # obj_can_see_obj
    0x80DE: (5, 0),  # start_gdialog
    0x80DF: (0, 0),  # end_dialogue
    0x80E0: (1, 0),  # dialogue_reaction
    0x80E1: (4, 1),  # metarule3
    0x80E3: (2, 0),  # set_obj_visibility
    0x80E4: (2, 0),  # load_map
    0x80E8: (2, 0),  # critter_heal
    0x80EA: (0, 1),  # game_time
    0x80EB: (0, 1),  # game_time_in_seconds
    0x80EC: (1, 1),  # elevation
    0x80ED: (2, 0),  # kill_critter
    0x80EF: (2, 0),  # critter_damage
    0x80F0: (3, 0),  # add_timer_event
    0x80F1: (1, 0),  # rm_timer_event
    0x80F2: (1, 1),  # game_ticks
    0x80F3: (3, 1),  # has_trait
    0x80F4: (1, 0),  # destroy_object
    0x80F5: (2, 1),  # obj_can_hear_obj
    0x80F6: (0, 1),  # game_time_hour
    0x80F7: (0, 1),  # fixed_param
    0x80FA: (0, 1),  # action_being_used
    0x80FB: (1, 1),  # critter_state
    0x80FC: (1, 0),  # game_time_advance
    0x80FF: (3, 1),  # critter_attempt_placement
    0x8100: (1, 1),  # obj_pid
    0x8101: (0, 1),  # cur_map_index
    0x8104: (2, 1),  # proto_data
    0x8105: (2, 1),  # message_str
    0x8106: (2, 1),  # critter_inven_obj
    0x810A: (3, 0),  # float_msg
    0x810B: (2, 1),  # metarule
    0x8115: (1, 0),  # play_gmovie
    0x8116: (3, 0),  # add_mult_objs_to_inven
    0x8117: (3, 1),  # rm_mult_objs_from_inven
    0x8118: (0, 1),  # get_month
    0x8119: (0, 1),  # get_day
    0x811C: (0, 0),  # gsay_start
    0x811D: (0, 0),  # gsay_end
    0x811E: (2, 0),  # gsay_reply
    0x811F: (4, 0),  # gsay_option
    0x8120: (3, 0),  # gsay_message
    0x8124: (1, 0),  # party_add
    0x8125: (1, 0),  # party_remove
    0x8128: (0, 1),  # combat_is_initialized
    0x8129: (1, 0),  # gdialog_mod_barter
    0x812A: (0, 1),  # difficulty_level
    0x812D: (1, 1),  # obj_is_locked
    0x812E: (1, 0),  # obj_lock
    0x812F: (1, 0),  # obj_unlock
    0x8130: (1, 1),  # obj_is_open
    0x8131: (1, 0),  # obj_open
    0x8132: (1, 0),  # obj_close
    0x8133: (0, 0),  # game_ui_disable
    0x8134: (0, 0),  # game_ui_enable
    0x8136: (1, 0),  # gfade_out
    0x8137: (1, 0),  # gfade_in
    0x8138: (1, 1),  # item_caps_total
    0x8139: (2, 1),  # item_caps_adjust
    0x813C: (3, 1),  # critter_mod_skill
    0x8144: (2, 1),  # destroy_mult_objs
    0x814B: (1, 1),  # party_member_obj
    0x814F: (0, 1),  # combat_difficulty
    0x8154: (1, 0),  # debug_msg
}


def mine_int_script(
    script_index: int,
    script_name: str,
    data: bytes,
    enemy_gvar_ids: Set[int],
    max_gvar: int = 796,
) -> Optional[ScriptMiningInfo]:
    if len(data) < 46:
        return None
    proc_count = struct.unpack_from(">I", data, 42)[0]
    ioff = 46 + proc_count * 24
    if ioff + 4 > len(data):
        return None
    ilen = struct.unpack_from(">I", data, ioff)[0]
    soff = ioff + 4 + ilen + 4
    if soff + 4 > len(data):
        return None
    slen = struct.unpack_from(">I", data, soff)[0]
    code_off = soff + 4 if slen == 0xFFFFFFFF else soff + 4 + slen + 4
    if code_off > len(data):
        return None

    procs: List[Tuple[int, str]] = []
    for i in range(proc_count):
        noff, _pflags, _ptime, _coff, boff, _argc = struct.unpack_from(">IIIIII", data, 46 + i * 24)
        end = data.find(b"\x00", ioff + noff, soff - 4)
        nm = data[ioff + noff:end].decode("ascii", errors="replace") if end != -1 else f"proc_{i}"
        if boff >= code_off:
            procs.append((boff, nm))
    procs.sort(key=lambda x: x[0])

    # Build procedure offset slices
    proc_ranges: List[Tuple[int, int, str]] = []
    for idx, (boff, nm) in enumerate(procs):
        end_off = procs[idx + 1][0] if idx + 1 < len(procs) else len(data)
        proc_ranges.append((boff, end_off, nm))

    info = ScriptMiningInfo(script_index=script_index, script_name=script_name)

    def pop_n(stk: List[Tuple[str, object]], n: int) -> None:
        if n <= 0:
            return
        if len(stk) >= n:
            del stk[-n:]
        else:
            stk.clear()

    for p_start, p_end, pname in proc_ranges:
        plower = pname.lower()
        is_noisy = plower in NOISY_PROC_NAMES
        is_dialog = (
            plower == "talk_p_proc"
            or plower.startswith("node")
            or (plower not in NOISY_PROC_NAMES and plower not in SYSTEM_PROC_NAMES)
        )
        is_hostile_proc = plower in ("combat_p_proc", "critter_p_proc", "damage_p_proc", "talk_p_proc")

        stack: List[Tuple[str, object]] = []
        pos = p_start
        while pos + 2 <= p_end:
            op = struct.unpack_from(">H", data, pos)[0]
            pos += 2
            if op == 0xC001:  # push int
                if pos + 4 > p_end:
                    break
                val = struct.unpack_from(">i", data, pos)[0]
                pos += 4
                stack.append(("int", val))
            elif op == 0xA001:  # push float
                if pos + 4 > p_end:
                    break
                pos += 4
                stack.append(("float", None))
            elif op == 0x9001:  # push static string
                if pos + 4 > p_end:
                    break
                pos += 4
                stack.append(("str", None))
            elif op == 0x8018:  # swap
                if len(stack) >= 2:
                    stack[-2], stack[-1] = stack[-1], stack[-2]
            elif op == 0x801B:  # dup
                if stack:
                    stack.append(stack[-1])
            elif op == 0x8039:  # add
                pushed: Tuple[str, object] = ("unk", None)
                if len(stack) >= 2:
                    a, b = stack[-2], stack[-1]
                    if a[0] == "int" and b[0] == "int":
                        pushed = ("int", int(a[1]) + int(b[1]))
                pop_n(stack, 2)
                stack.append(pushed)
            elif op == 0x803A:  # sub
                pushed = ("unk", None)
                if len(stack) >= 2:
                    a, b = stack[-2], stack[-1]
                    if a[0] == "int" and b[0] == "int":
                        pushed = ("int", int(a[1]) - int(b[1]))
                pop_n(stack, 2)
                stack.append(pushed)
            elif op == 0x8043:  # bwnot
                if stack and stack[-1][0] == "int":
                    stack[-1] = ("int", ~int(stack[-1][1]))
                else:
                    pop_n(stack, 1)
                    stack.append(("unk", None))
            elif op == 0x8046:  # negate (used for negative IQ like giq_option(-3, ...))
                if stack and stack[-1][0] == "int":
                    stack[-1] = ("int", -int(stack[-1][1]))
                else:
                    pop_n(stack, 1)
                    stack.append(("unk", None))
            elif op == 0x80BF:  # dude_obj
                stack.append(("dude", None))
            elif op == 0x80C5:  # global_var(idx)
                if stack and stack[-1][0] == "int":
                    gv = int(stack[-1][1])
                    if 0 <= gv < max_gvar:
                        if not is_noisy:
                            info.gvar_reads[gv].add(pname)
                        if gv in enemy_gvar_ids:
                            info.town_enemy_gvars.add(gv)
                        stack[-1] = ("gvar", gv)
                    else:
                        stack[-1] = ("unk", None)
                else:
                    pop_n(stack, 1)
                    stack.append(("unk", None))
            elif op == 0x80C6:  # set_global_var(idx, val)
                if len(stack) >= 2 and stack[-2][0] == "int":
                    gv = int(stack[-2][1])
                    v_tok = stack[-1]
                    if 0 <= gv < max_gvar and not is_noisy:
                        if v_tok[0] == "int":
                            info.gvar_writes[gv].append((pname, is_dialog, int(v_tok[1]), False))
                        elif v_tok[0] == "bwor_gvar":
                            mask_gv, mask_val = v_tok[1]
                            info.gvar_writes[gv].append((pname, is_dialog, mask_val, True))
                            if mask_gv == gv and mask_val is not None:
                                info.gvar_bitmasks[gv].add(mask_val)
                        else:
                            info.gvar_writes[gv].append((pname, is_dialog, None, False))
                pop_n(stack, 2)
            elif op == 0x8040:  # bwand
                if len(stack) >= 2:
                    a, b = stack[-2], stack[-1]
                    if a[0] == "gvar" and b[0] == "int" and not is_noisy and int(b[1]) > 0:
                        info.gvar_bitmasks[int(a[1])].add(int(b[1]))
                    elif b[0] == "gvar" and a[0] == "int" and not is_noisy and int(a[1]) > 0:
                        info.gvar_bitmasks[int(b[1])].add(int(a[1]))
                pop_n(stack, 2)
                stack.append(("unk", None))
            elif op == 0x8041:  # bwor
                pushed = ("unk", None)
                if len(stack) >= 2:
                    a, b = stack[-2], stack[-1]
                    if a[0] == "gvar" and b[0] == "int" and int(b[1]) > 0:
                        pushed = ("bwor_gvar", (int(a[1]), int(b[1])))
                        if not is_noisy:
                            info.gvar_bitmasks[int(a[1])].add(int(b[1]))
                    elif b[0] == "gvar" and a[0] == "int" and int(a[1]) > 0:
                        pushed = ("bwor_gvar", (int(b[1]), int(a[1])))
                        if not is_noisy:
                            info.gvar_bitmasks[int(b[1])].add(int(a[1]))
                pop_n(stack, 2)
                stack.append(pushed)
            elif op == 0x80CA:  # get_critter_stat(obj, stat)
                if len(stack) >= 2 and stack[-2][0] == "dude" and stack[-1] == ("int", 4) and not is_noisy:
                    info.iq_gated = True
                    info.iq_thresholds.add(4)
                pop_n(stack, 2)
                stack.append(("unk", None))
            elif op == 0x8121:  # giq_option(iq, list, msg, proc, react)
                if len(stack) >= 5 and stack[-5][0] == "int" and not is_noisy:
                    iq_v = int(stack[-5][1])
                    if -10 <= iq_v <= 10 and iq_v != 0:
                        if iq_v >= 4:
                            info.iq_gated = True
                        info.iq_thresholds.add(iq_v)
                pop_n(stack, 5)
            elif op in (0x80BA, 0x810D):  # obj_is_carrying_obj_pid / obj_carrying_pid_obj
                if len(stack) >= 2 and stack[-2][0] == "dude" and stack[-1][0] == "int" and not is_noisy:
                    pid_v = int(stack[-1][1])
                    if 1 <= pid_v <= 1000:
                        info.item_pids_checked.add(pid_v)
                pop_n(stack, 2)
                stack.append(("unk", None))
            elif op in (0x80C1, 0x80C2):  # local_var / set_local_var
                if is_hostile_proc:
                    if op == 0x80C1 and stack and stack[-1][0] == "int":
                        lv = int(stack[-1][1])
                        if 0 <= lv <= 10:
                            info.hostile_lvars.add(lv)
                    elif op == 0x80C2 and len(stack) >= 2 and stack[-2][0] == "int":
                        lv = int(stack[-2][1])
                        if 0 <= lv <= 10:
                            info.hostile_lvars.add(lv)
                if op == 0x80C1:
                    pop_n(stack, 1)
                    stack.append(("unk", None))
                else:
                    pop_n(stack, 2)
            elif op in VM_OPCODE_STACK_EFFECTS:
                p_cnt, push_cnt = VM_OPCODE_STACK_EFFECTS[op]
                pop_n(stack, p_cnt)
                for _ in range(push_cnt):
                    stack.append(("unk", None))
            else:
                # Control flow, procedure calls, or unrecognized sfall opcodes: reset abstract stack
                stack.clear()

    return info


def dump_quest_drafts(game_dir: Path, out_dir: Path) -> None:
    vfs = GameVfs(game_dir)
    protos = ProtoCache(vfs)
    topo = build_topology(game_dir, vfs, protos)

    quests_hf = parse_quests_txt(vfs.read_bytes("data\\quests.txt"))
    scripts_list = parse_scripts_lst(vfs.read_bytes("scripts\\scripts.lst"))
    gvars_list = parse_gam_vars(vfs.read_bytes("data\\vault13.gam"))
    gvar_names = {idx: name for idx, name, _ in gvars_list}
    enemy_gvar_ids = {idx for idx, name, _ in gvars_list if "ENEMY" in name.upper()}

    # Vanilla quests baseline for rpu_only tagging (preserve Vanilla quests whose thresholds RPU tweaked)
    vanilla_by_loc_gvar: Dict[Tuple[int, int], Tuple[int, int]] = {}
    vanilla_by_gvar: Dict[int, List[Tuple[int, int, int]]] = defaultdict(list)
    if vfs.master_dat is not None and "data\\quests.txt" in vfs.master_dat.entries:
        for loc, _desc, gv, disp, comp in parse_quests_txt(vfs.master_dat.read_file("data\\quests.txt")):
            vanilla_by_loc_gvar[(loc, gv)] = (disp, comp)
            vanilla_by_gvar[gv].append((loc, disp, comp))

    # Load English & Chinese quests.msg + map.msg for rich draft comments
    qmsg_en = parse_msg_file(decode_msg_bytes(vfs.read_bytes("text\\english\\game\\quests.msg"), False)) if vfs.exists("text\\english\\game\\quests.msg") else {}
    qmsg_zh = parse_msg_file(decode_msg_bytes(vfs.read_bytes("text\\chs\\game\\quests.msg"), True)) if vfs.exists("text\\chs\\game\\quests.msg") else {}
    mmsg_en = parse_msg_file(decode_msg_bytes(vfs.read_bytes("text\\english\\game\\map.msg"), False)) if vfs.exists("text\\english\\game\\map.msg") else {}
    mmsg_zh = parse_msg_file(decode_msg_bytes(vfs.read_bytes("text\\chs\\game\\map.msg"), True)) if vfs.exists("text\\chs\\game\\map.msg") else {}

    # Build script placement index across all 168 maps
    script_placements: Dict[int, List[Dict[str, object]]] = defaultdict(list)
    for mid, mp in sorted(topo.parsed_maps.items()):
        cid = topo.map_city.get(mid, -1)
        for elev in mp.active_elevs:
            for o in mp.objects_by_elev[elev]:
                sidx = int(o["sidx"])
                if sidx < 0:
                    continue
                pid = int(o["pid"])
                script_placements[sidx].append({
                    "map_id": mid,
                    "map_name": mp.map_name,
                    "city_id": cid,
                    "elev": elev,
                    "tile": int(o["tile"]),
                    "pid": pid,
                    "otype": int(o["otype"]),
                    "name": protos.get_name(pid),
                })

    # Mine all .int scripts in scripts.lst
    mined_scripts: Dict[int, ScriptMiningInfo] = {}
    for sidx, sname in enumerate(scripts_list):
        key = f"scripts\\{sname}"
        if not vfs.exists(key):
            continue
        mi = mine_int_script(sidx, sname, vfs.read_bytes(key), enemy_gvar_ids, max_gvar=len(gvars_list))
        if mi is not None:
            mined_scripts[sidx] = mi

    # Index by GVAR
    gvar_to_scripts: Dict[int, List[ScriptMiningInfo]] = defaultdict(list)
    for mi in mined_scripts.values():
        for gv in mi.gvar_writes:
            gvar_to_scripts[gv].append(mi)

    # Analyze all 157 quests
    quest_records: List[Dict[str, object]] = []
    giver_hit_total = 0
    giver_le2 = 0
    turnin_hit_total = 0
    turnin_le2 = 0

    for q_idx, (loc_msg, desc_msg, gvar, disp_val, comp_val) in enumerate(quests_hf):
        van_thresh: Optional[Tuple[int, int]] = None
        if (loc_msg, gvar) in vanilla_by_loc_gvar:
            is_rpu = 0
            v_disp, v_comp = vanilla_by_loc_gvar[(loc_msg, gvar)]
            if (v_disp, v_comp) != (disp_val, comp_val):
                van_thresh = (v_disp, v_comp)
        elif any(vd == disp_val and vc == comp_val for _vl, vd, vc in vanilla_by_gvar.get(gvar, [])):
            is_rpu = 0
        else:
            is_rpu = 1
        city_id = loc_msg - 1500
        gvar_name = gvar_names.get(gvar, f"GVAR_{gvar}")
        desc_en = qmsg_en.get(desc_msg, "")
        desc_zh = qmsg_zh.get(desc_msg, "")
        loc_en = mmsg_en.get(loc_msg, f"Loc_{loc_msg}")
        loc_zh = mmsg_zh.get(loc_msg, loc_en)

        givers: List[Dict[str, object]] = []
        turnins: List[Dict[str, object]] = []
        non_dialog_writers: List[Dict[str, object]] = []
        fail_vals: Set[int] = set()
        bitmasks_seen: Set[int] = set()
        iq_clues: Set[int] = set()
        item_clues: Dict[int, str] = {}
        town_enemies: Set[int] = set()

        for mi in gvar_to_scripts.get(gvar, []):
            writes = mi.gvar_writes[gvar]
            dialog_vals: List[Tuple[str, Optional[int], bool]] = []
            other_vals: List[Tuple[str, Optional[int], bool]] = []
            for pname, is_dlg, val, is_bm in writes:
                if is_dlg:
                    dialog_vals.append((pname, val, is_bm))
                else:
                    other_vals.append((pname, val, is_bm))
                if val is not None and (val < 0 or val > comp_val):
                    fail_vals.add(val)
            bitmasks_seen |= mi.gvar_bitmasks.get(gvar, set())

            is_giver = False
            is_turnin = False
            g_procs: List[str] = []
            t_procs: List[str] = []
            for pname, val, is_bm in dialog_vals:
                if val is None:
                    is_giver = True
                    g_procs.append(f"{pname}(dyn)")
                elif is_bm:
                    if val == disp_val or (val & disp_val):
                        is_giver = True
                        g_procs.append(f"{pname}(|=0x{val:x})")
                    if val == comp_val or (val & comp_val):
                        is_turnin = True
                        t_procs.append(f"{pname}(|=0x{val:x})")
                    if not (val & disp_val) and not (val & comp_val):
                        is_giver = True
                        g_procs.append(f"{pname}(|=0x{val:x})")
                else:
                    if disp_val <= val < comp_val:
                        is_giver = True
                        g_procs.append(f"{pname}={val}")
                    elif val >= comp_val:
                        is_turnin = True
                        t_procs.append(f"{pname}={val}")
                    elif val < disp_val and val > 0:
                        is_giver = True
                        g_procs.append(f"{pname}={val}")

            placements = script_placements.get(mi.script_index, [])
            # Prefer placements matching quest's city_id
            sorted_places = sorted(
                placements,
                key=lambda pl: (0 if pl["city_id"] == city_id else 1, pl["map_id"], pl["elev"], pl["tile"]),
            )
            entry_base = {
                "script_index": mi.script_index,
                "script_name": mi.script_name,
                "iq_gated": mi.iq_gated,
                "iq_thresholds": sorted(mi.iq_thresholds),
                "hostile_lvars": sorted(mi.hostile_lvars),
                "town_enemy_gvars": sorted(mi.town_enemy_gvars),
                "item_pids": sorted(mi.item_pids_checked)[:12],
                "placements": sorted_places[:4],
            }
            if is_giver:
                givers.append({**entry_base, "procs": sorted(set(g_procs))[:8]})
            if is_turnin:
                turnins.append({**entry_base, "procs": sorted(set(t_procs))[:8]})
            if not is_giver and not is_turnin and other_vals:
                non_dialog_writers.append({
                    **entry_base,
                    "procs": sorted(set(f"{p}={v}" for p, v, _ in other_vals))[:6],
                })
            if is_giver or is_turnin:
                if mi.iq_gated:
                    iq_clues |= {t for t in mi.iq_thresholds if t >= 4}
                for ipid in mi.item_pids_checked:
                    item_clues[ipid] = protos.get_name(ipid)
                town_enemies |= mi.town_enemy_gvars

        # Sort candidates preferring in-city placements and critter objects
        def cand_rank(c: Dict[str, object]) -> Tuple[int, int, int]:
            pls = c["placements"]
            in_city = 0 if any(p["city_id"] == city_id for p in pls) else 1
            has_critter = 0 if any(p["otype"] == 1 for p in pls) else 1
            return (in_city, has_critter, int(c["script_index"]))

        givers.sort(key=cand_rank)
        turnins.sort(key=cand_rank)

        if givers:
            giver_hit_total += 1
            if len(givers) <= 2:
                giver_le2 += 1
        if turnins:
            turnin_hit_total += 1
            if len(turnins) <= 2:
                turnin_le2 += 1

        # Build clean ASCII quest section slug
        slug_base = re.sub(r"[^A-Za-z0-9]+", "", gvar_name.replace("GVAR_", "").title())
        section_id = f"Quest.{slug_base}_{q_idx:03d}"

        quest_records.append({
            "quest_txt_idx": q_idx,
            "section_id": section_id,
            "location_msg": loc_msg,
            "city_id": city_id,
            "loc_en": loc_en,
            "loc_zh": loc_zh,
            "desc_msg": desc_msg,
            "desc_en": desc_en,
            "desc_zh": desc_zh,
            "gvar": gvar,
            "gvar_name": gvar_name,
            "display_val": disp_val,
            "completed_val": comp_val,
            "vanilla_thresholds": list(van_thresh) if van_thresh is not None else None,
            "rpu_only": is_rpu,
            "givers": givers,
            "turnins": turnins,
            "non_dialog_writers": non_dialog_writers,
            "fail_vals": sorted(fail_vals),
            "bitmasks": sorted(bitmasks_seen),
            "iq_clues": sorted(iq_clues),
            "item_clues": [{"pid": k, "name": v} for k, v in sorted(item_clues.items())[:15]],
            "town_enemy_gvars": sorted(town_enemies),
        })

    out_dir.mkdir(parents=True, exist_ok=True)

    # Emit 5 chapter-organized draft INI files
    by_loc: Dict[int, List[Dict[str, object]]] = defaultdict(list)
    for rec in quest_records:
        by_loc[int(rec["location_msg"])].append(rec)

    shard_summaries: List[Tuple[str, int]] = []
    for shard_stem, shard_title, locs in SHARD_CHAPTER_GROUPS:
        shard_quests: List[Dict[str, object]] = []
        for lm in locs:
            shard_quests.extend(by_loc.get(lm, []))
        shard_summaries.append((shard_stem, len(shard_quests)))

        lines: List[str] = [
            f"; =============================================================================",
            f"; DRAFT Quest Guidance Shard: {shard_stem}.ini ({len(shard_quests)} quests)",
            f"; Region: {shard_title}",
            f"; Generated procedurally by tools/build_quest_guidance_db.py --dump-draft",
            f"; Review & refine into tools/quest_db_src/{shard_stem}.ini (pure ASCII for final!)",
            f"; =============================================================================",
            "",
        ]
        for rec in shard_quests:
            g_cands = rec["givers"]
            t_cands = rec["turnins"]
            nd_cands = rec["non_dialog_writers"]
            top_g = g_cands[0] if g_cands else (nd_cands[0] if nd_cands else None)
            top_t = t_cands[0] if t_cands else top_g

            lines.append(f"; -----------------------------------------------------------------------------")
            lines.append(f"; quests.txt #{rec['quest_txt_idx']:03d} | {rec['loc_en']} ({rec['loc_zh']}) | {rec['gvar_name']} ({rec['gvar']})")
            lines.append(f"; EN [{rec['desc_msg']}]: {rec['desc_en']}")
            if rec["desc_zh"]:
                lines.append(f"; ZH [{rec['desc_msg']}]: {rec['desc_zh']}")
            if rec["vanilla_thresholds"] is not None:
                vd, vc = rec["vanilla_thresholds"]
                lines.append(
                    f"; NOTE: Vanilla quests.txt uses display_val={vd}, completed_val={vc} "
                    f"(HF/RPU uses {rec['display_val']}/{rec['completed_val']}; verify stage thresholds!)"
                )
            if g_cands:
                gs = ", ".join(f"[{c['script_index']}]{c['script_name']}({','.join(c['procs'][:3])})" for c in g_cands[:4])
                lines.append(f"; Giver candidates ({len(g_cands)}): {gs}")
            else:
                lines.append("; Giver candidates (0): NONE in dialog procs (check non-dialog writers below)")
            if t_cands:
                ts = ", ".join(f"[{c['script_index']}]{c['script_name']}({','.join(c['procs'][:3])})" for c in t_cands[:4])
                lines.append(f"; Turn-in candidates ({len(t_cands)}): {ts}")
            if nd_cands:
                nds = ", ".join(f"[{c['script_index']}]{c['script_name']}({','.join(c['procs'][:2])})" for c in nd_cands[:3])
                lines.append(f"; Non-dialog writers: {nds}")
            if rec["bitmasks"]:
                bms = ", ".join(f"0x{b:x}({b})" for b in rec["bitmasks"][:8])
                lines.append(f"; BITMASK GVAR clues: {bms}")
            if rec["fail_vals"]:
                lines.append(f"; Fail/alt values written: {rec['fail_vals'][:10]}")
            if rec["iq_clues"]:
                lines.append(f"; IQ gate clues: stat(4)>={min(rec['iq_clues'])} (thresholds: {rec['iq_clues']})")
            if rec["item_clues"]:
                ic = ", ".join(f"{x['pid']}({x['name']})" for x in rec["item_clues"][:8])
                lines.append(f"; Item PID checks in dialog: {ic}")
            if rec["town_enemy_gvars"]:
                eg = ", ".join(f"{g}({gvar_names.get(g, '?')})" for g in rec["town_enemy_gvars"][:4])
                lines.append(f"; Town enemy GVAR clues: {eg}")

            lines.append(f"[{rec['section_id']}]")
            lines.append(f"location_msg={rec['location_msg']}")
            lines.append(f"gvar={rec['gvar']}")
            lines.append(f"display_val={rec['display_val']}")
            lines.append(f"completed_val={rec['completed_val']}")
            lines.append(f"rpu_only={rec['rpu_only']}")
            if rec["town_enemy_gvars"]:
                lines.append(f"town_enemy_gvar={rec['town_enemy_gvars'][0]}")
            if top_g and top_g["hostile_lvars"]:
                hlv = 5 if 5 in top_g["hostile_lvars"] else top_g["hostile_lvars"][0]
                lines.append(f"hostile_lvar={hlv}")

            # Giver block
            g_pl = top_g["placements"][0] if (top_g and top_g["placements"]) else None
            if top_g and g_pl:
                lines.append(f"giver_map={g_pl['map_id']}")
                lines.append(f"giver_elev={g_pl['elev']}")
                lines.append(f"giver_script={top_g['script_index']}")
                lines.append(f"giver_pid={g_pl['pid']}")
                lines.append(f"giver_tile={g_pl['tile']}")
                cond_parts = [f"gvar({rec['gvar']})<{rec['display_val']}"]
                if top_g["iq_gated"]:
                    cond_parts.append("stat(4)>=4")
                if top_g["hostile_lvars"]:
                    hlv = 5 if 5 in top_g["hostile_lvars"] else top_g["hostile_lvars"][0]
                    cond_parts.append(f"lvar({hlv})==0")
                lines.append(f"; DRAFT giver_cond (verify before enabling!): {' & '.join(cond_parts)}")
                lines.append(f"giver_cond={' & '.join(cond_parts)}")
            else:
                lines.append("; TODO: no static placement found for giver (verify manually or omit giver_cond)")

            # Stage 1 template
            t_pl = top_t["placements"][0] if (top_t and top_t["placements"]) else g_pl
            lines.append(f"stage1_cond=gvar({rec['gvar']})>={rec['display_val']}")
            lines.append("stage1_mode=exact")
            if t_pl and top_t:
                lines.append(f"stage1_city={t_pl['city_id'] if t_pl['city_id'] >= 0 else rec['city_id']}")
                lines.append(f"stage1_map={t_pl['map_id']}")
                lines.append(f"stage1_elev={t_pl['elev']}")
                lines.append(f"stage1_script={top_t['script_index']}")
                lines.append(f"stage1_pid={t_pl['pid']}")
                lines.append(f"stage1_tile={t_pl['tile']}")
            else:
                lines.append(f"stage1_city={rec['city_id']}")
                lines.append("; TODO: fill stage1_map / stage1_elev / stage1_script / stage1_tile")
            lines.append("stage1_ready_to_turnin=1")
            lines.append("")

        (out_dir / f"{shard_stem}.draft.ini").write_text("\n".join(lines), encoding="utf-8", newline="\n")

    # Emit structured JSON index for programmatic lookup by Wave 2B & Wave 4 workers
    index_payload = {
        "stats": {
            "total_quests": len(quest_records),
            "scripts_mined": len(mined_scripts),
            "giver_hit": giver_hit_total,
            "giver_le2": giver_le2,
            "turnin_hit": turnin_hit_total,
            "turnin_le2": turnin_le2,
            "topology": topo.stats,
        },
        "quests": quest_records,
    }
    (out_dir / "quest_mining_index.json").write_text(
        json.dumps(index_payload, ensure_ascii=False, indent=2),
        encoding="utf-8",
        newline="\n",
    )

    # Emit human-readable topology & mining audit summary
    audit_lines = [
        "# Offline Topology & Quest Script Mining Audit",
        "",
        "## Map Portal Topology",
        f"- Parsed `.map` files: **{topo.stats['maps_parsed']} / 168** (`{topo.stats['parse_errors']}` errors)",
        f"- Active `(map, elev)` nodes: **{topo.stats['active_nodes_total']}**",
        f"- Story nodes: **{topo.stats['story_nodes_total']}** ({topo.stats['story_nodes_nonempty']} non-empty, {topo.stats['story_nodes_empty']} empty unused elevations)",
        f"- Static auto-extracted edges: **{topo.stats['static_edges']}**",
        f"- Script portals merged (`00_script_portals.ini`): **{topo.stats['script_portals_added']}**",
        f"- Conditional overrides applied: **{topo.stats['cond_rules_applied']}**",
        f"- Total merged edges: **{topo.stats['merged_edges_total']}** (Vanilla: {topo.stats['merged_edges_vanilla']}, RPU-only: {topo.stats['merged_edges_rpu_only']})",
        f"- Edges by kind: `{topo.stats['edges_by_kind']}`",
        f"- Reachability after merge (HF 1.6.2D): **{topo.stats['story_nodes_nonempty']}/{topo.stats['story_nodes_nonempty']}** non-empty story nodes reachable (**0** islands, **0** no-escape nodes)",
        f"- Reachability after merge (Vanilla `rpu_only=0`): **{topo.stats['vanilla_story_nonempty']}/{topo.stats['vanilla_story_nonempty']}** non-empty story nodes reachable (**0** islands, **0** no-escape nodes)",
        "",
        "## Procedure-Level `.int` Quest Mining (157 `quests.txt` entries)",
        f"- `.int` scripts mined: **{len(mined_scripts)}**",
        f"- Dialog giver candidates found: **{giver_hit_total} / {len(quest_records)}** ({100.0 * giver_hit_total / len(quest_records):.1f}%); <=2 candidates: **{giver_le2} / {len(quest_records)}** ({100.0 * giver_le2 / len(quest_records):.1f}%)",
        f"- Dialog turn-in candidates found: **{turnin_hit_total} / {len(quest_records)}** ({100.0 * turnin_hit_total / len(quest_records):.1f}%); <=2 candidates: **{turnin_le2} / {len(quest_records)}** ({100.0 * turnin_le2 / len(quest_records):.1f}%)",
        "",
        "## Generated Draft Shards",
    ]
    for stem, cnt in shard_summaries:
        audit_lines.append(f"- `{stem}.draft.ini`: **{cnt}** quests")
    audit_lines.append("- `quest_mining_index.json`: full structured mining data")
    audit_lines.append("")
    (out_dir / "00_topology_audit.md").write_text("\n".join(audit_lines), encoding="utf-8", newline="\n")

    print(
        f"[dump-draft] Wrote 5 chapter draft INIs ({len(quest_records)} quests), "
        f"quest_mining_index.json, and 00_topology_audit.md to {out_dir}"
    )
    print(
        f"[dump-draft] Mining hit rates: giver={giver_hit_total}/{len(quest_records)} (<=2: {giver_le2}), "
        f"turnin={turnin_hit_total}/{len(quest_records)} (<=2: {turnin_le2})"
    )


# =============================================================================
# 7. Quest Guidance INI Validator & Shard Compiler (SPEC.md section 4.3)
# =============================================================================

BASE_QUEST_KEYS: Set[str] = {
    "location_msg",
    "gvar",
    "display_val",
    "completed_val",
    "rpu_only",
    "town_enemy_gvar",
    "hostile_lvar",
    "completed_cond",
    "failed_cond",
    "active_cond",
    "giver_map",
    "giver_elev",
    "giver_script",
    "giver_pid",
    "giver_tile",
    "giver_cond",
}

STAGE_KEY_SUFFIXES: Set[str] = {
    "cond",
    "mode",
    "city",
    "map",
    "elev",
    "script",
    "pid",
    "tile",
    "radius",
    "turnin_map",
    "turnin_elev",
    "turnin_script",
    "turnin_pid",
    "turnin_tile",
    "turnin_cond",
    "ready_to_turnin",
}

VALID_STAGE_MODES: Set[str] = {"exact", "multi_target", "radius"}


def _build_reachability_sets(
    map_city: Dict[int, int],
    edges: List[PortalEdge],
    vanilla_only: bool = False,
) -> Tuple[Set[Tuple[int, int]], Set[Tuple[int, int]]]:
    """Build forward-reachable and escape-reachable node sets directly from map_portals.dat edges."""
    adj: Dict[Tuple[int, int], List[Tuple[int, int]]] = defaultdict(list)
    rev: Dict[Tuple[int, int], List[Tuple[int, int]]] = defaultdict(list)
    nodes_by_city: Dict[int, Set[Tuple[int, int]]] = defaultdict(set)
    all_nodes: Set[Tuple[int, int]] = set()

    for e in edges:
        if vanilla_only and e.rpu_only == 1:
            continue
        u = (e.from_map, e.from_elev)
        all_nodes.add(u)
        if e.from_map in map_city:
            nodes_by_city[map_city[e.from_map]].add(u)
        if e.to_map == -1:
            v = (-1, 0)
        else:
            v = (e.to_map, e.to_elev)
            all_nodes.add(v)
            if e.to_map in map_city:
                nodes_by_city[map_city[e.to_map]].add(v)
        adj[u].append(v)
        rev[v].append(u)

        # Any node with a WorldmapExit can also serve as a city entry point from Worldmap
        if e.kind == PORTAL_WORLDMAP_EXIT:
            adj[(-1, 0)].append(u)

    # Seed Worldmap -> city entry nodes for cities with no direct WM exit (e.g. Enclave dock 129,0)
    # Note: Enclave(129,0) is reached via SFTanker(135,2)->(129,0), ShiSub(169,0) via SFDock(136,0)->(169,0)
    vis_fwd: Set[Tuple[int, int]] = {(-1, 0)}
    qf = deque([(-1, 0)])
    while qf:
        cur = qf.popleft()
        for nxt in adj[cur]:
            if nxt not in vis_fwd:
                vis_fwd.add(nxt)
                qf.append(nxt)

    vis_bwd: Set[Tuple[int, int]] = {(-1, 0)}
    qb = deque([(-1, 0)])
    while qb:
        cur = qb.popleft()
        for prev in rev[cur]:
            if prev not in vis_bwd:
                vis_bwd.add(prev)
                qb.append(prev)

    return vis_fwd, vis_bwd


def validate_quest_sections(
    sections: List[Tuple[str, Dict[str, str]]],
    source_label: str,
    map_city: Dict[int, int],
    edges: List[PortalEdge],
    max_gvar: int = 796,
    max_scripts: Optional[int] = None,
    valid_cities: Optional[Set[int]] = None,
    valid_quests_tuples: Optional[Set[Tuple[int, int, int, int]]] = None,
    parsed_maps: Optional[Dict[int, ParsedMap]] = None,
) -> Tuple[int, List[str]]:
    """Validate all [Quest.*] sections strictly against SPEC.md section 4.3."""
    errors: List[str] = []
    warnings: List[str] = []
    seen_names: Set[str] = set()
    seen_identities: Set[Tuple[int, int, int, int]] = set()

    vis_fwd_all, _ = _build_reachability_sets(map_city, edges, vanilla_only=False)
    vis_fwd_van, _ = _build_reachability_sets(map_city, edges, vanilla_only=True)
    valid_maps = set(map_city.keys())

    # Pre-index map script entities for optional static presence warning check
    map_script_set: Dict[Tuple[int, int], Set[int]] = defaultdict(set)
    if parsed_maps is not None:
        for mid, mp in parsed_maps.items():
            for el in mp.active_elevs:
                for o in mp.objects_by_elev[el]:
                    if int(o["sidx"]) >= 0:
                        map_script_set[(mid, el)].add(int(o["sidx"]))
                for se, _t, _r, sidx, _sid in mp.spatial_scripts:
                    map_script_set[(mid, se)].add(sidx)

    quest_count = 0
    for sec_name, kv in sections:
        if not sec_name.startswith("Quest."):
            errors.append(f"{source_label}: [{sec_name}] invalid section header (must start with 'Quest.')")
            continue
        if sec_name in seen_names:
            errors.append(f"{source_label}: duplicate section [{sec_name}]")
            continue
        seen_names.add(sec_name)
        quest_count += 1

        # Key whitelist & stage collection
        stages: Dict[int, Dict[str, str]] = defaultdict(dict)
        for k, v in kv.items():
            if k in BASE_QUEST_KEYS:
                continue
            m = re.match(r"^stage(\d+)_([a-z0-9_]+)$", k)
            if m and m.group(2) in STAGE_KEY_SUFFIXES:
                stages[int(m.group(1))][m.group(2)] = v
            else:
                errors.append(f"{source_label} [{sec_name}]: unknown key {k!r}")

        # Required base keys
        for req in ("location_msg", "gvar", "display_val", "completed_val", "rpu_only"):
            if req not in kv:
                errors.append(f"{source_label} [{sec_name}]: missing required key {req!r}")
        if any(req not in kv for req in ("location_msg", "gvar", "display_val", "completed_val", "rpu_only")):
            continue

        try:
            loc_msg = int(kv["location_msg"])
            gvar = int(kv["gvar"])
            disp_val = int(kv["display_val"])
            comp_val = int(kv["completed_val"])
            rpu_only = int(kv["rpu_only"])
        except ValueError as exc:
            errors.append(f"{source_label} [{sec_name}]: integer parse error: {exc}")
            continue

        if rpu_only not in (0, 1):
            errors.append(f"{source_label} [{sec_name}]: rpu_only must be 0 or 1, got {rpu_only}")
        if not (0 <= gvar < max_gvar):
            errors.append(f"{source_label} [{sec_name}]: gvar {gvar} out of range 0..{max_gvar - 1}")

        q_id = (loc_msg, gvar, disp_val, comp_val)
        if q_id in seen_identities:
            errors.append(f"{source_label} [{sec_name}]: duplicate quest identity {q_id}")
        seen_identities.add(q_id)
        if valid_quests_tuples is not None and q_id not in valid_quests_tuples:
            warnings.append(f"{source_label} [{sec_name}]: identity {q_id} not in quests.txt (hidden side quest?)")

        if "town_enemy_gvar" in kv:
            teg = int(kv["town_enemy_gvar"])
            if not (0 <= teg < max_gvar):
                errors.append(f"{source_label} [{sec_name}]: town_enemy_gvar {teg} out of range")
        if "hostile_lvar" in kv:
            hlv = int(kv["hostile_lvar"])
            if hlv < 0:
                errors.append(f"{source_label} [{sec_name}]: negative hostile_lvar {hlv}")

        # Validate top-level expressions
        for ck in ("completed_cond", "failed_cond", "active_cond", "giver_cond"):
            if ck in kv and kv[ck]:
                try:
                    validate_expr(kv[ck], max_gvar=max_gvar)
                except ExprValidationError as exc:
                    errors.append(f"{source_label} [{sec_name}] {ck}: {exc}")

        def check_anchor(prefix: str, m_val: int, e_val: int, s_val: Optional[int], p_val: Optional[int], t_val: int, c_val: Optional[int]) -> None:
            if m_val not in valid_maps:
                errors.append(f"{source_label} [{sec_name}] {prefix}: invalid map_id {m_val}")
            if e_val not in (0, 1, 2):
                errors.append(f"{source_label} [{sec_name}] {prefix}: invalid elev {e_val}")
            if not (0 <= t_val < HEX_GRID_SIZE):
                errors.append(f"{source_label} [{sec_name}] {prefix}: invalid tile {t_val}")
            if s_val is not None:
                if s_val < 0 or (max_scripts is not None and s_val >= max_scripts):
                    errors.append(f"{source_label} [{sec_name}] {prefix}: invalid script_index {s_val}")
            if p_val is not None and p_val < 0:
                errors.append(f"{source_label} [{sec_name}] {prefix}: invalid pid {p_val}")
            if c_val is not None:
                if valid_cities is not None and c_val not in valid_cities:
                    errors.append(f"{source_label} [{sec_name}] {prefix}: invalid city_id {c_val}")
                elif c_val < 0:
                    errors.append(f"{source_label} [{sec_name}] {prefix}: negative city_id {c_val}")
            # Vanilla subset bounds
            if rpu_only == 0:
                if m_val >= VANILLA_MAX_MAPS:
                    errors.append(f"{source_label} [{sec_name}] {prefix}: rpu_only=0 uses RPU map {m_val}")
                if s_val is not None and s_val >= VANILLA_MAX_SCRIPTS:
                    errors.append(f"{source_label} [{sec_name}] {prefix}: rpu_only=0 uses RPU script {s_val}")
                if c_val is not None and c_val >= VANILLA_MAX_CITIES:
                    errors.append(f"{source_label} [{sec_name}] {prefix}: rpu_only=0 uses RPU city {c_val}")
            # Reachability check
            if m_val in valid_maps and e_val in (0, 1, 2):
                if (m_val, e_val) not in vis_fwd_all:
                    errors.append(f"{source_label} [{sec_name}] {prefix}: node ({m_val}, e{e_val}) unreachable in MapGraph!")
                if rpu_only == 0 and (m_val, e_val) not in vis_fwd_van:
                    errors.append(f"{source_label} [{sec_name}] {prefix}: node ({m_val}, e{e_val}) unreachable in Vanilla MapGraph!")
                if parsed_maps is not None and s_val is not None and s_val not in map_script_set[(m_val, e_val)]:
                    warnings.append(
                        f"{source_label} [{sec_name}] {prefix}: script {s_val} not statically placed on ({m_val}, e{e_val}) (spawned by script?)"
                    )

        # Validate giver anchor if present
        if "giver_map" in kv:
            gm = int(kv["giver_map"])
            ge = int(kv.get("giver_elev", "0"))
            gs = int(kv["giver_script"]) if "giver_script" in kv else None
            gp = int(kv["giver_pid"]) if "giver_pid" in kv else None
            gt = int(kv.get("giver_tile", "0"))
            check_anchor("giver", gm, ge, gs, gp, gt, None)

        # Validate stages
        if not stages:
            errors.append(f"{source_label} [{sec_name}]: must define at least stage1_*")
        for st_idx in sorted(stages):
            st = stages[st_idx]
            if "cond" not in st:
                errors.append(f"{source_label} [{sec_name}] stage{st_idx}: missing stage{st_idx}_cond")
            else:
                try:
                    validate_expr(st["cond"], max_gvar=max_gvar)
                except ExprValidationError as exc:
                    errors.append(f"{source_label} [{sec_name}] stage{st_idx}_cond: {exc}")
            if "turnin_cond" in st and st["turnin_cond"]:
                try:
                    validate_expr(st["turnin_cond"], max_gvar=max_gvar)
                except ExprValidationError as exc:
                    errors.append(f"{source_label} [{sec_name}] stage{st_idx}_turnin_cond: {exc}")

            mode = st.get("mode", "exact")
            if mode not in VALID_STAGE_MODES:
                errors.append(f"{source_label} [{sec_name}] stage{st_idx}: invalid mode {mode!r}")

            if "map" not in st or "city" not in st:
                errors.append(f"{source_label} [{sec_name}] stage{st_idx}: missing map or city")
            else:
                sm = int(st["map"])
                se = int(st.get("elev", "0"))
                sc = int(st["city"])
                ss = int(st["script"]) if "script" in st else None
                sp = int(st["pid"]) if "pid" in st else None
                stile = int(st.get("tile", "0"))
                check_anchor(f"stage{st_idx}", sm, se, ss, sp, stile, sc)

            if "turnin_map" in st:
                tm = int(st["turnin_map"])
                te = int(st.get("turnin_elev", "0"))
                ts = int(st["turnin_script"]) if "turnin_script" in st else None
                tp = int(st["turnin_pid"]) if "turnin_pid" in st else None
                ttile = int(st.get("turnin_tile", "0"))
                check_anchor(f"stage{st_idx}_turnin", tm, te, ts, tp, ttile, None)

            if "radius" in st:
                rad = int(st["radius"])
                if rad < 0 or rad > 100:
                    errors.append(f"{source_label} [{sec_name}] stage{st_idx}: invalid radius {rad}")
            if "ready_to_turnin" in st and int(st["ready_to_turnin"]) not in (0, 1):
                errors.append(f"{source_label} [{sec_name}] stage{st_idx}: ready_to_turnin must be 0 or 1")

    if errors:
        detail = "\n  ".join(errors[:25])
        raise ValueError(f"Quest validation failed ({len(errors)} error(s)):\n  {detail}")
    return quest_count, warnings


def find_quest_shard_files(only_fragment: Optional[str] = None) -> List[Path]:
    all_shards = sorted(
        p for p in QUEST_DB_SRC_DIR.glob("0[1-9]_*.ini")
        if p.is_file()
    )
    if only_fragment is None:
        return all_shards
    needle = Path(only_fragment.strip()).name.lower()
    needle_stem = needle[:-4] if needle.endswith(".ini") else needle
    matched = [
        p for p in all_shards
        if p.name.lower() == needle or p.stem.lower() == needle_stem
    ]
    if not matched:
        avail = ", ".join(p.name for p in all_shards) or "(none)"
        raise FileNotFoundError(f"Fragment {only_fragment!r} not found in {QUEST_DB_SRC_DIR}. Available: {avail}")
    return matched


def write_quest_guidance_ini(out_path: Path, shard_files: List[Path]) -> int:
    header_lines: List[str] = [
        "; QuestGuidance v1",
        "; Generated by tools/build_quest_guidance_db.py --build",
        "; Pure ASCII declarative quest rules (Vanilla FO2 + HF 1.6.2D / RPU 2.4.34).",
        "; Display titles automatically resolve from quests.msg and map.msg at runtime.",
        "",
    ]
    body_chunks: List[str] = []
    total_sections = 0
    seen_ids: Set[str] = set()
    for p in shard_files:
        raw_text = p.read_text(encoding="ascii")
        secs = parse_ini_sections(raw_text, strict=True)
        for sec_name, _kv in secs:
            if sec_name in seen_ids:
                raise ValueError(f"Duplicate quest section [{sec_name}] across shards")
            seen_ids.add(sec_name)
        total_sections += len(secs)
        body_chunks.append(f"; --- Source Shard: {p.name} ({len(secs)} quests) ---")
        for line in raw_text.splitlines():
            body_chunks.append(line.rstrip())
        body_chunks.append("")

    if not shard_files:
        body_chunks.append("; (No quest shards in tools/quest_db_src/0[1-9]_*.ini yet - valid empty DB)")
        body_chunks.append("")

    final_text = "\n".join(header_lines + body_chunks)
    final_text.encode("ascii")  # enforce pure ASCII
    _atomic_write_text(out_path, final_text, "ascii")
    return total_sections


# =============================================================================
# 7B. Progressive 3-Language Quest Hints Compiler & Glyph Validator
# =============================================================================

_HINT_SRC_KEY_RE = re.compile(r"^stage(\d+)_(l1|l3)(?:_(vanilla))?_(en|chs|cht)$")
_HINT_OUT_KEY_RE = re.compile(r"^stage(\d+)_(l1|l3)(?:_(vanilla))?$")
_CJK_CHAR_RE = re.compile(r"[\u3400-\u4dbf\u4e00-\u9fff\uf900-\ufaff]")


def parse_ttf_cmap(font_bytes: bytes) -> Set[int]:
    """Extract all supported Unicode codepoints from a TTF/OTF font binary."""
    sfnt_version, num_tables = struct.unpack_from(">IH", font_bytes, 0)
    if sfnt_version not in (0x00010000, 0x4F54544F):
        raise ValueError(f"Unsupported font sfnt header: 0x{sfnt_version:08x}")

    cmap_offset = None
    for i in range(num_tables):
        off = 12 + i * 16
        tag, _chk, tbl_off, _tbl_len = struct.unpack_from(">4sIII", font_bytes, off)
        if tag == b"cmap":
            cmap_offset = tbl_off
            break
    if cmap_offset is None:
        raise ValueError("Font missing 'cmap' table")

    _version, num_subtables = struct.unpack_from(">HH", font_bytes, cmap_offset)
    codepoints: Set[int] = set()

    for i in range(num_subtables):
        platform_id, encoding_id, rel_off = struct.unpack_from(
            ">HHI", font_bytes, cmap_offset + 4 + i * 8
        )
        if not ((platform_id == 0) or (platform_id == 3 and encoding_id in (1, 10))):
            continue

        sub_off = cmap_offset + rel_off
        fmt = struct.unpack_from(">H", font_bytes, sub_off)[0]
        if fmt == 4:
            seg_count_x2 = struct.unpack_from(">H", font_bytes, sub_off + 6)[0]
            seg_count = seg_count_x2 // 2
            end_codes_off = sub_off + 14
            start_codes_off = end_codes_off + seg_count_x2 + 2
            id_delta_off = start_codes_off + seg_count_x2
            id_range_off = id_delta_off + seg_count_x2

            for s in range(seg_count):
                end_c = struct.unpack_from(">H", font_bytes, end_codes_off + s * 2)[0]
                start_c = struct.unpack_from(">H", font_bytes, start_codes_off + s * 2)[0]
                delta = struct.unpack_from(">h", font_bytes, id_delta_off + s * 2)[0]
                range_val = struct.unpack_from(">H", font_bytes, id_range_off + s * 2)[0]
                if start_c == 0xFFFF and end_c == 0xFFFF:
                    continue
                for cp in range(start_c, end_c + 1):
                    if range_val == 0:
                        glyph_id = (cp + delta) & 0xFFFF
                    else:
                        idx_off = id_range_off + s * 2 + range_val + 2 * (cp - start_c)
                        glyph_val = struct.unpack_from(">H", font_bytes, idx_off)[0]
                        glyph_id = (glyph_val + delta) & 0xFFFF if glyph_val != 0 else 0
                    if glyph_id != 0:
                        codepoints.add(cp)
        elif fmt == 12:
            num_groups = struct.unpack_from(">I", font_bytes, sub_off + 12)[0]
            groups_off = sub_off + 16
            for g in range(num_groups):
                start_c, end_c, start_gid = struct.unpack_from(
                    ">III", font_bytes, groups_off + g * 12
                )
                for cp in range(start_c, end_c + 1):
                    if (start_gid + (cp - start_c)) != 0:
                        codepoints.add(cp)

    return codepoints


def collect_quest_stage_map(
    sections: List[Tuple[str, Dict[str, str]]],
) -> Tuple[List[str], Dict[str, Tuple[int, List[int]]]]:
    """Extract ordered quest IDs and {quest_id: (rpu_only, sorted_stages)} from quest INI sections."""
    order: List[str] = []
    stage_map: Dict[str, Tuple[int, List[int]]] = {}
    for sec_name, kv in sections:
        if not sec_name.startswith("Quest."):
            continue
        rpu_only = int(kv.get("rpu_only", "0"))
        stages = sorted({
            int(m.group(1))
            for k in kv
            if (m := re.match(r"^stage(\d+)_", k)) is not None
        })
        order.append(sec_name)
        stage_map[sec_name] = (rpu_only, stages)
    return order, stage_map


def parse_hint_ini_sections(raw_bytes: bytes, source_label: str) -> List[Tuple[str, Dict[str, str]]]:
    """Parse UTF-8 (no BOM) hint INI preserving full hint text while rejecting duplicates/malformed lines."""
    if raw_bytes.startswith(b"\xef\xbb\xbf"):
        raise ValueError(f"{source_label}: UTF-8 BOM is forbidden")
    try:
        text = raw_bytes.decode("utf-8", errors="strict")
    except UnicodeDecodeError as exc:
        raise ValueError(f"{source_label}: invalid UTF-8: {exc}") from exc

    sections: List[Tuple[str, Dict[str, str]]] = []
    seen_sections: Set[str] = set()
    cur_name: Optional[str] = None
    cur_kv: Dict[str, str] = {}

    for lineno, raw_line in enumerate(text.splitlines(), start=1):
        s = raw_line.strip()
        if not s or s.startswith(";") or s.startswith("#"):
            continue
        if s.startswith("[") and s.endswith("]"):
            if cur_name is not None:
                sections.append((cur_name, cur_kv))
            cur_name = s[1:-1].strip()
            if not cur_name.startswith("Quest."):
                raise ValueError(f"{source_label}:{lineno}: invalid section header [{cur_name}]")
            if cur_name in seen_sections:
                raise ValueError(f"{source_label}:{lineno}: duplicate section [{cur_name}]")
            seen_sections.add(cur_name)
            cur_kv = {}
        elif "=" in s:
            if cur_name is None:
                raise ValueError(f"{source_label}:{lineno}: key-value outside section: {s!r}")
            k, v = s.split("=", 1)
            key = k.strip().lower()
            val = v.strip()
            if key in cur_kv:
                raise ValueError(f"{source_label}:{lineno}: duplicate key {key!r} in [{cur_name}]")
            cur_kv[key] = val
        else:
            raise ValueError(f"{source_label}:{lineno}: malformed line {s!r}")

    if cur_name is not None:
        sections.append((cur_name, cur_kv))
    return sections


def _validate_hint_value(
    val: str,
    tier: str,
    lang: str,
    ctx_label: str,
    supported_cps: Set[int],
    errors: List[str],
) -> None:
    if not val:
        errors.append(f"{ctx_label}: empty hint text")
        return
    max_len = HINT_MAX_LEN_L1 if tier == "l1" else HINT_MAX_LEN_L3
    if len(val) > max_len:
        errors.append(f"{ctx_label}: length {len(val)} exceeds {max_len} chars")
    if ";" in val or "#" in val:
        errors.append(f"{ctx_label}: contains ASCII ';' or '#' (forbidden in INI values)")
    for ch in val:
        cp = ord(ch)
        if cp < 0x20:
            errors.append(f"{ctx_label}: contains control character 0x{cp:02x}")
            break
        if cp not in supported_cps:
            errors.append(f"{ctx_label}: character {ch!r} (U+{cp:04X}) missing from MiSans-Medium.ttf")
            break
    if lang in ("chs", "cht") and not _CJK_CHAR_RE.search(val):
        errors.append(f"{ctx_label}: CJK hint contains no CJK characters")


def find_hint_shard_files(only_fragment: Optional[str] = None) -> List[Path]:
    all_shards = sorted(
        p for p in QUEST_HINTS_SRC_DIR.glob("0[1-9]_*_hints.ini")
        if p.is_file()
    )
    if only_fragment is None:
        return all_shards
    needle = Path(only_fragment.strip()).name.lower()
    needle_stem = needle[:-4] if needle.endswith(".ini") else needle
    if not needle_stem.endswith("_hints"):
        needle_stem = f"{needle_stem}_hints"
    return [p for p in all_shards if p.stem.lower() == needle_stem]


def compile_and_validate_hint_shards(
    hint_shards: List[Path],
    quest_order: List[str],
    quest_stage_map: Dict[str, Tuple[int, List[int]]],
    font_path: Path = BUNDLED_MISANS_TTF,
) -> Tuple[Dict[str, Dict[str, Dict[str, str]]], int, int]:
    """Validate source hint shards against quest_stage_map + MiSans-Medium.ttf and split per language."""
    if not font_path.is_file():
        raise FileNotFoundError(f"Missing bundled CJK font for glyph verification: {font_path}")
    supported_cps = parse_ttf_cmap(font_path.read_bytes())

    errors: List[str] = []
    combined: Dict[str, Dict[str, str]] = {}
    for shard in hint_shards:
        secs = parse_hint_ini_sections(shard.read_bytes(), shard.name)
        for sec_name, kv in secs:
            if sec_name in combined:
                errors.append(f"{shard.name}: duplicate section [{sec_name}] across hint shards")
                continue
            combined[sec_name] = kv

    expected_quests = set(quest_stage_map.keys())
    actual_quests = set(combined.keys())
    missing_quests = sorted(expected_quests - actual_quests)
    orphan_quests = sorted(actual_quests - expected_quests)
    if missing_quests:
        errors.append(f"Missing hint sections for {len(missing_quests)} quest(s): {missing_quests[:10]}")
    if orphan_quests:
        errors.append(f"Orphan hint sections not in quest DB ({len(orphan_quests)}): {orphan_quests[:10]}")

    by_lang: Dict[str, Dict[str, Dict[str, str]]] = {
        lang: {} for lang in HINT_LANGS
    }
    total_stages = 0

    for sec_name in quest_order:
        if sec_name not in combined:
            continue
        rpu_only, valid_stages = quest_stage_map[sec_name]
        valid_stage_set = set(valid_stages)
        total_stages += len(valid_stages)
        kv = combined[sec_name]

        for lang in HINT_LANGS:
            by_lang[lang][sec_name] = {}

        vanilla_overrides_seen: Dict[Tuple[int, str], Set[str]] = defaultdict(set)

        for key, val in kv.items():
            m = _HINT_SRC_KEY_RE.match(key)
            if not m:
                errors.append(f"[{sec_name}]: invalid source hint key {key!r}")
                continue
            st_num = int(m.group(1))
            tier = m.group(2)
            vanilla_tag = m.group(3)
            lang = m.group(4)

            if st_num not in valid_stage_set:
                errors.append(f"[{sec_name}]: orphan stage key {key!r} (valid stages: {valid_stages})")
                continue
            if vanilla_tag is not None:
                if rpu_only == 1:
                    errors.append(f"[{sec_name}]: rpu_only=1 quest must not define vanilla key {key!r}")
                    continue
                vanilla_overrides_seen[(st_num, tier)].add(lang)

            _validate_hint_value(val, tier, lang, f"[{sec_name}] {key}", supported_cps, errors)
            out_key = f"stage{st_num}_{tier}" + ("_vanilla" if vanilla_tag else "")
            by_lang[lang][sec_name][out_key] = val

        for st_num in valid_stages:
            for tier in ("l1", "l3"):
                out_key = f"stage{st_num}_{tier}"
                for lang in HINT_LANGS:
                    if out_key not in by_lang[lang][sec_name]:
                        errors.append(f"[{sec_name}]: missing required key {out_key}_{lang}")

        for (st_num, tier), langs_seen in sorted(vanilla_overrides_seen.items()):
            if langs_seen != set(HINT_LANGS):
                errors.append(
                    f"[{sec_name}]: partial vanilla override for stage{st_num}_{tier}: "
                    f"got {sorted(langs_seen)}, expected {list(HINT_LANGS)}"
                )

    if errors:
        detail = "\n  ".join(errors[:25])
        raise ValueError(f"Quest hints validation failed ({len(errors)} error(s)):\n  {detail}")

    return by_lang, len(quest_order), total_stages


def write_quest_hints_inis(
    by_lang: Dict[str, Dict[str, Dict[str, str]]],
    quest_order: List[str],
    out_files: Dict[str, Path] = BUNDLED_HINTS_FILES,
) -> Dict[str, Tuple[int, int]]:
    """Deterministically compile per-language UTF-8 (no BOM, LF) quest_hints_{en,chs,cht}.ini."""
    counts: Dict[str, Tuple[int, int]] = {}
    for lang in HINT_LANGS:
        out_path = out_files[lang]
        lines: List[str] = [
            f"; QuestHints v1 (lang={lang})",
            "; Generated by tools/build_quest_guidance_db.py --build",
            "; Progressive CRPG L1 (Field Note) & L3 (Detailed Lead) per-stage hints (UTF-8, no BOM).",
            "",
        ]
        entries = 0
        for sec_name in quest_order:
            kv = by_lang[lang][sec_name]
            lines.append(f"[{sec_name}]")

            def _sort_key(k: str) -> Tuple[int, int, int]:
                m = _HINT_OUT_KEY_RE.match(k)
                assert m is not None
                return (int(m.group(1)), 0 if m.group(2) == "l1" else 1, 1 if m.group(3) else 0)

            for k in sorted(kv.keys(), key=_sort_key):
                lines.append(f"{k}={kv[k]}")
                entries += 1
            lines.append("")

        _atomic_write_text(out_path, "\n".join(lines), "utf-8")
        counts[lang] = (len(quest_order), entries)
    return counts


def verify_bundled_hints(
    quest_stage_map: Dict[str, Tuple[int, List[int]]],
    hint_files: Dict[str, Path] = BUNDLED_HINTS_FILES,
    font_path: Path = BUNDLED_MISANS_TTF,
) -> Tuple[int, int]:
    """Offline validator for bundled quest_hints_{en,chs,cht}.ini + MiSans-Medium.ttf cmap."""
    if not font_path.is_file():
        raise FileNotFoundError(f"Missing bundled font: {font_path}")
    supported_cps = parse_ttf_cmap(font_path.read_bytes())

    errors: List[str] = []
    expected_quests = set(quest_stage_map.keys())
    total_stages = sum(len(stages) for _rpu, stages in quest_stage_map.values())
    vanilla_keys_by_lang: Dict[str, Set[Tuple[str, str]]] = {lang: set() for lang in HINT_LANGS}

    for lang in HINT_LANGS:
        path = hint_files[lang]
        if not path.is_file() or path.stat().st_size == 0:
            raise FileNotFoundError(f"Missing or empty bundled hint file: {path}")
        raw = path.read_bytes()
        if raw.startswith(b"\xef\xbb\xbf"):
            errors.append(f"{path.name}: UTF-8 BOM is forbidden")
            continue
        if b"\r" in raw:
            errors.append(f"{path.name}: CRLF line endings detected (expected LF)")
        text = raw.decode("utf-8", errors="strict")
        first_line = text.splitlines()[0].strip() if text.splitlines() else ""
        expected_hdr = f"; QuestHints v1 (lang={lang})"
        if first_line != expected_hdr:
            errors.append(f"{path.name}: invalid header {first_line!r}, expected {expected_hdr!r}")

        secs = parse_hint_ini_sections(raw, path.name)
        sec_map = dict(secs)
        actual_quests = set(sec_map.keys())
        missing_q = sorted(expected_quests - actual_quests)
        orphan_q = sorted(actual_quests - expected_quests)
        if missing_q:
            errors.append(f"{path.name}: missing {len(missing_q)} quest(s): {missing_q[:8]}")
        if orphan_q:
            errors.append(f"{path.name}: orphan {len(orphan_q)} quest(s): {orphan_q[:8]}")

        for sec_name, (rpu_only, valid_stages) in sorted(quest_stage_map.items()):
            kv = sec_map.get(sec_name)
            if kv is None:
                continue
            valid_stage_set = set(valid_stages)
            for key, val in kv.items():
                m = _HINT_OUT_KEY_RE.match(key)
                if not m:
                    errors.append(f"{path.name} [{sec_name}]: unknown key {key!r}")
                    continue
                st_num = int(m.group(1))
                tier = m.group(2)
                is_vanilla = m.group(3) is not None
                if st_num not in valid_stage_set:
                    errors.append(f"{path.name} [{sec_name}]: orphan stage key {key!r}")
                    continue
                if is_vanilla:
                    if rpu_only == 1:
                        errors.append(f"{path.name} [{sec_name}]: rpu_only=1 has vanilla key {key!r}")
                        continue
                    vanilla_keys_by_lang[lang].add((sec_name, key))
                _validate_hint_value(val, tier, lang, f"{path.name} [{sec_name}] {key}", supported_cps, errors)

            for st_num in valid_stages:
                for tier in ("l1", "l3"):
                    req_k = f"stage{st_num}_{tier}"
                    if req_k not in kv:
                        errors.append(f"{path.name} [{sec_name}]: missing {req_k}")

    if not (vanilla_keys_by_lang["en"] == vanilla_keys_by_lang["chs"] == vanilla_keys_by_lang["cht"]):
        errors.append("Vanilla override keys differ across quest_hints_{en,chs,cht}.ini")

    if errors:
        detail = "\n  ".join(errors[:25])
        raise ValueError(f"Bundled quest hints verification failed ({len(errors)} error(s)):\n  {detail}")

    return len(expected_quests), total_stages


def resolve_portals_output_path(out_quests: Optional[Path], out_portals: Optional[Path]) -> Path:
    if out_portals is not None:
        return out_portals
    if out_quests is not None:
        return out_quests.parent / "map_portals.dat"
    return BUNDLED_PORTALS_DAT


def run_build(
    game_dir: Path,
    only_fragment: Optional[str],
    out_quests: Optional[Path],
    out_portals: Optional[Path] = None,
) -> None:
    vfs = GameVfs(game_dir)
    protos = ProtoCache(vfs)
    topo = build_topology(game_dir, vfs, protos)

    scripts_list = parse_scripts_lst(vfs.read_bytes("scripts\\scripts.lst"))
    gvars_list = parse_gam_vars(vfs.read_bytes("data\\vault13.gam"))
    quests_tuples = {
        (loc, gv, disp, comp)
        for loc, _desc, gv, disp, comp in parse_quests_txt(vfs.read_bytes("data\\quests.txt"))
    }
    valid_cities = set(topo.cities_meta.keys())

    shards = find_quest_shard_files(only_fragment)
    all_sections: List[Tuple[str, Dict[str, str]]] = []
    for p in shards:
        try:
            text = p.read_text(encoding="ascii")
        except UnicodeDecodeError as exc:
            raise ValueError(f"Quest shard {p.name} must be pure ASCII: {exc}") from exc
        all_sections.extend(parse_ini_sections(text, strict=True))

    q_count, warnings = validate_quest_sections(
        all_sections,
        source_label=(only_fragment or "quest_db_src"),
        map_city=topo.map_city,
        edges=topo.edges,
        max_gvar=len(gvars_list),
        max_scripts=len(scripts_list),
        valid_cities=valid_cities,
        valid_quests_tuples=quests_tuples,
        parsed_maps=topo.parsed_maps,
    )

    quest_order, quest_stage_map = collect_quest_stage_map(all_sections)
    hint_shards = find_hint_shard_files(only_fragment)

    if only_fragment is None:
        if not hint_shards:
            raise FileNotFoundError(
                f"No hint shards (0[1-9]_*_hints.ini) found in {QUEST_HINTS_SRC_DIR}"
            )
        hints_by_lang, h_quests, h_stages = compile_and_validate_hint_shards(
            hint_shards, quest_order, quest_stage_map
        )
        target_portals_path = resolve_portals_output_path(out_quests, out_portals)
        write_map_portals_dat(target_portals_path, topo)
        target_q_path = out_quests if out_quests is not None else BUNDLED_QUESTS_INI
        written_q = write_quest_guidance_ini(target_q_path, shards)
        print(
            f"[build] Wrote {target_portals_path} "
            f"({len(topo.parsed_maps)} maps, {len(topo.edges)} edges)"
        )
        print(
            f"[build] Wrote {target_q_path} ({written_q} quests from {len(shards)} shard(s))"
        )
        if out_quests is None:
            hint_counts = write_quest_hints_inis(hints_by_lang, quest_order)
            print(
                f"[build] Wrote quest_hints_{{en,chs,cht}}.ini "
                f"({h_quests} quests, {h_stages} stages x 3 langs, "
                f"entries={hint_counts['en'][1]}/{hint_counts['chs'][1]}/{hint_counts['cht'][1]}, "
                f"MiSans missing glyphs=0)"
            )
        else:
            print(
                f"[build] Validated hints ({h_quests} quests, {h_stages} stages x 3 langs, "
                f"MiSans missing glyphs=0; bundled hints untouched due to --out-quests)"
            )
    else:
        if hint_shards:
            _hints_by_lang, h_quests, h_stages = compile_and_validate_hint_shards(
                hint_shards, quest_order, quest_stage_map
            )
            print(
                f"[build] Validated fragment hints {hint_shards[0].name} "
                f"({h_quests} quests, {h_stages} stages x 3 langs, MiSans missing glyphs=0)"
            )
        if out_quests is not None:
            written_q = write_quest_guidance_ini(out_quests, shards)
            print(f"[build] Validated fragment {only_fragment!r} ({q_count} quests) and wrote {out_quests} ({written_q})")
        else:
            print(f"[build] Validated fragment {only_fragment!r} ({q_count} quests, bundled files untouched)")

    st = topo.stats
    print(
        f"[build] Reachability PASS: {st['maps_parsed']}/168 maps (0 errors), "
        f"{st['story_nodes_nonempty']}/{st['story_nodes_nonempty']} non-empty story nodes reachable "
        f"(total story nodes: {st['story_nodes_total']}, active nodes: {st['active_nodes_total']}), "
        f"Vanilla: {st['vanilla_story_nonempty']}/{st['vanilla_story_nonempty']} OK, "
        f"escapes(modshit/Enclave/sfsub)=OK"
    )
    if warnings:
        print(f"[build] Validation warnings ({len(warnings)}):")
        for w in warnings[:15]:
            print(f"  WARN: {w}")


# =============================================================================
# 8. Offline Bundled Asset Verifier (--verify-bundled, NO --game-dir needed)
# =============================================================================

def parse_bundled_map_portals(path: Path) -> Tuple[Dict[int, int], Dict[int, int], List[PortalEdge]]:
    if not path.is_file():
        raise FileNotFoundError(f"Bundled map_portals.dat not found: {path}")
    text = path.read_text(encoding="ascii")
    lines = text.splitlines()
    if not lines or lines[0].strip() != "# MapPortals v1":
        raise ValueError(f"{path.name}: missing '# MapPortals v1' header")

    map_city: Dict[int, int] = {}
    map_rpu: Dict[int, int] = {}
    edges: List[PortalEdge] = []

    for lineno, raw in enumerate(lines, start=1):
        s = raw.strip()
        if not s or s.startswith("#") or s.startswith(";"):
            continue
        parts = s.split()
        tag = parts[0]
        if tag == "M":
            if len(parts) != 4:
                raise ValueError(f"{path.name}:{lineno}: M line must have 4 fields, got {len(parts)}")
            mid, cid, rpu = int(parts[1]), int(parts[2]), int(parts[3])
            if mid < 0 or rpu not in (0, 1):
                raise ValueError(f"{path.name}:{lineno}: invalid M record {s!r}")
            if rpu == 0 and mid >= VANILLA_MAX_MAPS:
                raise ValueError(f"{path.name}:{lineno}: rpu_only=0 map_id {mid} >= {VANILLA_MAX_MAPS}")
            if mid in map_city:
                raise ValueError(f"{path.name}:{lineno}: duplicate map_id {mid}")
            map_city[mid] = cid
            map_rpu[mid] = rpu
        elif tag == "E":
            if len(parts) < 11:
                raise ValueError(f"{path.name}:{lineno}: E line needs >=11 fields, got {len(parts)}")
            fm, fe, tm, te, kind, tile, pid, eid, elv, rpu = (int(x) for x in parts[1:11])
            cond = " ".join(parts[11:]).strip() if len(parts) > 11 else ""
            if fe not in (0, 1, 2) or te not in (0, 1, 2):
                raise ValueError(f"{path.name}:{lineno}: invalid elevation in {s!r}")
            if kind not in range(7):
                raise ValueError(f"{path.name}:{lineno}: invalid kind {kind}")
            if not (0 <= tile < HEX_GRID_SIZE):
                raise ValueError(f"{path.name}:{lineno}: invalid tile {tile}")
            if rpu not in (0, 1):
                raise ValueError(f"{path.name}:{lineno}: invalid rpu_only {rpu}")
            if kind == PORTAL_ELEVATOR:
                if not (0 <= eid < MAX_ELEVATORS) or not (0 <= elv < MAX_ELEVATOR_LEVELS):
                    raise ValueError(f"{path.name}:{lineno}: invalid elevator params eid={eid} elv={elv}")
            if rpu == 0:
                if fm >= VANILLA_MAX_MAPS or tm >= VANILLA_MAX_MAPS:
                    raise ValueError(f"{path.name}:{lineno}: rpu_only=0 references RPU map ({fm}->{tm})")
                if eid >= VANILLA_MAX_ELEVATORS:
                    raise ValueError(f"{path.name}:{lineno}: rpu_only=0 references RPU elevator {eid}")
            if cond:
                validate_expr(cond)
            edges.append(PortalEdge(fm, fe, tm, te, kind, tile, pid, eid, elv, rpu, cond))
        else:
            raise ValueError(f"{path.name}:{lineno}: unknown record tag {tag!r}")

    for e in edges:
        if e.from_map not in map_city:
            raise ValueError(f"{path.name}: edge from_map {e.from_map} missing M record")
        if e.to_map != -1 and e.to_map not in map_city:
            raise ValueError(f"{path.name}: edge to_map {e.to_map} missing M record")

    return map_city, map_rpu, edges


def run_verify_bundled() -> None:
    map_city, map_rpu, edges = parse_bundled_map_portals(BUNDLED_PORTALS_DAT)

    if len(map_city) != 168:
        raise ValueError(f"Expected 168 M records in map_portals.dat, got {len(map_city)}")

    # Offline BFS reachability & escape verification (Full + Vanilla subgraph)
    vis_fwd_all, vis_bwd_all = _build_reachability_sets(map_city, edges, vanilla_only=False)
    vis_fwd_van, vis_bwd_van = _build_reachability_sets(map_city, edges, vanilla_only=True)

    # Every node referenced by non-random-encounter edges must be reachable from WM AND able to escape to WM
    all_story_graph_nodes: Set[Tuple[int, int]] = set()
    van_story_graph_nodes: Set[Tuple[int, int]] = set()
    for e in edges:
        for m, el in ((e.from_map, e.from_elev), (e.to_map, e.to_elev)):
            if m == -1:
                continue
            cid = map_city.get(m, -1)
            if cid in RANDOM_ENCOUNTER_CITIES or m in NON_STORY_SHADOW_MAPS:
                continue
            all_story_graph_nodes.add((m, el))
            if e.rpu_only == 0 and map_rpu.get(m, 0) == 0:
                van_story_graph_nodes.add((m, el))

    unreach_all = sorted(n for n in all_story_graph_nodes if n not in vis_fwd_all)
    noesc_all = sorted(n for n in all_story_graph_nodes if n not in vis_bwd_all)
    if unreach_all:
        raise ValueError(f"map_portals.dat has unreachable story graph nodes: {unreach_all[:10]}")
    if noesc_all:
        raise ValueError(f"map_portals.dat has story graph nodes with no WM escape: {noesc_all[:10]}")

    unreach_van = sorted(n for n in van_story_graph_nodes if n not in vis_fwd_van)
    noesc_van = sorted(n for n in van_story_graph_nodes if n not in vis_bwd_van)
    if unreach_van:
        raise ValueError(f"map_portals.dat Vanilla subgraph has unreachable story nodes: {unreach_van[:10]}")
    if noesc_van:
        raise ValueError(f"map_portals.dat Vanilla subgraph has no-escape story nodes: {noesc_van[:10]}")

    for m_id, el, label in REQUIRED_ESCAPE_NODES:
        if (m_id, el) not in vis_bwd_all:
            raise ValueError(f"Required escape node {label} ({m_id}, e{el}) cannot reach Worldmap!")
        if m_id < VANILLA_MAX_MAPS and (m_id, el) not in vis_bwd_van:
            raise ValueError(f"Vanilla required escape node {label} ({m_id}, e{el}) cannot reach Worldmap!")

    # Verify bundled quest_guidance.ini
    if not BUNDLED_QUESTS_INI.is_file():
        raise FileNotFoundError(f"Bundled quest_guidance.ini not found: {BUNDLED_QUESTS_INI}")
    q_text = BUNDLED_QUESTS_INI.read_text(encoding="ascii")
    q_lines = q_text.splitlines()
    if not q_lines or q_lines[0].strip() != "; QuestGuidance v1":
        raise ValueError(f"{BUNDLED_QUESTS_INI.name}: missing '; QuestGuidance v1' header")
    q_sections = parse_ini_sections(q_text, strict=True)
    q_count, warnings = validate_quest_sections(
        q_sections,
        source_label=BUNDLED_QUESTS_INI.name,
        map_city=map_city,
        edges=edges,
    )

    # Also verify bundled 3-language quest_hints_{en,chs,cht}.ini + MiSans-Medium.ttf glyph coverage
    _q_order, q_stage_map = collect_quest_stage_map(q_sections)
    h_quests, h_stages = verify_bundled_hints(q_stage_map)

    # Also verify 00_script_portals.ini offline syntax
    load_script_portals_ini(SCRIPT_PORTALS_INI, valid_maps=set(map_city.keys()))

    print(
        f"[verify-bundled] PASS: {BUNDLED_PORTALS_DAT.name} "
        f"({len(map_city)} maps, {len(edges)} edges, {len(all_story_graph_nodes)} story graph nodes 100% connected, "
        f"Vanilla {len(van_story_graph_nodes)} nodes 100% connected, modshit/Enclave/sfsub escape verified)"
    )
    print(
        f"[verify-bundled] PASS: {BUNDLED_QUESTS_INI.name} ({q_count} quest(s) validated, {len(warnings)} warning(s))"
    )
    print(
        f"[verify-bundled] PASS: quest_hints_{{en,chs,cht}}.ini "
        f"({h_quests}/{q_count} quests, {h_stages} stages x 3 langs, 0 missing MiSans glyphs)"
    )


# =============================================================================
# 9. CLI Entrypoint
# =============================================================================

def main() -> int:
    parser = argparse.ArgumentParser(
        description="Fallout 2 Handheld Offline Map Portal Topology Builder & Quest DB Compiler"
    )
    parser.add_argument(
        "--game-dir",
        type=Path,
        default=None,
        help="Path to Fallout 2 / HF 1.6.2D game directory (read-only; required for --dump-draft and --build)",
    )
    parser.add_argument(
        "--dump-draft",
        type=Path,
        default=None,
        metavar="OUT_DIR",
        help="Mine .int scripts and dump chapter-organized draft shards + topology audit to OUT_DIR",
    )
    parser.add_argument(
        "--build",
        action="store_true",
        help="Build map_portals.dat and validate/compile tools/quest_db_src/0[1-9]_*.ini into quest_guidance.ini",
    )
    parser.add_argument(
        "--only-fragment",
        type=str,
        default=None,
        metavar="NAME",
        help="With --build, validate only the named shard fragment (e.g. 02_mid_west.ini) without overwriting bundled files",
    )
    parser.add_argument(
        "--out-quests",
        type=Path,
        default=None,
        metavar="PATH",
        help="Optional override output path for compiled quest_guidance.ini (map_portals.dat then goes to its directory unless --out-portals is set)",
    )
    parser.add_argument(
        "--out-portals",
        type=Path,
        default=None,
        metavar="PATH",
        help="Optional override output path for map_portals.dat",
    )
    parser.add_argument(
        "--verify-bundled",
        action="store_true",
        help="Verify bundled engine/files/ce.dat/quests/{map_portals.dat,quest_guidance.ini} offline (no --game-dir needed)",
    )

    args = parser.parse_args()
    if not (args.dump_draft or args.build or args.verify_bundled):
        parser.print_help()
        return 1

    if args.dump_draft is not None:
        if args.game_dir is None:
            parser.error("--dump-draft requires --game-dir")
        dump_quest_drafts(args.game_dir, args.dump_draft)

    if args.build:
        if args.game_dir is None:
            parser.error("--build requires --game-dir")
        run_build(args.game_dir, args.only_fragment, args.out_quests, args.out_portals)

    if args.verify_bundled:
        run_verify_bundled()

    return 0


if __name__ == "__main__":
    sys.exit(main())
