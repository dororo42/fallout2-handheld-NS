#include "mui_retro_atlas.h"

#include <algorithm>
#include <cmath>
#include <vector>

#ifndef MUI_RETRO_ATLAS_LOGIC_ONLY
#include <lodepng.h>

#include "db.h"
#include "debug.h"
#endif

namespace fallout {

namespace {

    // Atlas sprites are authored at ~2.4x reference resolution so corners and
    // rust pits stay crisp on 2.5x–3.0x phones & 3K tablets while sizing cleanly in dp.
    constexpr float kAtlasPxPerDp = 2.4f;

#ifndef MUI_RETRO_ATLAS_LOGIC_ONLY
    struct AtlasCache {
        bool attempted = false;
        bool loaded = false;
        int width = 0;
        int height = 0;
        unsigned int version = 1;
        std::vector<unsigned char> rgba;
    };

    AtlasCache gMainAtlas;
    AtlasCache gPipboyAtlas;
    AtlasCache gUiIconsAtlas;

    bool readVfsBytes(const char* winPath, const char* posixPath, std::vector<unsigned char>& encoded)
    {
        const char* candidates[2] = { winPath, posixPath };
        for (const char* path : candidates) {
            int size = 0;
            if (dbGetFileSize(path, &size) == 0 && size > 0) {
                encoded.resize(static_cast<size_t>(size));
                if (dbGetFileContents(path, encoded.data()) == 0) {
                    return true;
                }
            }
        }
        return false;
    }

    SDL_Texture* ensureAtlasTexture(AtlasCache& cache, const char* texKey, const char* winPath, const char* posixPath)
    {
        if (muiDrawGetRenderer() == nullptr) {
            return nullptr;
        }
        if (!cache.attempted) {
            cache.attempted = true;
            std::vector<unsigned char> encoded;
            if (readVfsBytes(winPath, posixPath, encoded)) {
                unsigned w = 0;
                unsigned h = 0;
                unsigned err = lodepng::decode(cache.rgba, w, h, encoded);
                if (err == 0 && w > 0 && h > 0) {
                    cache.width = static_cast<int>(w);
                    cache.height = static_cast<int>(h);
                    cache.loaded = true;
                } else {
                    cache.rgba.clear();
                    debugPrint("MUI_RETRO: failed to decode %s: %s\n", posixPath, lodepng_error_text(err));
                }
            }
        }
        if (!cache.loaded) {
            return nullptr;
        }
        return muiRgbaTextureSmooth(texKey, cache.rgba.data(), cache.width, cache.height, cache.version);
    }

    SDL_Texture* ensureMainAtlas()
    {
        return ensureAtlasTexture(gMainAtlas, "retro_ui_atlas", "art\\ui_retro\\retro_atlas.png", "art/ui_retro/retro_atlas.png");
    }

    SDL_Texture* ensurePipboyAtlas()
    {
        return ensureAtlasTexture(gPipboyAtlas, "retro_pipboy_icons", "art\\ui_retro\\pipboy_icons.png", "art/ui_retro/pipboy_icons.png");
    }

    SDL_Texture* ensureUiIconsAtlas()
    {
        return ensureAtlasTexture(gUiIconsAtlas, "retro_ui_icons", "art\\ui_retro\\retro_ui_icons.png", "art/ui_retro/retro_ui_icons.png");
    }

    MuiColor mulTint(MuiColor a, Uint8 r, Uint8 g, Uint8 b)
    {
        return {
            static_cast<Uint8>(static_cast<int>(a.r) * r / 255),
            static_cast<Uint8>(static_cast<int>(a.g) * g / 255),
            static_cast<Uint8>(static_cast<int>(a.b) * b / 255),
            a.a,
        };
    }

    // Draws a 100% seamless periodic texture tiled at integer-aligned pixel steps
    // inside `dst`, clipped cleanly to `dst`. Because every quad samples the exact
    // full `src` box (with 2px periodic bleed in retro_atlas.png), there are ZERO
    // 1px seams, ZERO subpixel cracks, and ZERO horizontal/vertical stretching.
    void drawSeamlessTiledFill(
        SDL_Texture* tex,
        const SDL_Rect& src,
        const MuiRect& dst,
        float tileW,
        float tileH,
        MuiColor tint,
        float phaseX = 0.0f,
        float phaseY = 0.0f)
    {
        if (src.w <= 0 || src.h <= 0 || dst.w <= 0.25f || dst.h <= 0.25f) {
            return;
        }
        tileW = std::max(std::round(tileW), 16.0f);
        tileH = std::max(std::round(tileH), 16.0f);

        int cols = static_cast<int>(std::ceil(dst.w / tileW)) + 2;
        int rows = static_cast<int>(std::ceil(dst.h / tileH)) + 2;
        if (cols * rows > 256) {
            float factor = std::sqrt(static_cast<float>(cols * rows) / 256.0f);
            tileW = std::max(std::round(tileW * factor), 16.0f);
            tileH = std::max(std::round(tileH * factor), 16.0f);
        }

        float offX = std::fmod(std::fabs(phaseX), tileW);
        float offY = std::fmod(std::fabs(phaseY), tileH);
        float startX = std::floor(dst.x) - std::floor(offX);
        float startY = std::floor(dst.y) - std::floor(offY);
        float endX = std::ceil(dst.right());
        float endY = std::ceil(dst.bottom());

        muiPushClip(dst);
        for (float y = startY; y < endY; y += tileH) {
            for (float x = startX; x < endX; x += tileW) {
                muiDrawTexturePart(tex, src, { x, y, tileW, tileH }, tint);
            }
        }
        muiPopClip();
    }

    bool usesSeamlessButtonFace(RetroSpriteId id)
    {
        return id == RetroSpriteId::SymPlateIdle
            || id == RetroSpriteId::SymPlateActive
            || id == RetroSpriteId::PlateDanger;
    }
#endif

} // namespace

const RetroSpriteMetrics& muiRetroSpriteMetrics(RetroSpriteId id)
{
    int idx = static_cast<int>(id);
    if (idx < 0 || idx >= static_cast<int>(RetroSpriteId::Count)) {
        idx = 0;
    }
    return kRetroSpriteMetrics[idx];
}

const RetroIconCell& muiRetroPipboyIconCell(PipboyIconId id)
{
    int idx = static_cast<int>(id);
    if (idx < 0 || idx >= static_cast<int>(PipboyIconId::Count)) {
        idx = 0;
    }
    return kPipboyIconCells[idx];
}

const RetroIconCell& muiRetroUiIconCell(RetroUiIconId id)
{
    int idx = static_cast<int>(id);
    if (idx < 0 || idx >= static_cast<int>(RetroUiIconId::Count)) {
        idx = 0;
    }
    return kRetroUiIconCells[idx];
}

int muiRetroBuildNineSlicePatches(
    const RetroSpriteMetrics& m,
    const MuiRect& dst,
    float dpScale,
    float borderScale,
    RetroNineSlicePatch out[9])
{
    if (out == nullptr || m.w <= 0 || m.h <= 0 || dst.w <= 0.5f || dst.h <= 0.5f) {
        return 0;
    }

    int sl = std::clamp(m.insetL, 0, m.w / 2);
    int sr = std::clamp(m.insetR, 0, m.w - sl);
    int st = std::clamp(m.insetT, 0, m.h / 2);
    int sb = std::clamp(m.insetB, 0, m.h - st);

    if (sl == 0 && sr == 0 && st == 0 && sb == 0) {
        out[0] = { { m.x, m.y, m.w, m.h }, dst };
        return 1;
    }

    float scale = std::max(dpScale, 0.5f) * std::max(borderScale, 0.25f) / kAtlasPxPerDp;
    float dl = static_cast<float>(sl) * scale;
    float dr = static_cast<float>(sr) * scale;
    float dt = static_cast<float>(st) * scale;
    float db = static_cast<float>(sb) * scale;

    if (dl + dr > dst.w) {
        float k = dst.w / std::max(dl + dr, 1e-4f);
        dl *= k;
        dr *= k;
    }
    if (dt + db > dst.h) {
        float k = dst.h / std::max(dt + db, 1e-4f);
        dt *= k;
        db *= k;
    }

    int sx[4] = { m.x, m.x + sl, m.x + m.w - sr, m.x + m.w };
    int sy[4] = { m.y, m.y + st, m.y + m.h - sb, m.y + m.h };

    float dx[4] = { dst.x, dst.x + dl, dst.x + dst.w - dr, dst.x + dst.w };
    float dy[4] = { dst.y, dst.y + dt, dst.y + dst.h - db, dst.y + dst.h };

    int count = 0;
    for (int row = 0; row < 3; row++) {
        int sh = sy[row + 1] - sy[row];
        float dh = dy[row + 1] - dy[row];
        if (sh <= 0 || dh <= 0.25f) {
            continue;
        }
        for (int col = 0; col < 3; col++) {
            int sw = sx[col + 1] - sx[col];
            float dw = dx[col + 1] - dx[col];
            if (sw <= 0 || dw <= 0.25f) {
                continue;
            }
            out[count++] = {
                { sx[col], sy[row], sw, sh },
                { dx[col], dy[row], dw, dh },
            };
        }
    }
    return count;
}

int muiRetroBuildTiledQuads(
    const SDL_Rect& src,
    const MuiRect& dst,
    float tileScale,
    RetroNineSlicePatch* out,
    int maxOut)
{
    if (out == nullptr || maxOut <= 0 || src.w <= 0 || src.h <= 0 || dst.w <= 0.25f || dst.h <= 0.25f) {
        return 0;
    }
    float tileW = std::max(static_cast<float>(src.w) * std::max(tileScale, 0.1f), 8.0f);
    float tileH = std::max(static_cast<float>(src.h) * std::max(tileScale, 0.1f), 8.0f);
    int count = 0;
    for (float y = dst.y; y < dst.bottom() - 0.2f && count < maxOut; y += tileH) {
        float dh = std::min(tileH, dst.bottom() - y);
        int sh = std::clamp(static_cast<int>(std::round(static_cast<float>(src.h) * (dh / tileH))), 1, src.h);
        for (float x = dst.x; x < dst.right() - 0.2f && count < maxOut; x += tileW) {
            float dw = std::min(tileW, dst.right() - x);
            int sw = std::clamp(static_cast<int>(std::round(static_cast<float>(src.w) * (dw / tileW))), 1, src.w);
            out[count++] = {
                { src.x, src.y, sw, sh },
                { x, y, dw, dh },
            };
        }
    }
    return count;
}

#ifndef MUI_RETRO_ATLAS_LOGIC_ONLY
bool muiRetroAtlasAvailable()
{
    return ensureMainAtlas() != nullptr;
}

bool muiRetroDrawSprite(RetroSpriteId id, const MuiRect& dst, MuiColor tint)
{
    if (dst.w <= 0.5f || dst.h <= 0.5f) {
        return false;
    }
    SDL_Texture* tex = ensureMainAtlas();
    if (tex == nullptr) {
        return false;
    }
    const RetroSpriteMetrics& m = muiRetroSpriteMetrics(id);
    SDL_Rect src = { m.x, m.y, m.w, m.h };
    muiDrawTexturePart(tex, src, dst, tint);
    return true;
}

bool muiRetroDrawSpriteAspect(RetroSpriteId id, const MuiRect& bounds, MuiColor tint)
{
    if (bounds.w <= 0.5f || bounds.h <= 0.5f) {
        return false;
    }
    const RetroSpriteMetrics& m = muiRetroSpriteMetrics(id);
    MuiRect fit = muiFitRect(bounds, static_cast<float>(m.w), static_cast<float>(m.h));
    return muiRetroDrawSprite(id, fit, tint);
}

bool muiRetroDrawNineSlice(RetroSpriteId id, const MuiRect& dst, float dpScale, float borderScale, MuiColor tint)
{
    if (dst.w <= 0.5f || dst.h <= 0.5f) {
        return false;
    }
    SDL_Texture* tex = ensureMainAtlas();
    if (tex == nullptr) {
        return false;
    }
    const RetroSpriteMetrics& m = muiRetroSpriteMetrics(id);
    int sl = std::clamp(m.insetL, 0, m.w / 2);
    int sr = std::clamp(m.insetR, 0, m.w - sl);
    int st = std::clamp(m.insetT, 0, m.h / 2);
    int sb = std::clamp(m.insetB, 0, m.h - st);

    if (sl == 0 && sr == 0 && st == 0 && sb == 0) {
        muiDrawTexturePart(tex, { m.x, m.y, m.w, m.h }, dst, tint);
        return true;
    }

    const bool isChassis = (id == RetroSpriteId::ChassisPanel);
    const bool isMetalPlate = usesSeamlessButtonFace(id);

    float scale = std::max(dpScale, 0.5f) * std::max(borderScale, 0.25f) / kAtlasPxPerDp;
    float dl = std::round(static_cast<float>(sl) * scale);
    float dr = std::round(static_cast<float>(sr) * scale);
    float dt = std::round(static_cast<float>(st) * scale);
    float db = std::round(static_cast<float>(sb) * scale);

    // Snap outer & inner split lines to EXACT integer pixels so SDL_RenderCopyF
    // never opens a 1px subpixel black crack between adjacent 9-slice patches!
    const float x0 = std::floor(dst.x);
    const float x3 = std::ceil(dst.x + dst.w);
    const float y0 = std::floor(dst.y);
    const float y3 = std::ceil(dst.y + dst.h);
    const float snapW = std::max(x3 - x0, 1.0f);
    const float snapH = std::max(y3 - y0, 1.0f);

    if (dl + dr > snapW) {
        float k = snapW / std::max(dl + dr, 1e-4f);
        dl = std::floor(dl * k);
        dr = std::floor(dr * k);
    }
    if (dt + db > snapH) {
        float k = snapH / std::max(dt + db, 1e-4f);
        dt = std::floor(dt * k);
        db = std::floor(db * k);
    }

    int sx[4] = { m.x, m.x + sl, m.x + m.w - sr, m.x + m.w };
    int sy[4] = { m.y, m.y + st, m.y + m.h - sb, m.y + m.h };
    float dx[4] = { x0, std::clamp(x0 + dl, x0, x3), std::clamp(x3 - dr, x0 + dl, x3), x3 };
    float dy[4] = { y0, std::clamp(y0 + dt, y0, y3), std::clamp(y3 - db, y0 + dt, y3), y3 };

    if (!isChassis && !isMetalPlate) {
        int drawnPatches = 0;
        for (int row = 0; row < 3; row++) {
            int sh = sy[row + 1] - sy[row];
            float dh = dy[row + 1] - dy[row];
            if (sh <= 0 || dh <= 0.25f) {
                continue;
            }
            for (int col = 0; col < 3; col++) {
                int sw = sx[col + 1] - sx[col];
                float dw = dx[col + 1] - dx[col];
                if (sw <= 0 || dw <= 0.25f) {
                    continue;
                }
                muiDrawTexturePart(tex, { sx[col], sy[row], sw, sh }, { dx[col], dy[row], dw, dh }, tint);
                drawnPatches++;
            }
        }
        return drawnPatches > 0;
    }

    const RetroSpriteMetrics& tileM = muiRetroSpriteMetrics(RetroSpriteId::SeamlessMetalTile);
    const SDL_Rect seamlessSrc = { tileM.x, tileM.y, tileM.w, tileM.h };
    const float tileGrain = std::max(dpScale, 0.5f) / 1.48f;
    const float tileW = static_cast<float>(tileM.w) * tileGrain;
    const float tileH = static_cast<float>(tileM.h) * tileGrain;

    if (isChassis) {
        // 1) Seamless 1:1 heavy-rust interior metal fill (ZERO seams, ZERO stretch).
        MuiRect centerDst = { dx[1], dy[1], dx[2] - dx[1], dy[2] - dy[1] };
        if (centerDst.w > 0.25f && centerDst.h > 0.25f) {
            float phaseX = dst.x * 0.37f + dst.y * 0.19f;
            float phaseY = dst.y * 0.41f + dst.x * 0.13f;
            drawSeamlessTiledFill(tex, seamlessSrc, centerDst, tileW, tileH, mulTint(tint, 214, 210, 200), phaseX, phaseY);

            // Subtle inner ambient shading around the recessed steel rim for authentic depth.
            float rimShadow = std::clamp(6.0f * dpScale, 3.0f, std::min(centerDst.w, centerDst.h) * 0.18f);
            muiFillGradient({ centerDst.x, centerDst.y, centerDst.w, rimShadow },
                muiRgb(0x090806, 125), muiRgb(0x090806, 125), muiRgb(0x090806, 0), muiRgb(0x090806, 0));
            muiFillGradient({ centerDst.x, centerDst.bottom() - rimShadow, centerDst.w, rimShadow },
                muiRgb(0x090806, 0), muiRgb(0x090806, 0), muiRgb(0x090806, 140), muiRgb(0x090806, 140));
            muiFillGradient({ centerDst.x, centerDst.y, rimShadow, centerDst.h },
                muiRgb(0x090806, 110), muiRgb(0x090806, 0), muiRgb(0x090806, 110), muiRgb(0x090806, 0));
            muiFillGradient({ centerDst.right() - rimShadow, centerDst.y, rimShadow, centerDst.h },
                muiRgb(0x090806, 0), muiRgb(0x090806, 125), muiRgb(0x090806, 0), muiRgb(0x090806, 125));
        }

        // 2) Continuous splice-free riveted steel beams along all 4 borders!
        const RetroSpriteMetrics& beamHM = muiRetroSpriteMetrics(RetroSpriteId::SeamlessRivetBeamH);
        const RetroSpriteMetrics& beamVM = muiRetroSpriteMetrics(RetroSpriteId::SeamlessRivetBeamV);
        const SDL_Rect beamHSrc = { beamHM.x, beamHM.y, beamHM.w, beamHM.h };
        const SDL_Rect beamVSrc = { beamVM.x, beamVM.y, beamVM.w, beamVM.h };
        const MuiColor beamTint = mulTint(tint, 224, 218, 206);

        if (dx[2] - dx[1] > 0.25f) {
            if (dt > 0.25f) {
                float bw = static_cast<float>(beamHM.w) * (dt / static_cast<float>(beamHM.h));
                drawSeamlessTiledFill(tex, beamHSrc, { dx[1], dy[0], dx[2] - dx[1], dt }, bw, dt, beamTint);
            }
            if (db > 0.25f) {
                float bw = static_cast<float>(beamHM.w) * (db / static_cast<float>(beamHM.h));
                drawSeamlessTiledFill(tex, beamHSrc, { dx[1], dy[2], dx[2] - dx[1], db }, bw, db, beamTint);
            }
        }
        if (dy[2] - dy[1] > 0.25f) {
            if (dl > 0.25f) {
                float bh = static_cast<float>(beamVM.h) * (dl / static_cast<float>(beamVM.w));
                drawSeamlessTiledFill(tex, beamVSrc, { dx[0], dy[1], dl, dy[2] - dy[1] }, dl, bh, beamTint);
            }
            if (dr > 0.25f) {
                float bh = static_cast<float>(beamVM.h) * (dr / static_cast<float>(beamVM.w));
                drawSeamlessTiledFill(tex, beamVSrc, { dx[2], dy[1], dr, dy[2] - dy[1] }, dr, bh, beamTint);
            }
        }

        // 3) 4 pixel-matched mitered olive-iron bolted corner caps (ZERO color/bevel splice!).
        const RetroSpriteId cornerIds[2][2] = {
            { RetroSpriteId::SeamlessRivetCornerTL, RetroSpriteId::SeamlessRivetCornerTR },
            { RetroSpriteId::SeamlessRivetCornerBL, RetroSpriteId::SeamlessRivetCornerBR },
        };
        const int cRows[2] = { 0, 2 };
        const int cCols[2] = { 0, 2 };
        for (int ri = 0; ri < 2; ri++) {
            int r = cRows[ri];
            for (int ci = 0; ci < 2; ci++) {
                int c = cCols[ci];
                float dw = dx[c + 1] - dx[c];
                float dh = dy[r + 1] - dy[r];
                if (dw > 0.25f && dh > 0.25f) {
                    const RetroSpriteMetrics& cm = muiRetroSpriteMetrics(cornerIds[ri][ci]);
                    muiDrawTexturePart(tex, { cm.x, cm.y, cm.w, cm.h }, { dx[c], dy[r], dw, dh }, beamTint);
                }
            }
        }
        return true;
    }

    // Wide heavy-rust metal button plates (SymPlateIdle / SymPlateActive / PlateDanger):
    // Corners & bevel rims preserve crisp 1:1 screw geometry; center face uses 1:1
    // seamless pitted iron grain with per-button UV phase so wide buttons NEVER stretch!
    const bool isActive = (id == RetroSpriteId::SymPlateActive);
    const bool isDanger = (id == RetroSpriteId::PlateDanger);

    if (isDanger) {
        // PlateDanger's raw left slice contains a baked oval lamp that stretches vertically;
        // mirror symmetric narrow end caps and let mui_skin draw ONE crisp circular LedRedOn jewel!
        sl = sr;
        dl = dr;
        sx[1] = m.x + sl;
        dx[1] = std::clamp(x0 + dl, x0, x3);
    }

    const RetroSpriteMetrics& symIdleM = muiRetroSpriteMetrics(RetroSpriteId::SymPlateIdle);

    // Draw outer 9-slice border frame strips (skipping stretched center face).
    for (int row = 0; row < 3; row++) {
        int sh = sy[row + 1] - sy[row];
        float dh = dy[row + 1] - dy[row];
        if (sh <= 0 || dh <= 0.25f) {
            continue;
        }
        for (int col = 0; col < 3; col++) {
            if (row == 1 && col == 1) {
                continue;
            }
            int sw = sx[col + 1] - sx[col];
            float dw = dx[col + 1] - dx[col];
            if (sw <= 0 || dw <= 0.25f) {
                continue;
            }
            // For PlateDanger top/bottom hazard chevron edges, tile cleanly along X so yellow/black stripes never stretch!
            if (isDanger && col == 1 && (row == 0 || row == 2)) {
                float stripW = static_cast<float>(sw) * (dh / static_cast<float>(sh));
                drawSeamlessTiledFill(tex, { sx[col], sy[row], sw, sh }, { dx[col], dy[row], dw, dh }, stripW, dh, tint);
            } else if (isDanger && row == 1 && col == 0) {
                // Clean beveled iron left rim without the baked oval lamp.
                SDL_Rect cleanLeft = { symIdleM.x, symIdleM.y + symIdleM.insetT, symIdleM.insetL, symIdleM.h - symIdleM.insetT - symIdleM.insetB };
                muiDrawTexturePart(tex, cleanLeft, { dx[col], dy[row], dw, dh }, mulTint(tint, 178, 160, 150));
            } else {
                muiDrawTexturePart(tex, { sx[col], sy[row], sw, sh }, { dx[col], dy[row], dw, dh }, tint);
            }
        }
    }

    // Fill center plate face with crisp 1:1 seamless rust metal + 3D top-catchlight / bottom-shadow shading!
    MuiRect face = { dx[1], dy[1], dx[2] - dx[1], dy[2] - dy[1] };
    if (face.w > 0.5f && face.h > 0.5f) {
        // Unique UV phase per button position prevents identical cloned rust spots on stacked buttons.
        float phaseX = dst.y * 1.73f + dst.x * 0.61f;
        float phaseY = dst.x * 1.31f + dst.y * 0.83f;
        MuiColor faceTint = isActive
            ? mulTint(tint, 255, 212, 128)
            : (isDanger ? mulTint(tint, 150, 124, 114) : mulTint(tint, 224, 218, 206));
        drawSeamlessTiledFill(tex, seamlessSrc, face, tileW * 0.88f, tileH * 0.88f, faceTint, phaseX, phaseY);

        // Tactile raised-bevel catchlight (top) and warm/dark underside shade (bottom).
        MuiColor topGlow = isActive ? muiRgb(0xFFE08C, 78) : muiRgb(0xE8DFC8, 34);
        MuiColor botShade = isActive ? muiRgb(0x362208, 76) : muiRgb(0x0B0907, 74);
        muiFillGradient(face, topGlow, topGlow, botShade, botShade);

        // Subtle dark etched inner border line along the raised plate edge.
        if (isActive) {
            muiStrokeRoundRect(face.inset(0.5f), 1.5f, std::max(1.0f, 1.0f * dpScale), muiRgb(0xF5CE63, 140));
        }
    }
    return true;
}

bool muiRetroDrawPipboyIcon(PipboyIconId id, const MuiRect& bounds, MuiColor tint)
{
    if (bounds.w <= 1.0f || bounds.h <= 1.0f) {
        return false;
    }
    SDL_Texture* tex = ensurePipboyAtlas();
    if (tex == nullptr) {
        return false;
    }
    const RetroIconCell& cell = muiRetroPipboyIconCell(id);
    MuiRect fit = muiFitRect(bounds, static_cast<float>(cell.w), static_cast<float>(cell.h));
    muiDrawTexturePart(tex, { cell.x, cell.y, cell.w, cell.h }, fit, tint);
    return true;
}

bool muiRetroDrawUiIcon(RetroUiIconId id, const MuiRect& bounds, MuiColor tint)
{
    if (bounds.w <= 1.0f || bounds.h <= 1.0f) {
        return false;
    }
    SDL_Texture* tex = ensureUiIconsAtlas();
    if (tex == nullptr) {
        return false;
    }
    const RetroIconCell& cell = muiRetroUiIconCell(id);
    MuiRect fit = muiFitRect(bounds, static_cast<float>(cell.w), static_cast<float>(cell.h));
    muiDrawTexturePart(tex, { cell.x, cell.y, cell.w, cell.h }, fit, tint);
    return true;
}

void muiRetroAtlasReset()
{
    for (AtlasCache* cache : { &gMainAtlas, &gPipboyAtlas, &gUiIconsAtlas }) {
        cache->attempted = false;
        cache->loaded = false;
        cache->width = 0;
        cache->height = 0;
        cache->rgba.clear();
        cache->version++;
    }
}
#else
bool muiRetroAtlasAvailable() { return false; }
bool muiRetroDrawSprite(RetroSpriteId, const MuiRect&, MuiColor) { return false; }
bool muiRetroDrawSpriteAspect(RetroSpriteId, const MuiRect&, MuiColor) { return false; }
bool muiRetroDrawNineSlice(RetroSpriteId, const MuiRect&, float, float, MuiColor) { return false; }
bool muiRetroDrawPipboyIcon(PipboyIconId, const MuiRect&, MuiColor) { return false; }
bool muiRetroDrawUiIcon(RetroUiIconId, const MuiRect&, MuiColor) { return false; }
void muiRetroAtlasReset() { }
#endif

} // namespace fallout
