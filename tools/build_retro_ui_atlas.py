#!/usr/bin/env python3
"""
Builds the Fallout 2 Handheld v5 heavy-rust 1998 Pip-Boy UI texture atlases:
1. `engine/files/ce.dat/art/ui_retro/retro_atlas.png` (30 hardware/9-slice sprites + seamless metal tile + seamless H/V rivet beams & mitered corners)
2. `engine/files/ce.dat/art/ui_retro/pipboy_icons.png` (12 green-phosphor Pip-Boy Vault Boy line-art icons)
3. `engine/files/ce.dat/art/ui_retro/retro_ui_icons.png` (28 pre-rendered 1998 wasteland UI, worldmap, nav, help '?' & jewel LED icons)
4. `engine/src/mui_retro_atlas_data.h` (compile-time sprite metrics for all 3 atlases)
"""

from __future__ import annotations

import argparse
import collections
import math
from dataclasses import dataclass
from pathlib import Path
from typing import List, Tuple

from PIL import Image, ImageDraw, ImageFilter

REPO_ROOT = Path(__file__).resolve().parent.parent
RAW_DIR = REPO_ROOT / "docs" / "ui-redesign" / "raw_sheets"
OUT_DIR = REPO_ROOT / "engine" / "files" / "ce.dat" / "art" / "ui_retro"
OUT_ATLAS_PNG = OUT_DIR / "retro_atlas.png"
OUT_PIPBOY_PNG = OUT_DIR / "pipboy_icons.png"
OUT_UI_ICONS_PNG = OUT_DIR / "retro_ui_icons.png"
OUT_HEADER = REPO_ROOT / "engine" / "src" / "mui_retro_atlas_data.h"


@dataclass
class SpriteSpec:
    enum_name: str
    sheet: str
    region: Tuple[float, float, float, float]
    target_w: int
    target_h: int  # 0 => preserve native cropped aspect ratio!
    inset_frac: Tuple[float, float, float, float]
    rotate_deg: float = 0.0
    circular: bool = False
    bg_thresh: int = 18
    kind: str = "normal"  # "normal", "seamless_tile", "seamless_beam_h", "seamless_beam_v", "seamless_corner_tl/tr/bl/br"
    alpha_cutoff: int = 28


SPRITES: List[SpriteSpec] = [
    # Sheet 1: Full-frame 9-slice chassis plate (corners & fallback frame)
    SpriteSpec("ChassisPanel", "sheet_01_chassis.jpg", (0.0, 0.0, 1.0, 1.0), 256, 256, (0.19, 0.19, 0.19, 0.19), bg_thresh=20),
    # Sheet 2: 2x2 frames (CRT well, Idle slot, Active slot, Tooltip)
    SpriteSpec("CrtWell", "sheet_02_frames.jpg", (0.0, 0.0, 0.5, 0.5), 224, 208, (0.18, 0.19, 0.18, 0.19), bg_thresh=18),
    SpriteSpec("SlotIdle", "sheet_02_frames.jpg", (0.5, 0.0, 1.0, 0.5), 128, 128, (0.20, 0.20, 0.20, 0.20), bg_thresh=18),
    SpriteSpec("SlotActive", "sheet_02_frames.jpg", (0.0, 0.5, 0.5, 1.0), 128, 128, (0.27, 0.27, 0.27, 0.27), bg_thresh=18),
    SpriteSpec("TooltipFrame", "sheet_02_frames.jpg", (0.5, 0.5, 1.0, 1.0), 192, 112, (0.13, 0.22, 0.13, 0.22), bg_thresh=18),
    # Sheet 3: 3x2 buttons & switch plates
    SpriteSpec("RedRoundUp", "sheet_03_buttons.jpg", (0.0, 0.0, 0.333, 0.5), 88, 88, (0.0, 0.0, 0.0, 0.0), circular=True, bg_thresh=18),
    SpriteSpec("RedRoundDown", "sheet_03_buttons.jpg", (0.333, 0.0, 0.666, 0.5), 88, 88, (0.0, 0.0, 0.0, 0.0), circular=True, bg_thresh=18),
    SpriteSpec("RedRectAction", "sheet_03_buttons.jpg", (0.666, 0.0, 1.0, 0.5), 168, 108, (0.21, 0.24, 0.21, 0.24), bg_thresh=22, alpha_cutoff=110),
    SpriteSpec("PlateIdle", "sheet_03_buttons.jpg", (0.0, 0.5, 0.333, 1.0), 192, 96, (0.24, 0.22, 0.12, 0.22), bg_thresh=18),
    SpriteSpec("PlateActive", "sheet_03_buttons.jpg", (0.333, 0.5, 0.666, 1.0), 192, 96, (0.24, 0.22, 0.12, 0.22), bg_thresh=18),
    SpriteSpec("PlateDanger", "sheet_03_buttons.jpg", (0.666, 0.5, 1.0, 1.0), 192, 96, (0.24, 0.24, 0.12, 0.24), bg_thresh=18),
    # Sheet 4: 3x2 Pip-Boy hardware parts (target_h=0 preserves exact native artist proportions!)
    SpriteSpec("LedTrough", "sheet_04_hardware.jpg", (0.0, 0.0, 0.333, 0.5), 192, 72, (0.14, 0.25, 0.14, 0.25), bg_thresh=16),
    SpriteSpec("ApBarStrip", "sheet_04_hardware.jpg", (0.333, 0.0, 0.666, 0.5), 256, 48, (0.09, 0.18, 0.09, 0.18), bg_thresh=16),
    SpriteSpec("DrawerHandle", "sheet_04_hardware.jpg", (0.666, 0.0, 1.0, 0.5), 60, 176, (0.15, 0.20, 0.15, 0.20), bg_thresh=16),
    SpriteSpec("FoldLatch", "sheet_04_hardware.jpg", (0.0, 0.5, 0.333, 1.0), 144, 72, (0.18, 0.20, 0.24, 0.20), bg_thresh=16),
    SpriteSpec("VaultDial", "sheet_04_hardware.jpg", (0.333, 0.5, 0.666, 1.0), 124, 0, (0.0, 0.0, 0.0, 0.0), bg_thresh=16),
    SpriteSpec("SpeakerVent", "sheet_04_hardware.jpg", (0.666, 0.5, 1.0, 1.0), 76, 0, (0.16, 0.14, 0.16, 0.14), bg_thresh=16),
    # Sheet 5: 8-sector mechanical radial wheel (rotated 22.5 deg so sector 0 sits at 12 o'clock)
    SpriteSpec("RadialWheel", "sheet_05_radial.jpg", (0.0, 0.0, 1.0, 1.0), 384, 384, (0.0, 0.0, 0.0, 0.0), rotate_deg=22.5, circular=True, bg_thresh=18),
    # Sheet 8 (v2): Seamless tile + symmetrical raised plates + tactile weapon pod / radar hardware
    SpriteSpec("SeamlessMetalTile", "sheet_08_v2_hardware.jpg", (0.0, 0.0, 0.333, 0.5), 128, 128, (0.0, 0.0, 0.0, 0.0), bg_thresh=16, kind="seamless_tile"),
    SpriteSpec("SymPlateIdle", "sheet_08_v2_hardware.jpg", (0.333, 0.0, 0.666, 0.5), 192, 84, (0.15, 0.24, 0.15, 0.24), bg_thresh=18),
    SpriteSpec("SymPlateActive", "sheet_08_v2_hardware.jpg", (0.666, 0.0, 1.0, 0.5), 192, 84, (0.15, 0.24, 0.15, 0.24), bg_thresh=20),
    SpriteSpec("SwapLever", "sheet_08_v2_hardware.jpg", (0.0, 0.5, 0.333, 1.0), 64, 0, (0.0, 0.0, 0.0, 0.0), bg_thresh=16),
    SpriteSpec("ToggleSwitchPlate", "sheet_08_v2_hardware.jpg", (0.333, 0.5, 0.666, 1.0), 96, 0, (0.0, 0.0, 0.0, 0.0), bg_thresh=16),
    SpriteSpec("CircularRadarBezel", "sheet_08_v2_hardware.jpg", (0.666, 0.5, 1.0, 1.0), 192, 0, (0.0, 0.0, 0.0, 0.0), bg_thresh=18),
    # Sheet 9 (v3/v5): Seamless evenly-lit riveted frame beams (H & V) + exact pixel-matched mitered corners
    SpriteSpec("SeamlessRivetBeamH", "sheet_09_v3_icons.jpg", (0.75, 0.5, 1.0, 1.0), 180, 36, (0.0, 0.0, 0.0, 0.0), bg_thresh=16, kind="seamless_beam_h"),
    SpriteSpec("SeamlessRivetBeamV", "sheet_09_v3_icons.jpg", (0.75, 0.5, 1.0, 1.0), 36, 180, (0.0, 0.0, 0.0, 0.0), bg_thresh=16, kind="seamless_beam_v"),
    SpriteSpec("SeamlessRivetCornerTL", "sheet_09_v3_icons.jpg", (0.75, 0.5, 1.0, 1.0), 36, 36, (0.0, 0.0, 0.0, 0.0), bg_thresh=16, kind="seamless_corner_tl"),
    SpriteSpec("SeamlessRivetCornerTR", "sheet_09_v3_icons.jpg", (0.75, 0.5, 1.0, 1.0), 36, 36, (0.0, 0.0, 0.0, 0.0), bg_thresh=16, kind="seamless_corner_tr"),
    SpriteSpec("SeamlessRivetCornerBL", "sheet_09_v3_icons.jpg", (0.75, 0.5, 1.0, 1.0), 36, 36, (0.0, 0.0, 0.0, 0.0), bg_thresh=16, kind="seamless_corner_bl"),
    SpriteSpec("SeamlessRivetCornerBR", "sheet_09_v3_icons.jpg", (0.75, 0.5, 1.0, 1.0), 36, 36, (0.0, 0.0, 0.0, 0.0), bg_thresh=16, kind="seamless_corner_br"),
]


@dataclass
class GridIconSpec:
    enum_name: str
    sheet: str
    cols: int
    rows: int
    col: int
    row: int
    mode: str = "flood"  # "flood", "flood_holes", "luma_alpha", "soft_glow"
    bg_thresh: int = 16
    circular: bool = False
    lift_exposure: float = 1.0


# Sheet 6: 4x3 Pip-Boy 2000 green-phosphor Vault Boy line-art icons
PIPBOY_ICONS: List[GridIconSpec] = [
    GridIconSpec("Inventory", "sheet_06_vaultboy_icons.jpg", 4, 3, 0, 0, mode="flood", bg_thresh=14),
    GridIconSpec("Character", "sheet_06_vaultboy_icons.jpg", 4, 3, 1, 0, mode="flood_holes", bg_thresh=14),
    GridIconSpec("Quests", "sheet_06_vaultboy_icons.jpg", 4, 3, 2, 0, mode="flood", bg_thresh=14),
    GridIconSpec("PipBoy", "sheet_06_vaultboy_icons.jpg", 4, 3, 3, 0, mode="flood", bg_thresh=14),
    GridIconSpec("Map", "sheet_06_vaultboy_icons.jpg", 4, 3, 0, 1, mode="flood", bg_thresh=14),
    GridIconSpec("Skills", "sheet_06_vaultboy_icons.jpg", 4, 3, 1, 1, mode="flood_holes", bg_thresh=14),
    GridIconSpec("QuickSave", "sheet_06_vaultboy_icons.jpg", 4, 3, 2, 1, mode="flood_holes", bg_thresh=14),
    GridIconSpec("Settings", "sheet_06_vaultboy_icons.jpg", 4, 3, 3, 1, mode="flood_holes", bg_thresh=14),
    GridIconSpec("AutoCombat", "sheet_06_vaultboy_icons.jpg", 4, 3, 0, 2, mode="flood_holes", bg_thresh=14),
    GridIconSpec("QuickMeds", "sheet_06_vaultboy_icons.jpg", 4, 3, 1, 2, mode="flood", bg_thresh=14),
    GridIconSpec("Search", "sheet_06_vaultboy_icons.jpg", 4, 3, 2, 2, mode="flood_holes", bg_thresh=14),
    GridIconSpec("Loadout", "sheet_06_vaultboy_icons.jpg", 4, 3, 3, 2, mode="flood_holes", bg_thresh=14),
]

# Sheets 7 + 9 (v3 upgrades): 20 pre-rendered 1998 wasteland UI, filter, navigation, help & pilot-lamp icons
RETRO_UI_ICONS: List[GridIconSpec] = [
    GridIconSpec("FilterAll", "sheet_07_retro_ui_icons.jpg", 5, 3, 0, 0, mode="flood", bg_thresh=16),
    GridIconSpec("FilterWeapon", "sheet_07_retro_ui_icons.jpg", 5, 3, 1, 0, mode="flood", bg_thresh=16),
    GridIconSpec("FilterAmmo", "sheet_07_retro_ui_icons.jpg", 5, 3, 2, 0, mode="flood_holes", bg_thresh=16),
    # v3 upgrade: iconic Fallout 2 blue-and-yellow Vault Jumpsuit for Armor tab!
    GridIconSpec("FilterArmor", "sheet_09_v3_icons.jpg", 4, 2, 0, 0, mode="flood", bg_thresh=16),
    GridIconSpec("FilterMedical", "sheet_07_retro_ui_icons.jpg", 5, 3, 4, 0, mode="flood", bg_thresh=16),
    GridIconSpec("FilterMisc", "sheet_07_retro_ui_icons.jpg", 5, 3, 0, 1, mode="flood_holes", bg_thresh=16),
    GridIconSpec("NavBack", "sheet_07_retro_ui_icons.jpg", 5, 3, 1, 1, mode="flood", bg_thresh=16),
    GridIconSpec("NavBag", "sheet_07_retro_ui_icons.jpg", 5, 3, 2, 1, mode="flood", bg_thresh=16),
    GridIconSpec("NavChar", "sheet_07_retro_ui_icons.jpg", 5, 3, 3, 1, mode="soft_glow", bg_thresh=14),
    # v3 upgrade: high-contrast sunlit brass + bright glowing green Pip-Boy 2000!
    GridIconSpec("NavPipboy", "sheet_09_v3_icons.jpg", 4, 2, 1, 0, mode="flood", bg_thresh=16, lift_exposure=1.55),
    GridIconSpec("NavMap", "sheet_07_retro_ui_icons.jpg", 5, 3, 0, 2, mode="flood_holes", bg_thresh=16),
    GridIconSpec("HudWheelBtn", "sheet_07_retro_ui_icons.jpg", 5, 3, 1, 2, mode="flood", bg_thresh=16),
    GridIconSpec("HudSettings", "sheet_07_retro_ui_icons.jpg", 5, 3, 2, 2, mode="flood_holes", bg_thresh=16),
    GridIconSpec("SlotArmorGhost", "sheet_07_retro_ui_icons.jpg", 5, 3, 3, 2, mode="luma_alpha", bg_thresh=10),
    GridIconSpec("SlotHandGhost", "sheet_07_retro_ui_icons.jpg", 5, 3, 4, 2, mode="luma_alpha", bg_thresh=10),
    # v3 bespoke high-craft icons:
    GridIconSpec("HeroRotateArrow", "sheet_09_v3_icons.jpg", 4, 2, 2, 0, mode="flood", bg_thresh=16),
    GridIconSpec("HelpQuestionIdle", "sheet_09_v3_icons.jpg", 4, 2, 3, 0, mode="flood", bg_thresh=16, circular=True),
    GridIconSpec("HelpQuestionActive", "sheet_09_v3_icons.jpg", 4, 2, 0, 1, mode="flood", bg_thresh=16, circular=True),
    GridIconSpec("LedRedOn", "sheet_09_v3_icons.jpg", 4, 2, 1, 1, mode="flood", bg_thresh=16, circular=True),
    GridIconSpec("LedOff", "sheet_09_v3_icons.jpg", 4, 2, 2, 1, mode="flood", bg_thresh=16, circular=True),
    # v5 bespoke Worldmap markers & secondary nav/toolbar icons:
    GridIconSpec("WorldTownRingVisited", "sheet_10_v5_secondary.jpg", 4, 2, 0, 0, mode="flood_holes", bg_thresh=18),
    GridIconSpec("WorldTownRingUnknown", "sheet_10_v5_secondary.jpg", 4, 2, 1, 0, mode="flood_holes", bg_thresh=18),
    GridIconSpec("WorldPartyBeacon", "sheet_10_v5_secondary.jpg", 4, 2, 2, 0, mode="flood_holes", bg_thresh=18),
    GridIconSpec("WorldQuestPin", "sheet_10_v5_secondary.jpg", 4, 2, 3, 0, mode="flood", bg_thresh=18, circular=True),
    GridIconSpec("NavTalk", "sheet_10_v5_secondary.jpg", 4, 2, 0, 1, mode="flood", bg_thresh=18),
    GridIconSpec("NavBarter", "sheet_10_v5_secondary.jpg", 4, 2, 1, 1, mode="flood_holes", bg_thresh=18),
    GridIconSpec("NavHistory", "sheet_10_v5_secondary.jpg", 4, 2, 2, 1, mode="flood", bg_thresh=18),
    GridIconSpec("WorldMenuIcon", "sheet_10_v5_secondary.jpg", 4, 2, 3, 1, mode="flood", bg_thresh=18),
    # v6 skeuomorphic unarmed combat weapon bay icons (Fist & Combat Boot):
    GridIconSpec("UnarmedFist", "sheet_11_v6_unarmed.jpg", 2, 1, 0, 0, mode="flood", bg_thresh=14),
    GridIconSpec("UnarmedKick", "sheet_11_v6_unarmed.jpg", 2, 1, 1, 0, mode="flood", bg_thresh=14),
]


def exterior_flood_alpha(
    img: Image.Image,
    thresh: int,
    erode: bool = True,
    punch_pure_black_holes: bool = False,
    hole_min_area: int = 45,
) -> Image.Image:
    rgba = img.convert("RGBA")
    w, h = rgba.size
    pix = rgba.load()

    visited = bytearray(w * h)
    q: collections.deque[Tuple[int, int]] = collections.deque()

    def is_bg(x: int, y: int) -> bool:
        r, g, b, _ = pix[x, y]
        return max(r, g, b) <= thresh

    for x in range(w):
        for y in (0, h - 1):
            idx = y * w + x
            if not visited[idx] and is_bg(x, y):
                visited[idx] = 1
                q.append((x, y))
    for y in range(h):
        for x in (0, w - 1):
            idx = y * w + x
            if not visited[idx] and is_bg(x, y):
                visited[idx] = 1
                q.append((x, y))

    while q:
        cx, cy = q.popleft()
        for nx, ny in ((cx - 1, cy), (cx + 1, cy), (cx, cy - 1), (cx, cy + 1)):
            if 0 <= nx < w and 0 <= ny < h:
                nidx = ny * w + nx
                if not visited[nidx] and is_bg(nx, ny):
                    visited[nidx] = 1
                    q.append((nx, ny))

    if punch_pure_black_holes:
        hole_thresh = min(thresh, 10)
        seen_hole = bytearray(w * h)
        for y in range(1, h - 1):
            row = y * w
            for x in range(1, w - 1):
                idx = row + x
                if visited[idx] or seen_hole[idx]:
                    continue
                r, g, b, _ = pix[x, y]
                if max(r, g, b) > hole_thresh:
                    continue
                comp: List[int] = []
                hq: collections.deque[Tuple[int, int]] = collections.deque([(x, y)])
                seen_hole[idx] = 1
                while hq:
                    cx, cy = hq.popleft()
                    comp.append(cy * w + cx)
                    for nx, ny in ((cx - 1, cy), (cx + 1, cy), (cx, cy - 1), (cx, cy + 1)):
                        if 0 <= nx < w and 0 <= ny < h:
                            nidx = ny * w + nx
                            if not visited[nidx] and not seen_hole[nidx]:
                                nr, ng, nb, _ = pix[nx, ny]
                                if max(nr, ng, nb) <= hole_thresh:
                                    seen_hole[nidx] = 1
                                    hq.append((nx, ny))
                if len(comp) >= hole_min_area:
                    comp_set = set(comp)
                    core_count = 0
                    for cidx in comp:
                        cx = cidx % w
                        cy = cidx // w
                        if (
                            ((cy - 1) * w + cx) in comp_set
                            and ((cy + 1) * w + cx) in comp_set
                            and (cy * w + (cx - 1)) in comp_set
                            and (cy * w + (cx + 1)) in comp_set
                        ):
                            core_count += 1
                    if core_count >= max(18, hole_min_area // 3):
                        for cidx in comp:
                            visited[cidx] = 1

    mask = Image.new("L", (w, h), 255)
    mpix = mask.load()
    for y in range(h):
        row = y * w
        for x in range(w):
            if visited[row + x]:
                mpix[x, y] = 0

    if erode:
        mask = mask.filter(ImageFilter.MinFilter(3))
        mask = mask.filter(ImageFilter.GaussianBlur(radius=0.6))
    else:
        mask = mask.filter(ImageFilter.GaussianBlur(radius=0.5))
    rgba.putalpha(mask)
    return rgba


def luma_alpha_extract(img: Image.Image, black_floor: int = 10) -> Image.Image:
    rgba = img.convert("RGBA")
    w, h = rgba.size
    pix = rgba.load()
    for y in range(h):
        for x in range(w):
            r, g, b, _ = pix[x, y]
            peak = max(r, g, b)
            if peak <= black_floor:
                pix[x, y] = (0, 0, 0, 0)
            else:
                a = min(255, int(round((peak - black_floor) * 2.15)))
                scale = 255.0 / max(peak, 1)
                boost = min(scale, 1.55)
                nr = min(255, int(round(r * boost)))
                ng = min(255, int(round(g * boost)))
                nb = min(255, int(round(b * boost)))
                pix[x, y] = (nr, ng, nb, a)
    return rgba


def soft_glow_extract(img: Image.Image, thresh: int = 14) -> Image.Image:
    base = exterior_flood_alpha(img, thresh=thresh, erode=False, punch_pure_black_holes=False)
    w, h = base.size
    pix = base.load()
    for y in range(h):
        for x in range(w):
            r, g, b, a = pix[x, y]
            if a == 0:
                continue
            peak = max(r, g, b)
            if peak < 48:
                fade = int(round(max(0.0, (peak - thresh) / max(48 - thresh, 1)) * 255.0))
                na = min(a, max(0, min(255, fade)))
                if na > 0:
                    gain = min(2.2, 255.0 / max(na, 1))
                    r = min(255, int(round(r * gain * 0.65)))
                    g = min(255, int(round(g * gain * 0.85)))
                    b = min(255, int(round(b * gain * 0.65)))
                pix[x, y] = (r, g, b, na)
    return base


def crop_tight_alpha(img: Image.Image, alpha_cutoff: int = 24) -> Image.Image:
    alpha = img.getchannel("A")
    bw = alpha.point(lambda a: 255 if a >= alpha_cutoff else 0)
    bbox = bw.getbbox()
    if bbox is None:
        return img
    return img.crop(bbox)


def apply_circular_mask(img: Image.Image) -> Image.Image:
    w, h = img.size
    mask = Image.new("L", (w, h), 0)
    draw = ImageDraw.Draw(mask)
    draw.ellipse((1, 1, w - 2, h - 2), fill=255)
    mask = mask.filter(ImageFilter.GaussianBlur(radius=0.8))
    existing = img.getchannel("A")
    out_a = Image.new("L", (w, h))
    ep = existing.load()
    mp = mask.load()
    op = out_a.load()
    for y in range(h):
        for x in range(w):
            op[x, y] = min(ep[x, y], mp[x, y])
    out = img.copy()
    out.putalpha(out_a)
    return out


def make_seamless_metal_tile(sub: Image.Image, size: int = 128, bg_thresh: int = 16) -> Image.Image:
    extracted = exterior_flood_alpha(sub, bg_thresh, erode=True)
    tight = crop_tight_alpha(extracted, alpha_cutoff=128).convert("RGB")
    tw, th = tight.size
    mx = max(2, int(round(tw * 0.10)))
    my = max(2, int(round(th * 0.10)))
    pad = size // 4
    src = tight.crop((mx, my, tw - mx, th - my)).resize((size + pad, size + pad), Image.Resampling.LANCZOS)

    blur = src.filter(ImageFilter.GaussianBlur(radius=max(16, size // 5)))
    sw, sh = src.size
    spix = src.load()
    bpix = blur.load()
    mean_r = mean_g = mean_b = 0.0
    for y in range(sh):
        for x in range(sw):
            r, g, b = spix[x, y]
            mean_r += r
            mean_g += g
            mean_b += b
    total = float(sw * sh)
    mean_r /= total
    mean_g /= total
    mean_b /= total

    flat = Image.new("RGB", (sw, sh))
    fpix = flat.load()
    for y in range(sh):
        for x in range(sw):
            r, g, b = spix[x, y]
            br, bg, bb = bpix[x, y]
            fpix[x, y] = (
                int(round(max(0.0, min(255.0, r - br + mean_r)))),
                int(round(max(0.0, min(255.0, g - bg + mean_g)))),
                int(round(max(0.0, min(255.0, b - bb + mean_b)))),
            )

    tile_x = Image.new("RGB", (size, sh))
    txpix = tile_x.load()
    for y in range(sh):
        for x in range(size):
            if x < pad:
                t = 0.5 - 0.5 * math.cos(math.pi * (x + 0.5) / pad)
                r0, g0, b0 = fpix[size + x, y]
                r1, g1, b1 = fpix[x, y]
                txpix[x, y] = (
                    int(round(r0 * (1.0 - t) + r1 * t)),
                    int(round(g0 * (1.0 - t) + g1 * t)),
                    int(round(b0 * (1.0 - t) + b1 * t)),
                )
            else:
                txpix[x, y] = fpix[x, y]

    tile = Image.new("RGBA", (size, size), (0, 0, 0, 255))
    tpix = tile.load()
    for y in range(size):
        for x in range(size):
            if y < pad:
                t = 0.5 - 0.5 * math.cos(math.pi * (y + 0.5) / pad)
                r0, g0, b0 = txpix[x, size + y]
                r1, g1, b1 = txpix[x, y]
                tpix[x, y] = (
                    int(round(r0 * (1.0 - t) + r1 * t)),
                    int(round(g0 * (1.0 - t) + g1 * t)),
                    int(round(b0 * (1.0 - t) + b1 * t)),
                    255,
                )
            else:
                r1, g1, b1 = txpix[x, y]
                tpix[x, y] = (r1, g1, b1, 255)

    return tile


def make_seamless_rivet_beam_h(sub: Image.Image, target_w: int = 180, target_h: int = 36, bg_thresh: int = 16) -> Image.Image:
    """
    Extracts the horizontal riveted olive-iron beam aligned to exact rivet pitch
    (10 rivets -> 9 uniform periodic pitches of 20px each across 180px), removes
    any horizontal lighting gradient while preserving vertical 3D bevel shading,
    and crossfades one exact pitch so rivets and steel grain tile invisibly.
    """
    extracted = exterior_flood_alpha(sub, bg_thresh, erode=True)
    tight = crop_tight_alpha(extracted, alpha_cutoff=128).convert("RGB")
    tw, th = tight.size
    # Trim exact outer endcap margins so remaining span holds 10 evenly spaced rivet pitches
    mx = max(4, int(round(tw * 0.052)))
    pad = max(16, target_w // 9)  # Exactly 1 rivet pitch (20px for 180px)
    src = tight.crop((mx, 0, tw - mx, th)).resize((target_w + pad, target_h), Image.Resampling.LANCZOS)

    sw, sh = src.size
    spix = src.load()
    # Per-row horizontal mean equalization removes left-to-right gradient while keeping vertical bevel intact!
    flat = Image.new("RGB", (sw, sh))
    fpix = flat.load()
    win = 28
    for y in range(sh):
        row_r = [spix[x, y][0] for x in range(sw)]
        row_g = [spix[x, y][1] for x in range(sw)]
        row_b = [spix[x, y][2] for x in range(sw)]
        mr = sum(row_r) / sw
        mg = sum(row_g) / sw
        mb = sum(row_b) / sw
        for x in range(sw):
            x0 = max(0, x - win)
            x1 = min(sw, x + win + 1)
            cnt = x1 - x0
            lr = sum(row_r[x0:x1]) / cnt
            lg = sum(row_g[x0:x1]) / cnt
            lb = sum(row_b[x0:x1]) / cnt
            fpix[x, y] = (
                int(round(max(0.0, min(255.0, row_r[x] - lr + mr)))),
                int(round(max(0.0, min(255.0, row_g[x] - lg + mg)))),
                int(round(max(0.0, min(255.0, row_b[x] - lb + mb)))),
            )

    out = Image.new("RGBA", (target_w, target_h), (0, 0, 0, 255))
    opix = out.load()
    for y in range(target_h):
        for x in range(target_w):
            if x < pad:
                t = 0.5 - 0.5 * math.cos(math.pi * (x + 0.5) / pad)
                r0, g0, b0 = fpix[target_w + x, y]
                r1, g1, b1 = fpix[x, y]
                opix[x, y] = (
                    int(round(r0 * (1.0 - t) + r1 * t)),
                    int(round(g0 * (1.0 - t) + g1 * t)),
                    int(round(b0 * (1.0 - t) + b1 * t)),
                    255,
                )
            else:
                r1, g1, b1 = fpix[x, y]
                opix[x, y] = (r1, g1, b1, 255)
    return out


def make_seamless_rivet_corner(beam_h: Image.Image, beam_v: Image.Image, corner: str) -> Image.Image:
    """
    Synthesizes an exact 36x36 mitered olive-iron corner directly from
    SeamlessRivetBeamH (180x36) and SeamlessRivetBeamV (36x180) so that the
    outer/inner bevels and color tone match the beams PIXEL-FOR-PIXEL with zero
    step or splice seam, topped with a color-matched machined slotted bolt head.
    """
    bw, s = beam_h.size  # 180 x 36
    _, bh = beam_v.size  # 36 x 180
    hp = beam_h.load()
    vp = beam_v.load()
    out = Image.new("RGBA", (s, s), (0, 0, 0, 255))
    op = out.load()

    # Sample beam segments adjacent to the periodic endpoints so edges join seamlessly.
    for y in range(s):
        for x in range(s):
            if corner == "tl":
                hx = bw - s + x
                vy = bh - s + y
                d = x - y  # >= 0 => top beam_h, < 0 => left beam_v
            elif corner == "tr":
                hx = x
                vy = bh - s + y
                d = (s - 1 - x) - y  # >= 0 => top beam_h, < 0 => right beam_v
            elif corner == "bl":
                hx = bw - s + x
                vy = y
                d = x - (s - 1 - y)  # >= 0 => bottom beam_h, < 0 => left beam_v
            else:  # "br"
                hx = x
                vy = y
                d = (s - 1 - x) - (s - 1 - y)  # >= 0 => bottom beam_h, < 0 => right beam_v

            hr, hg, hb, _ = hp[hx % bw, y]
            vr, vg, vb, _ = vp[x, vy % bh]
            # Soft 2px feather across the 45-degree miter line
            t = max(0.0, min(1.0, (d + 1.5) / 3.0))
            op[x, y] = (
                int(round(vr * (1.0 - t) + hr * t)),
                int(round(vg * (1.0 - t) + hg * t)),
                int(round(vb * (1.0 - t) + hb * t)),
                255,
            )

    # Stamp a machined slotted olive-steel corner screw head centered cleanly in the miter square.
    # Drawn at 4x supersampling for silky metallic anti-aliasing matching the beam's exact tone.
    ss = 4
    S = s * ss
    cx = cy = (S - 1) * 0.5
    # Measure mean beam color to keep screw head 100% palette-locked.
    mr = sum(hp[i, s // 2][0] for i in range(0, bw, 4)) / (bw / 4)
    mg = sum(hp[i, s // 2][1] for i in range(0, bw, 4)) / (bw / 4)
    mb = sum(hp[i, s // 2][2] for i in range(0, bw, 4)) / (bw / 4)

    bolt = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    bp = bolt.load()
    r_outer = 9.2 * ss
    r_head = 7.4 * ss
    slot_angle = math.radians(-38.0 if corner in ("tl", "br") else 38.0)
    ca, sa = math.cos(slot_angle), math.sin(slot_angle)
    for yy in range(S):
        dy = yy - cy
        for xx in range(S):
            dx = xx - cx
            dist = math.hypot(dx, dy)
            if dist > r_outer + 2.0 * ss:
                continue
            # Countersunk recessed socket shadow
            if dist > r_head:
                ring_t = (dist - r_head) / (r_outer - r_head)
                if ring_t <= 1.0:
                    # Dark recessed collar with subtle bottom-right bevel highlight
                    lit = max(0.0, (dx * 0.7 + dy * 0.7) / max(dist, 1.0))
                    a = int(round(220 * (1.0 - 0.35 * ring_t)))
                    cr = int(round(mr * (0.22 + 0.30 * lit)))
                    cg = int(round(mg * (0.22 + 0.30 * lit)))
                    cb = int(round(mb * (0.20 + 0.28 * lit)))
                    bp[xx, yy] = (cr, cg, cb, a)
                else:
                    # Soft outer shadow feather
                    fade = max(0.0, 1.0 - (dist - r_outer) / (2.0 * ss))
                    bp[xx, yy] = (10, 9, 7, int(round(135 * fade)))
                continue

            # Domed metallic screw head lit from top-left (-0.707, -0.707)
            nx = dx / r_head
            ny = dy / r_head
            nz = math.sqrt(max(0.0, 1.0 - nx * nx - ny * ny))
            ndotl = max(0.0, -0.62 * nx - 0.62 * ny + 0.48 * nz)
            spec = (max(0.0, -0.55 * nx - 0.55 * ny + 0.63 * nz) ** 8) * 0.55
            shade = 0.46 + 0.92 * ndotl + spec

            # Recessed diagonal screw slot
            along = dx * ca + dy * sa
            perp = -dx * sa + dy * ca
            if abs(along) <= r_head * 0.86 and abs(perp) <= 1.45 * ss:
                if perp < -0.55 * ss:
                    shade *= 0.20  # deep shadow upper edge of slot
                elif perp > 0.75 * ss:
                    shade *= 1.15  # subtle catchlight on lower lip of slot
                else:
                    shade *= 0.28

            # Outer screw rim darkening
            if dist > r_head - 1.1 * ss:
                shade *= 0.72

            bp[xx, yy] = (
                int(round(max(0.0, min(255.0, mr * shade)))),
                int(round(max(0.0, min(255.0, mg * shade)))),
                int(round(max(0.0, min(255.0, mb * shade * 0.96)))),
                255,
            )

    bolt_small = bolt.resize((s, s), Image.Resampling.LANCZOS)
    return Image.alpha_composite(out, bolt_small)


def process_sprite(spec: SpriteSpec, sheets: dict[str, Image.Image]) -> Image.Image:
    sheet = sheets[spec.sheet]
    sw, sh = sheet.size
    l = int(round(spec.region[0] * sw))
    t = int(round(spec.region[1] * sh))
    r = int(round(spec.region[2] * sw))
    b = int(round(spec.region[3] * sh))
    sub = sheet.crop((l, t, r, b))

    if spec.kind == "seamless_tile":
        return make_seamless_metal_tile(sub, size=spec.target_w, bg_thresh=spec.bg_thresh)
    if spec.kind == "seamless_beam_h":
        return make_seamless_rivet_beam_h(sub, target_w=spec.target_w, target_h=spec.target_h, bg_thresh=spec.bg_thresh)
    if spec.kind == "seamless_beam_v":
        beam_h = make_seamless_rivet_beam_h(sub, target_w=spec.target_h, target_h=spec.target_w, bg_thresh=spec.bg_thresh)
        return beam_h.transpose(Image.Transpose.ROTATE_90)
    if spec.kind.startswith("seamless_corner_"):
        beam_h = make_seamless_rivet_beam_h(sub, target_w=180, target_h=36, bg_thresh=spec.bg_thresh)
        beam_v = beam_h.transpose(Image.Transpose.ROTATE_90)
        return make_seamless_rivet_corner(beam_h, beam_v, spec.kind.split("_")[-1])

    extracted = exterior_flood_alpha(sub, spec.bg_thresh, erode=True)
    cropped = crop_tight_alpha(extracted, alpha_cutoff=spec.alpha_cutoff)

    if abs(spec.rotate_deg) > 1e-3:
        cropped = cropped.rotate(spec.rotate_deg, resample=Image.Resampling.BICUBIC, expand=False)
        cropped = crop_tight_alpha(cropped, alpha_cutoff=spec.alpha_cutoff)

    tw = spec.target_w
    th = spec.target_h if spec.target_h > 0 else max(1, int(round(cropped.height * (tw / cropped.width))))
    resized = cropped.resize((tw, th), Image.Resampling.LANCZOS)

    if spec.circular:
        resized = apply_circular_mask(resized)

    return resized


def build_icon_atlas(
    sheets: dict[str, Image.Image],
    specs: List[GridIconSpec],
    atlas_cols: int,
    cell_size: int = 128,
    pad: int = 6,
    keep_outline: bool = False,
) -> Tuple[Image.Image, List[Tuple[GridIconSpec, int, int, int, int]]]:
    atlas_rows = (len(specs) + atlas_cols - 1) // atlas_cols
    atlas_w = atlas_cols * cell_size
    atlas_h = atlas_rows * cell_size
    atlas = Image.new("RGBA", (atlas_w, atlas_h), (0, 0, 0, 0))
    placements: List[Tuple[GridIconSpec, int, int, int, int]] = []

    inner_max = cell_size - pad * 2
    for idx, spec in enumerate(specs):
        sheet = sheets[spec.sheet]
        sw, sh = sheet.size
        cw = sw / spec.cols
        ch = sh / spec.rows
        l = int(round(spec.col * cw))
        t = int(round(spec.row * ch))
        r = int(round((spec.col + 1) * cw))
        b = int(round((spec.row + 1) * ch))
        sub = sheet.crop((l, t, r, b))

        if spec.mode == "luma_alpha":
            extracted = luma_alpha_extract(sub, black_floor=spec.bg_thresh)
            cropped = crop_tight_alpha(extracted, alpha_cutoff=18)
        elif spec.mode == "soft_glow":
            extracted = soft_glow_extract(sub, thresh=spec.bg_thresh)
            cropped = crop_tight_alpha(extracted, alpha_cutoff=14)
        elif spec.mode == "flood_holes":
            extracted = exterior_flood_alpha(
                sub,
                spec.bg_thresh,
                erode=not keep_outline,
                punch_pure_black_holes=True,
                hole_min_area=36,
            )
            cropped = crop_tight_alpha(extracted, alpha_cutoff=24)
        else:
            extracted = exterior_flood_alpha(
                sub,
                spec.bg_thresh,
                erode=not keep_outline,
                punch_pure_black_holes=False,
            )
            cropped = crop_tight_alpha(extracted, alpha_cutoff=24)

        scale = min(inner_max / max(cropped.width, 1), inner_max / max(cropped.height, 1))
        nw = max(1, int(round(cropped.width * scale)))
        nh = max(1, int(round(cropped.height * scale)))
        resized = cropped.resize((nw, nh), Image.Resampling.LANCZOS)
        if spec.lift_exposure > 1.01:
            rpix = resized.load()
            inv_gamma = 1.0 / spec.lift_exposure
            for py in range(resized.height):
                for px in range(resized.width):
                    r, g, b, a = rpix[px, py]
                    if a > 0:
                        nr = int(round(min(255.0, (r / 255.0) ** inv_gamma * 255.0 * 1.12)))
                        ng = int(round(min(255.0, (g / 255.0) ** inv_gamma * 255.0 * 1.14)))
                        nb = int(round(min(255.0, (b / 255.0) ** inv_gamma * 255.0 * 1.04)))
                        rpix[px, py] = (nr, ng, nb, a)
        if spec.circular:
            resized = apply_circular_mask(resized)

        dst_col = idx % atlas_cols
        dst_row = idx // atlas_cols
        cx = dst_col * cell_size
        cy = dst_row * cell_size
        ox = cx + (cell_size - nw) // 2
        oy = cy + (cell_size - nh) // 2
        atlas.paste(resized, (ox, oy), resized)
        placements.append((spec, cx, cy, cell_size, cell_size))

    return atlas, placements


def pack_shelf(items: List[Tuple[SpriteSpec, Image.Image]], atlas_w: int = 1024, pad: int = 6):
    ordered = sorted(items, key=lambda pair: (-pair[1].height, -pair[1].width))
    x = pad
    y = pad
    row_h = 0
    placements = []

    for spec, im in ordered:
        w, h = im.size
        if x + w + pad > atlas_w:
            x = pad
            y += row_h + pad
            row_h = 0
        placements.append((spec, im, x, y, w, h))
        x += w + pad
        row_h = max(row_h, h)

    total_h = y + row_h + pad
    atlas_h = 1
    while atlas_h < total_h:
        atlas_h <<= 1
    return atlas_w, atlas_h, placements


def paste_with_bleed(atlas: Image.Image, im: Image.Image, x: int, y: int, kind: str) -> None:
    """
    Pastes `im` into `atlas` with a 2px gutter bleed so SDL_ScaleModeLinear
    never samples transparent black pixels across sprite/tile edges.
    """
    aw, ah = atlas.size
    w, h = im.size
    sp = im.load()
    ap = atlas.load()
    pad_b = 2

    if kind == "seamless_tile":
        for dy in range(-pad_b, h + pad_b):
            sy = dy % h
            for dx in range(-pad_b, w + pad_b):
                sx = dx % w
                ax, ay = x + dx, y + dy
                if 0 <= ax < aw and 0 <= ay < ah:
                    ap[ax, ay] = sp[sx, sy]
    elif kind == "seamless_beam_h":
        for dy in range(-pad_b, h + pad_b):
            sy = max(0, min(h - 1, dy))
            for dx in range(-pad_b, w + pad_b):
                sx = dx % w
                ax, ay = x + dx, y + dy
                if 0 <= ax < aw and 0 <= ay < ah:
                    ap[ax, ay] = sp[sx, sy]
    elif kind == "seamless_beam_v":
        for dy in range(-pad_b, h + pad_b):
            sy = dy % h
            for dx in range(-pad_b, w + pad_b):
                sx = max(0, min(w - 1, dx))
                ax, ay = x + dx, y + dy
                if 0 <= ax < aw and 0 <= ay < ah:
                    ap[ax, ay] = sp[sx, sy]
    else:
        atlas.paste(im, (x, y), im)


def write_cpp_header(
    atlas_w: int,
    atlas_h: int,
    placements,
    pipboy_size: Tuple[int, int],
    pipboy_placements,
    ui_icon_size: Tuple[int, int],
    ui_icon_placements,
) -> None:
    by_name = {spec.enum_name: (x, y, w, h, spec) for spec, _, x, y, w, h in placements}

    lines = [
        "#ifndef FALLOUT_MUI_RETRO_ATLAS_DATA_H_",
        "#define FALLOUT_MUI_RETRO_ATLAS_DATA_H_",
        "",
        "// Auto-generated by tools/build_retro_ui_atlas.py.",
        "// Matches engine/files/ce.dat/art/ui_retro/{retro_atlas,pipboy_icons,retro_ui_icons}.png.",
        "",
        "namespace fallout {",
        "",
        f"constexpr int kRetroAtlasWidth = {atlas_w};",
        f"constexpr int kRetroAtlasHeight = {atlas_h};",
        f"constexpr int kPipboyIconsWidth = {pipboy_size[0]};",
        f"constexpr int kPipboyIconsHeight = {pipboy_size[1]};",
        f"constexpr int kRetroUiIconsWidth = {ui_icon_size[0]};",
        f"constexpr int kRetroUiIconsHeight = {ui_icon_size[1]};",
        "",
        "enum class RetroSpriteId : int {",
    ]
    for spec in SPRITES:
        lines.append(f"    {spec.enum_name},")
    lines.extend([
        "    Count,",
        "};",
        "",
        "struct RetroSpriteMetrics {",
        "    int x;",
        "    int y;",
        "    int w;",
        "    int h;",
        "    int insetL;",
        "    int insetT;",
        "    int insetR;",
        "    int insetB;",
        "};",
        "",
        "constexpr RetroSpriteMetrics kRetroSpriteMetrics[static_cast<int>(RetroSpriteId::Count)] = {",
    ])
    for spec in SPRITES:
        x, y, w, h, s = by_name[spec.enum_name]
        il = int(round(w * s.inset_frac[0]))
        it = int(round(h * s.inset_frac[1]))
        ir = int(round(w * s.inset_frac[2]))
        ib = int(round(h * s.inset_frac[3]))
        lines.append(f"    {{ {x}, {y}, {w}, {h}, {il}, {it}, {ir}, {ib} }}, // {spec.enum_name}")
    lines.extend([
        "};",
        "",
        "struct RetroIconCell {",
        "    int x;",
        "    int y;",
        "    int w;",
        "    int h;",
        "};",
        "",
        "enum class PipboyIconId : int {",
    ])
    for spec in PIPBOY_ICONS:
        lines.append(f"    {spec.enum_name},")
    lines.extend([
        "    Count,",
        "};",
        "",
        "constexpr RetroIconCell kPipboyIconCells[static_cast<int>(PipboyIconId::Count)] = {",
    ])
    for spec, x, y, w, h in pipboy_placements:
        lines.append(f"    {{ {x}, {y}, {w}, {h} }}, // {spec.enum_name}")
    lines.extend([
        "};",
        "",
        "enum class RetroUiIconId : int {",
    ])
    for spec in RETRO_UI_ICONS:
        lines.append(f"    {spec.enum_name},")
    lines.extend([
        "    Count,",
        "};",
        "",
        "constexpr RetroIconCell kRetroUiIconCells[static_cast<int>(RetroUiIconId::Count)] = {",
    ])
    for spec, x, y, w, h in ui_icon_placements:
        lines.append(f"    {{ {x}, {y}, {w}, {h} }}, // {spec.enum_name}")
    lines.extend([
        "};",
        "",
        "} // namespace fallout",
        "",
        "#endif /* FALLOUT_MUI_RETRO_ATLAS_DATA_H_ */",
        "",
    ])
    OUT_HEADER.write_text("\n".join(lines), encoding="utf-8", newline="\n")


def checker_bg(w: int, h: int, step: int = 16) -> Image.Image:
    bg = Image.new("RGBA", (w, h), (32, 34, 36, 255))
    draw = ImageDraw.Draw(bg)
    for yy in range(0, h, step):
        for xx in range(0, w, step):
            if ((xx // step) + (yy // step)) % 2 == 0:
                draw.rectangle((xx, yy, xx + step - 1, yy + step - 1), fill=(48, 52, 56, 255))
    return bg


def make_debug_preview(atlas: Image.Image, placements) -> Image.Image:
    comp = Image.alpha_composite(checker_bg(*atlas.size), atlas)
    draw = ImageDraw.Draw(comp)
    for spec, _, x, y, sw, sh in placements:
        draw.rectangle((x, y, x + sw - 1, y + sh - 1), outline=(80, 220, 120, 220), width=1)
        il = int(round(sw * spec.inset_frac[0]))
        it = int(round(sh * spec.inset_frac[1]))
        ir = int(round(sw * spec.inset_frac[2]))
        ib = int(round(sh * spec.inset_frac[3]))
        if il > 0 or it > 0 or ir > 0 or ib > 0:
            draw.line((x + il, y, x + il, y + sh - 1), fill=(255, 196, 64, 170))
            draw.line((x + sw - ir, y, x + sw - ir, y + sh - 1), fill=(255, 196, 64, 170))
            draw.line((x, y + it, x + sw - 1, y + it), fill=(255, 196, 64, 170))
            draw.line((x, y + sh - ib, x + sw - 1, y + sh - ib), fill=(255, 196, 64, 170))
    return comp


def make_grid_debug(atlas: Image.Image, placements) -> Image.Image:
    comp = Image.alpha_composite(checker_bg(*atlas.size), atlas)
    draw = ImageDraw.Draw(comp)
    for spec, x, y, w, h in placements:
        draw.rectangle((x, y, x + w - 1, y + h - 1), outline=(80, 220, 120, 190), width=1)
    return comp


def main() -> None:
    parser = argparse.ArgumentParser(description="Build Fallout 2 Handheld retro UI texture atlases.")
    parser.add_argument("--debug-dir", type=Path, default=None, help="Optional directory for debug contact sheets.")
    args = parser.parse_args()

    needed_sheets = set(spec.sheet for spec in SPRITES)
    needed_sheets.update(spec.sheet for spec in PIPBOY_ICONS)
    needed_sheets.update(spec.sheet for spec in RETRO_UI_ICONS)

    sheets: dict[str, Image.Image] = {}
    for name in sorted(needed_sheets):
        path = RAW_DIR / name
        if not path.exists():
            raise FileNotFoundError(f"Missing raw sheet: {path}")
        sheets[name] = Image.open(path).convert("RGB")

    processed = [(spec, process_sprite(spec, sheets)) for spec in SPRITES]
    atlas_w, atlas_h, placements = pack_shelf(processed, atlas_w=1024, pad=6)

    atlas = Image.new("RGBA", (atlas_w, atlas_h), (0, 0, 0, 0))
    by_img = {}
    for spec, im, x, y, w, h in placements:
        paste_with_bleed(atlas, im, x, y, spec.kind)
        by_img[spec.enum_name] = im

    pipboy_atlas, pipboy_placements = build_icon_atlas(
        sheets, PIPBOY_ICONS, atlas_cols=4, cell_size=128, pad=6, keep_outline=True
    )
    ui_icons_atlas, ui_icon_placements = build_icon_atlas(
        sheets, RETRO_UI_ICONS, atlas_cols=5, cell_size=128, pad=6, keep_outline=False
    )

    OUT_DIR.mkdir(parents=True, exist_ok=True)
    atlas.save(OUT_ATLAS_PNG, format="PNG", optimize=True)
    pipboy_atlas.save(OUT_PIPBOY_PNG, format="PNG", optimize=True)
    ui_icons_atlas.save(OUT_UI_ICONS_PNG, format="PNG", optimize=True)

    write_cpp_header(
        atlas_w,
        atlas_h,
        placements,
        pipboy_atlas.size,
        pipboy_placements,
        ui_icons_atlas.size,
        ui_icon_placements,
    )

    if args.debug_dir is not None:
        args.debug_dir.mkdir(parents=True, exist_ok=True)
        make_debug_preview(atlas, placements).save(args.debug_dir / "atlas_preview_debug.png", format="PNG", optimize=True)
        make_grid_debug(pipboy_atlas, pipboy_placements).save(args.debug_dir / "pipboy_icons_debug.png", format="PNG", optimize=True)
        make_grid_debug(ui_icons_atlas, ui_icon_placements).save(args.debug_dir / "retro_ui_icons_debug.png", format="PNG", optimize=True)

        # Render a 4-corner miter frame joint test preview so corners vs beams can be visually inspected!
        bh = by_img["SeamlessRivetBeamH"]
        bv = by_img["SeamlessRivetBeamV"]
        ctl = by_img["SeamlessRivetCornerTL"]
        ctr = by_img["SeamlessRivetCornerTR"]
        cbl = by_img["SeamlessRivetCornerBL"]
        cbr = by_img["SeamlessRivetCornerBR"]
        s = ctl.size[0]
        bw = bh.size[0]
        frame = Image.new("RGBA", (bw + s * 2, bw + s * 2), (24, 24, 24, 255))
        frame.paste(ctl, (0, 0))
        frame.paste(bh, (s, 0))
        frame.paste(ctr, (s + bw, 0))
        frame.paste(bv, (0, s))
        frame.paste(bv, (s + bw, s))
        frame.paste(cbl, (0, s + bw))
        frame.paste(bh, (s, s + bw))
        frame.paste(cbr, (s + bw, s + bw))
        frame.save(args.debug_dir / "seamless_frame_corners_debug.png", format="PNG", optimize=True)

    print(f"retro_atlas.png: {atlas_w}x{atlas_h} ({OUT_ATLAS_PNG.stat().st_size / 1024:.1f} KB), {len(placements)} sprites")
    print(f"pipboy_icons.png: {pipboy_atlas.size[0]}x{pipboy_atlas.size[1]} ({OUT_PIPBOY_PNG.stat().st_size / 1024:.1f} KB), {len(pipboy_placements)} icons")
    print(f"retro_ui_icons.png: {ui_icons_atlas.size[0]}x{ui_icons_atlas.size[1]} ({OUT_UI_ICONS_PNG.stat().st_size / 1024:.1f} KB), {len(ui_icon_placements)} icons")
    print(f"Generated header: {OUT_HEADER}")


if __name__ == "__main__":
    main()
