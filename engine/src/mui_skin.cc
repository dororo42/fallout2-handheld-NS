#include "mui_skin.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "game_sound.h"
#include "mui_retro_atlas.h"
#include "settings.h"

namespace fallout {

namespace {

    constexpr MuiThemePalette kClassicModernPalette = {
        muiRgb(0x060A07), // screenBg
        muiRgb(0x0B120D, 240), // crtBg
        muiRgb(0x040805), // crtShadow
        muiRgb(0x0B120D, 240), // panelBg
        muiRgb(0x3C6E45), // bezelOuter
        muiRgb(0x1E4026), // bezelInner
        muiRgb(0x12301A), // divider
        muiRgb(0x5CFF5C), // phosphorPrimary
        muiRgb(0xCFFFD0), // phosphorBright
        muiRgb(0x74A874), // phosphorDim
        muiRgb(0x000000, 0), // scanlineTint
        muiRgb(0x3F9A4C), // selectedFill
        muiRgb(0x041006), // selectedFg
        muiRgb(0xFFE040), // focusBracket
        muiRgb(0xFFE040, 32), // focusWash
        muiRgb(0xFF8E72), // dangerBorder
        muiRgb(0x1B100E), // dangerFill
        muiRgb(0x47211D), // dangerPressedFill
        muiRgb(0xFF8E72), // dangerFg
        muiRgb(0xFFB000), // warningAccent
        muiRgb(0xBDF5B5), // textPrimary
        muiRgb(0x74A874), // textMuted
        muiRgb(0x18291A), // ledOff
    };

    // Authentic 1998 Fallout 2 / Pip-Boy 2000 heavy-rust weathered metal & warm phosphor CRT palette.
    constexpr MuiThemePalette kRetroAuthenticPalette = {
        muiRgb(0x090806), // screenBg
        muiRgb(0x070E08), // crtBg
        muiRgb(0x030604), // crtShadow
        muiRgb(0x363125), // panelBg (weathered olive-bronze iron)
        muiRgb(0x7D6E48), // bezelOuter (oxidized brass highlight)
        muiRgb(0x18150F), // bezelInner (recessed dark iron seam)
        muiRgb(0x211D15), // divider
        muiRgb(0x4CE856), // phosphorPrimary (warm P1 phosphor green)
        muiRgb(0xA6F7A0), // phosphorBright
        muiRgb(0x2D6D31), // phosphorDim
        muiRgb(0x000000, 34), // scanlineTint
        muiRgb(0x594620), // selectedFill (warm antique bronze glow)
        muiRgb(0xF5D25E), // selectedFg
        muiRgb(0xF5CE63), // focusBracket (amber-gold)
        muiRgb(0xF5CE63, 28), // focusWash
        muiRgb(0xE54238), // dangerBorder
        muiRgb(0x3B1714), // dangerFill
        muiRgb(0x541B16), // dangerPressedFill
        muiRgb(0xFFD0C4), // dangerFg
        muiRgb(0xE8B93A), // warningAccent (amber ochre)
        muiRgb(0xE4DCB8), // textPrimary (vintage parchment-ochre)
        muiRgb(0x9E926E), // textMuted (weathered brass)
        muiRgb(0x19231A), // ledOff
    };

    constexpr MuiColor kSteelMidLight = muiRgb(0x4F4935);
    constexpr MuiColor kSteelMidDark = muiRgb(0x252219);
    constexpr MuiColor kSteelRivetBody = muiRgb(0x635942);
    constexpr MuiColor kSteelRivetSpec = muiRgb(0x96896A);
    constexpr MuiColor kBrassPlateBg = muiRgb(0x1D1A12);

    std::vector<SDL_FPoint> chamferedOctagon(const MuiRect& rect, float chamfer)
    {
        float x = rect.x;
        float y = rect.y;
        float r = rect.right();
        float b = rect.bottom();
        return {
            { x + chamfer, y },
            { r - chamfer, y },
            { r, y + chamfer },
            { r, b - chamfer },
            { r - chamfer, b },
            { x + chamfer, b },
            { x, b - chamfer },
            { x, y + chamfer },
        };
    }

    void drawRivet(float cx, float cy, float radius)
    {
        muiFillCircle(cx, cy, radius * 1.15f, kSkinSteelDark);
        muiFillCircle(cx, cy, radius, kSteelRivetBody);
        muiFillCircle(cx - radius * 0.25f, cy - radius * 0.25f, radius * 0.35f, kSteelRivetSpec);
    }

    void drawLedBead(float cx, float cy, float radius, bool lit, bool red)
    {
        muiFillCircle(cx, cy, radius * 1.35f, kSkinSteelDark);
        muiFillCircle(cx, cy, radius * 1.05f, kSteelMidLight);
        MuiColor body = lit ? (red ? kSkinLedRed : kSkinCrtGreen) : kSkinLedOff;
        if (lit) {
            muiFillCircle(cx, cy, radius * 1.5f, body.withAlpha(62));
        }
        muiFillCircle(cx, cy, radius * 0.85f, body);
        muiFillCircle(cx - radius * 0.25f, cy - radius * 0.25f, radius * 0.28f,
            lit ? muiRgb(0xFFFFFF, 195) : muiRgb(0x6A7A6B, 90));
    }

    void drawHazardStripes(const MuiRect& rect, float dpScale)
    {
        muiPushClip(rect);
        muiFillRect(rect, kSkinSteelDark);

        float stripeW = std::max(6.0f * dpScale, 4.0f);
        float period = stripeW * 2.0f;
        float skew = rect.h;
        for (float x = rect.x - skew; x < rect.right() + period; x += period) {
            std::vector<SDL_FPoint> poly = {
                { x, rect.bottom() },
                { x + stripeW, rect.bottom() },
                { x + stripeW + skew, rect.y },
                { x + skew, rect.y },
            };
            muiFillConvex(poly, kSkinHazardYellow);
        }
        muiPopClip();
    }

    unsigned char sevenSegmentMask(char ch)
    {
        switch (ch) {
        case '0': return 0x3F;
        case '1': return 0x06;
        case '2': return 0x5B;
        case '3': return 0x4F;
        case '4': return 0x66;
        case '5': return 0x6D;
        case '6': return 0x7D;
        case '7': return 0x07;
        case '8': return 0x7F;
        case '9': return 0x6F;
        case '-': return 0x40;
        default: return 0x00;
        }
    }

    void drawSevenSegmentDigit(const MuiRect& box, float thickness, unsigned char mask, MuiColor litColor, MuiColor offColor, bool drawOff)
    {
        float t = std::max(thickness, 1.2f);
        float gap = std::max(t * 0.55f, 1.0f);
        float x0 = box.x;
        float x1 = box.right();
        float y0 = box.y;
        float ym = box.centerY();
        float y1 = box.bottom();

        struct Segment {
            int bit;
            float ax;
            float ay;
            float bx;
            float by;
        };

        const Segment segments[7] = {
            { 0, x0 + gap, y0 + t * 0.5f, x1 - gap, y0 + t * 0.5f },
            { 1, x1 - t * 0.5f, y0 + gap, x1 - t * 0.5f, ym - gap * 0.6f },
            { 2, x1 - t * 0.5f, ym + gap * 0.6f, x1 - t * 0.5f, y1 - gap },
            { 3, x0 + gap, y1 - t * 0.5f, x1 - gap, y1 - t * 0.5f },
            { 4, x0 + t * 0.5f, ym + gap * 0.6f, x0 + t * 0.5f, y1 - gap },
            { 5, x0 + t * 0.5f, y0 + gap, x0 + t * 0.5f, ym - gap * 0.6f },
            { 6, x0 + gap, ym, x1 - gap, ym },
        };

        for (const Segment& seg : segments) {
            bool on = (mask & (1u << seg.bit)) != 0;
            if (!on && !drawOff) {
                continue;
            }
            if (on) {
                muiDrawLine(seg.ax, seg.ay, seg.bx, seg.by, t * 1.45f, litColor.withAlpha(64));
                muiDrawLine(seg.ax, seg.ay, seg.bx, seg.by, t, litColor);
            } else {
                muiDrawLine(seg.ax, seg.ay, seg.bx, seg.by, t * 0.85f, offColor);
            }
        }
    }

    void drawHazardHeaderOnPanel(const MuiRect& rect, float s, const std::u32string& title)
    {
        if (rect.h < 24.0f * s || rect.w < 56.0f * s) {
            return;
        }
        float headerH = !title.empty() ? std::min(20.0f * s, rect.h * 0.35f) : std::min(9.0f * s, rect.h * 0.2f);
        float padX = std::clamp(18.0f * s, 8.0f, rect.w * 0.16f);
        MuiRect header = { rect.x + padX, rect.y + 3.0f * s, rect.w - padX * 2.0f, headerH };
        if (header.w <= 12.0f || header.h <= 4.0f) {
            return;
        }
        drawHazardStripes(header, s);
        muiFillRect({ header.x, header.bottom(), header.w, std::max(1.0f, 1.2f * s) }, kSkinSteelDark);

        if (!title.empty()) {
            float textSize = std::clamp(headerH * 0.62f, 9.0f * s, 14.0f * s);
            float maxPlateW = std::max(header.w - 16.0f * s, 20.0f);
            float fitSize = muiFitTextSize(title, maxPlateW - 14.0f * s, textSize, 8.0f * s);
            float plateW = std::clamp(muiTextWidth(title, fitSize) + 18.0f * s, 32.0f * s, maxPlateW);
            MuiRect plate = { header.centerX() - plateW * 0.5f, header.y + 1.0f * s, plateW, header.h - 2.0f * s };
            muiFillRect(plate, kBrassPlateBg);
            muiStrokeRoundRect(plate, 1.5f * s, std::max(1.0f, 1.2f * s), kSkinBronze);
            muiDrawTextAligned(title, plate, fitSize, kSkinAmber, MuiAlign::Center, MuiAlign::Center);
        }
    }

} // namespace

HandheldTheme muiCurrentTheme()
{
    // Legacy value 2 (retired PipBoyRetroGreen) maps cleanly onto RetroAuthentic (1).
    return settings.handheld.handheld_theme == 0
        ? HandheldTheme::ClassicModern
        : HandheldTheme::RetroAuthentic;
}

bool muiSkinIsRetroTheme()
{
    return muiCurrentTheme() != HandheldTheme::ClassicModern;
}

const MuiThemePalette& muiSkinPaletteFor(HandheldTheme theme)
{
    return theme == HandheldTheme::ClassicModern ? kClassicModernPalette : kRetroAuthenticPalette;
}

const MuiThemePalette& muiSkinPalette()
{
    return muiSkinPaletteFor(muiCurrentTheme());
}

void muiSkinDrawCastShadow(const MuiRect& rect, float dpScale, float elevation, float radiusDp)
{
    if (rect.w <= 1.0f || rect.h <= 1.0f || elevation <= 0.05f) {
        return;
    }
    float s = std::max(dpScale, 0.5f);
    float e = std::clamp(elevation, 0.15f, 2.4f);
    float r = std::max(radiusDp * s, 1.5f);

    // Layer 1: wide soft ambient shadow cast down-right from top-left 45-deg overhead bunker lamp.
    MuiRect ambient = {
        rect.x + 2.4f * e * s,
        rect.y + 3.4f * e * s,
        rect.w + 1.4f * e * s,
        rect.h + 1.4f * e * s,
    };
    muiFillRoundRect(ambient, r + 1.5f * s, muiRgb(0x030201, static_cast<Uint8>(std::clamp(58.0f * e, 24.0f, 92.0f))));

    // Layer 2: tight dark contact shadow directly underneath the raised steel edge.
    MuiRect contact = {
        rect.x + 1.1f * e * s,
        rect.y + 1.8f * e * s,
        rect.w + 0.3f * e * s,
        rect.h + 0.4f * e * s,
    };
    muiFillRoundRect(contact, r, muiRgb(0x020101, static_cast<Uint8>(std::clamp(132.0f * e, 55.0f, 175.0f))));
}

void muiSkinDrawRoundCastShadow(float cx, float cy, float radius, float dpScale, float elevation)
{
    if (radius <= 1.0f || elevation <= 0.05f) {
        return;
    }
    float s = std::max(dpScale, 0.5f);
    float e = std::clamp(elevation, 0.15f, 2.4f);
    muiFillCircle(cx + 2.4f * e * s, cy + 3.5f * e * s, radius + 1.4f * e * s, muiRgb(0x030201, static_cast<Uint8>(std::clamp(64.0f * e, 26.0f, 98.0f))));
    muiFillCircle(cx + 1.1f * e * s, cy + 1.8f * e * s, radius + 0.3f * e * s, muiRgb(0x020101, static_cast<Uint8>(std::clamp(142.0f * e, 58.0f, 185.0f))));
}

void muiSkinDrawSurfacePanel(const MuiRect& rect, float dpScale, MuiSurfaceVariant variant, bool withHeader, const std::u32string& title)
{
    if (rect.w <= 1.0f || rect.h <= 1.0f) {
        return;
    }

    if (muiCurrentTheme() == HandheldTheme::ClassicModern) {
        const MuiTheme& theme = muiTheme();
        float s = std::max(dpScale, 0.5f);
        float radius = theme.radius * s;
        MuiColor bg = (variant == MuiSurfaceVariant::RecessedCrt) ? kClassicModernPalette.crtBg : theme.panel;
        muiFillRoundRect(rect, radius, bg);
        muiStrokeRoundRect(rect, radius, std::max(1.0f, theme.borderWidth * s), theme.panelBorder);
        if (withHeader && !title.empty()) {
            float headerH = std::min(24.0f * s, rect.h * 0.25f);
            MuiRect header = { rect.x + 10.0f * s, rect.y + 4.0f * s, rect.w - 20.0f * s, headerH };
            float fit = muiFitTextSize(title, header.w, std::clamp(13.0f * s, 9.0f * s, 15.0f * s), 8.5f * s);
            muiDrawTextAligned(title, header, fit, theme.accent, MuiAlign::Start, MuiAlign::Center);
        }
        return;
    }

    if (variant == MuiSurfaceVariant::RecessedCrt) {
        muiSkinDrawCrtPanel(rect, dpScale, true);
    } else {
        muiSkinDrawMetalPanel(rect, dpScale, variant == MuiSurfaceVariant::Window, withHeader, title);
    }
}

void muiSkinDrawMetalPanel(const MuiRect& rect, float dpScale, bool withRivets, bool withHazardHeader, const std::u32string& title)
{
    if (rect.w <= 1.0f || rect.h <= 1.0f) {
        return;
    }

    float s = std::max(dpScale, 0.5f);

    // Cast authentic grounded shadow behind elevated riveted steel plates.
    muiSkinDrawCastShadow(rect, s, withRivets ? 1.15f : 0.75f, 3.5f);

    // Primary path: authentic image-generated heavy-rust Pip-Boy 2000 tiled 9-slice metal plate.
    float borderScale = withRivets ? 0.78f : 0.48f;
    if (muiRetroDrawNineSlice(RetroSpriteId::ChassisPanel, rect, s, borderScale)) {
        if (withHazardHeader) {
            drawHazardHeaderOnPanel(rect, s, title);
        }
        return;
    }

    // Procedural fallback when `retro_atlas.png` is absent (e.g. headless unit tests).
    float chamfer = std::clamp(4.5f * s, 2.5f, std::min(rect.w, rect.h) * 0.22f);
    float bevel = std::clamp(1.6f * s, 1.0f, 3.5f);

    std::vector<SDL_FPoint> outer = chamferedOctagon(rect, chamfer);
    muiFillConvex(outer, kSkinSteelBg);

    MuiRect innerFill = rect.inset(bevel);
    if (innerFill.w > 2.0f && innerFill.h > 2.0f) {
        muiFillGradient(innerFill, kSteelMidLight.withAlpha(90), kSkinSteelBg.withAlpha(40), kSteelMidDark.withAlpha(110), kSkinSteelBg.withAlpha(40));
    }

    muiDrawLine(outer[7].x, outer[7].y, outer[0].x, outer[0].y, bevel, kSkinSteelLight);
    muiDrawLine(outer[0].x, outer[0].y, outer[1].x, outer[1].y, bevel, kSkinSteelLight);
    muiDrawLine(outer[6].x, outer[6].y, outer[7].x, outer[7].y, bevel, kSkinSteelLight);
    muiDrawLine(outer[1].x, outer[1].y, outer[2].x, outer[2].y, bevel, kSteelMidLight);
    muiDrawLine(outer[5].x, outer[5].y, outer[6].x, outer[6].y, bevel, kSteelMidDark);
    muiDrawLine(outer[2].x, outer[2].y, outer[3].x, outer[3].y, bevel, kSkinSteelDark);
    muiDrawLine(outer[3].x, outer[3].y, outer[4].x, outer[4].y, bevel, kSkinSteelDark);
    muiDrawLine(outer[4].x, outer[4].y, outer[5].x, outer[5].y, bevel, kSkinSteelDark);

    MuiRect seamRect = rect.inset(bevel * 1.8f);
    if (seamRect.w > chamfer * 2.0f && seamRect.h > chamfer * 2.0f) {
        std::vector<SDL_FPoint> seam = chamferedOctagon(seamRect, std::max(chamfer - bevel, 1.5f));
        muiDrawPolyline(seam, std::max(1.0f, 1.0f * s), kSkinSteelDark.withAlpha(165), true);
    }

    if (withHazardHeader) {
        drawHazardHeaderOnPanel(rect, s, title);
    }

    if (withRivets && rect.w >= 26.0f * s && rect.h >= 26.0f * s) {
        float rivetRadius = std::clamp(2.2f * s, 1.5f, 3.6f);
        float offset = chamfer + rivetRadius + 1.5f * s;
        if (rect.w > offset * 2.6f && rect.h > offset * 2.6f) {
            drawRivet(rect.x + offset, rect.y + offset, rivetRadius);
            drawRivet(rect.right() - offset, rect.y + offset, rivetRadius);
            drawRivet(rect.x + offset, rect.bottom() - offset, rivetRadius);
            drawRivet(rect.right() - offset, rect.bottom() - offset, rivetRadius);
        }
    }
}

void muiSkinDrawCrtPanel(const MuiRect& rect, float dpScale, bool scanlines)
{
    if (rect.w <= 2.0f || rect.h <= 2.0f) {
        return;
    }

    const MuiThemePalette& pal = muiSkinPalette();
    float s = std::max(dpScale, 0.5f);

    // Primary path: authentic Pip-Boy 2000 heavy-rust curved CRT monitor bezel & glass well.
    float borderScale = (std::min(rect.w, rect.h) < 70.0f * s) ? 0.42f : 0.68f;
    if (muiRetroDrawNineSlice(RetroSpriteId::CrtWell, rect, s, borderScale)) {
        if (scanlines && rect.h >= 16.0f * s && pal.scanlineTint.a > 0) {
            float pad = std::clamp(8.0f * s * borderScale, 2.0f, std::min(rect.w, rect.h) * 0.22f);
            MuiRect screen = rect.inset(pad);
            if (screen.w > 4.0f && screen.h > 6.0f) {
                muiPushClip(screen);
                float step = std::max(3.0f, std::round(3.0f * s));
                float lineH = std::max(1.0f, std::round(1.0f * s));
                muiDrawScanlines(screen, step, lineH, pal.scanlineTint);
                muiPopClip();
            }
        }
        return;
    }

    // Procedural fallback.
    float bevel = std::clamp(1.5f * s, 1.0f, 3.0f);
    float radius = std::clamp(2.5f * s, 1.5f, 4.0f);
    muiFillRoundRect(rect, radius, pal.crtShadow);
    muiDrawLine(rect.x + radius, rect.bottom(), rect.right() - radius, rect.bottom(), bevel, kSkinSteelLight.withAlpha(135));
    muiDrawLine(rect.right(), rect.y + radius, rect.right(), rect.bottom() - radius, bevel, kSkinSteelLight.withAlpha(110));

    MuiRect screen = rect.inset(bevel);
    if (screen.w <= 1.0f || screen.h <= 1.0f) {
        return;
    }

    muiFillRect(screen, pal.crtBg);
    muiFillGradient(screen, muiRgb(0x0D1B0F, 140), muiRgb(0x09140A, 110), muiRgb(0x030704, 150), muiRgb(0x050C06, 130));
    float shadowEdge = std::clamp(2.5f * s, 1.5f, 4.0f);
    muiFillRect({ screen.x, screen.y, screen.w, shadowEdge }, pal.crtShadow.withAlpha(215));
    muiFillRect({ screen.x, screen.y, shadowEdge, screen.h }, pal.crtShadow.withAlpha(215));
    muiStrokeRoundRect(screen, std::max(radius - 0.5f, 1.0f), std::max(1.0f, 1.0f * s), muiRgb(0x234726, 145));

    if (scanlines && screen.h >= 8.0f && pal.scanlineTint.a > 0) {
        muiPushClip(screen);
        float step = std::max(3.0f, std::round(3.0f * s));
        float lineH = std::max(1.0f, std::round(1.0f * s));
        muiDrawScanlines(screen, step, lineH, pal.scanlineTint);
        muiPopClip();
    }
}

void muiSkinDrawRedButton(const MuiRect& rect, float dpScale, const std::u32string& label, float textSize, bool pressed, bool primaryBig, bool focused)
{
    if (rect.w <= 1.0f || rect.h <= 1.0f) {
        return;
    }

    float s = std::max(dpScale, 0.5f);
    float sink = pressed ? 1.2f * s : 0.0f;
    MuiRect box = { rect.x, rect.y + sink, rect.w, std::max(rect.h - sink * 0.4f, 1.0f) };
    MuiColor pressTint = pressed ? MuiColor { 222, 198, 192, 255 } : MuiColor { 255, 255, 255, 255 };

    if (primaryBig) {
        muiSkinDrawCastShadow(box, s, pressed ? 0.30f : 0.95f, 3.0f);
        // Chunky bolted heavy ruby-red Bakelite action bar matching SymPlateIdle's exact visual border weight & typography.
        if (!muiRetroDrawNineSlice(RetroSpriteId::RedRectAction, box, s, 0.52f, pressTint)) {
            muiFillRoundRect(rect, 3.0f * s, kSkinSteelDark);
            MuiRect cap = box.inset(1.5f * s);
            MuiColor topCol = pressed ? muiRgb(0x9A2018) : muiRgb(0xDB382C);
            MuiColor botCol = pressed ? muiRgb(0x69130D) : muiRgb(0x961D15);
            muiFillGradient(cap, topCol, topCol, botCol, botCol);
        }

        if (!label.empty()) {
            float padX = std::clamp(7.0f * s, 4.0f, box.w * 0.10f);
            MuiRect inner = { box.x + padX, box.y + 1.0f * s, std::max(box.w - padX * 2.0f, 8.0f), std::max(box.h - 2.0f * s, 6.0f) };
            float targetSz = textSize > 0.0f ? textSize : kUiFontSubBtnDp * s;
            float fit = muiFitTextSize(label, inner.w, targetSz, 8.5f * s);
            MuiColor textColor = pressed ? muiRgb(0xFFE0C8) : muiRgb(0xFFF6E6);
            muiPushClip(inner);
            muiDrawTextAligned(label, { inner.x + s * 0.7f, inner.y + s * 0.9f, inner.w, inner.h }, fit, muiRgb(0x280604, 230), MuiAlign::Center, MuiAlign::Center);
            muiDrawTextAligned(label, inner, fit, textColor, MuiAlign::Center, MuiAlign::Center);
            muiPopClip();
        }
    } else if (rect.w > rect.h * 1.45f && !label.empty()) {
        // Classic Fallout 2 rusted iron nameplate with raised 3D cast shadow and glossy round ruby-red Bakelite dome cleanly inset inside the plate.
        muiSkinDrawCastShadow(box, s, pressed ? 0.35f : 1.45f, 3.5f);
        muiSkinDrawMetalPanel(box, s, false, false);
        // Subtle top-left metallic rim highlight + bottom-right bevel crease for crisp 3D relief.
        muiDrawLine(box.x + 2.0f * s, box.y + 1.5f * s, box.right() - 2.0f * s, box.y + 1.5f * s, std::max(1.0f, 1.0f * s), kSkinSteelLight.withAlpha(pressed ? 85 : 155));
        muiDrawLine(box.x + 2.0f * s, box.bottom() - 1.5f * s, box.right() - 2.0f * s, box.bottom() - 1.5f * s, std::max(1.0f, 1.3f * s), kSkinSteelDark.withAlpha(220));
        muiDrawLine(box.right() - 1.5f * s, box.y + 2.0f * s, box.right() - 1.5f * s, box.bottom() - 2.0f * s, std::max(1.0f, 1.3f * s), kSkinSteelDark.withAlpha(210));

        float domeSize = std::clamp(box.h * 0.54f, 13.0f * s, 24.0f * s);
        MuiRect domeRect = { box.x + 11.0f * s, box.centerY() - domeSize * 0.5f, domeSize, domeSize };
        muiSkinDrawRoundCastShadow(domeRect.centerX(), domeRect.centerY(), domeSize * 0.46f, s, pressed ? 0.25f : 0.85f);
        RetroSpriteId domeId = (pressed || focused) ? RetroSpriteId::RedRoundDown : RetroSpriteId::RedRoundUp;
        if (!muiRetroDrawSprite(domeId, domeRect)) {
            drawLedBead(domeRect.centerX(), domeRect.centerY(), domeSize * 0.36f, true, true);
        }

        MuiRect textRect = { domeRect.right() + 5.0f * s, box.y, std::max(box.right() - (domeRect.right() + 14.0f * s), 8.0f), box.h };
        float fit = muiFitTextSize(label, textRect.w, textSize > 0.0f ? textSize : kUiFontSubBtnDp * s, 8.5f * s);
        MuiColor textColor = pressed ? kSkinAmber : muiRgb(0xE8DEC0);
        muiPushClip(textRect);
        muiDrawTextAligned(label, { textRect.x + s * 0.6f, textRect.y + s * 0.8f, textRect.w, textRect.h }, fit, muiRgb(0x100D08, 220), MuiAlign::Center, MuiAlign::Center);
        muiDrawTextAligned(label, textRect, fit, textColor, MuiAlign::Center, MuiAlign::Center);
        muiPopClip();
    } else {
        // Pure round Fallout 2 ruby-red Bakelite dome pushbutton.
        float size = std::min(box.w, box.h);
        MuiRect circleBox = { box.centerX() - size * 0.5f, box.centerY() - size * 0.5f, size, size };
        muiSkinDrawRoundCastShadow(circleBox.centerX(), circleBox.centerY(), size * 0.46f, s, pressed ? 0.30f : 1.0f);
        RetroSpriteId domeId = pressed ? RetroSpriteId::RedRoundDown : RetroSpriteId::RedRoundUp;
        if (!muiRetroDrawSprite(domeId, circleBox)) {
            float radius = size * 0.5f;
            muiFillCircle(circleBox.centerX(), circleBox.centerY(), radius, kSkinSteelDark);
            muiFillCircle(circleBox.centerX(), circleBox.centerY(), std::max(radius - 2.5f * s, 2.0f), pressed ? muiRgb(0xB8241C) : kSkinLedRed);
        }

        if (!label.empty()) {
            float fit = muiFitTextSize(label, size * 0.72f, textSize > 0.0f ? textSize : 11.5f * s, 8.0f * s);
            muiPushClip(circleBox);
            muiDrawTextAligned(label, { circleBox.x + s * 0.6f, circleBox.y + s * 0.8f, circleBox.w, circleBox.h }, fit, muiRgb(0x3A0906, 210), MuiAlign::Center, MuiAlign::Center);
            muiDrawTextAligned(label, circleBox, fit, muiRgb(0xFFF6EC), MuiAlign::Center, MuiAlign::Center);
            muiPopClip();
        }
    }

    if (focused) {
        muiSkinDrawFocusBrackets(rect, s, SDL_GetTicks());
    }
}

void muiSkinDrawIndustrialButton(const MuiRect& rect, float dpScale, const std::u32string& label, float textSize, MuiButtonStyle style, bool pressed, bool focused)
{
    if (rect.w <= 1.0f || rect.h <= 1.0f) {
        return;
    }

    const MuiThemePalette& pal = muiSkinPalette();
    float s = std::max(dpScale, 0.5f);
    float sink = pressed ? 1.1f * s : 0.0f;
    MuiRect box = { rect.x, rect.y + sink, rect.w, std::max(rect.h - sink * 0.4f, 1.0f) };

    // Grounded 3D drop shadow so raised iron buttons visibly protrude from the chassis.
    muiSkinDrawCastShadow(box, s, pressed ? 0.28f : 0.95f, 3.0f);

    const bool isWidePlate = (box.w > box.h * 1.38f);
    const bool isDangerWide = isWidePlate && (style == MuiButtonStyle::Danger);
    MuiColor textColor = pal.textPrimary;
    RetroSpriteId spriteId = RetroSpriteId::SymPlateIdle;

    if (isWidePlate) {
        switch (style) {
        case MuiButtonStyle::Primary:
            spriteId = RetroSpriteId::SymPlateActive;
            textColor = kSkinFocusGold;
            break;
        case MuiButtonStyle::AccentBorder:
            spriteId = RetroSpriteId::SymPlateActive;
            textColor = kSkinCrtGreenBright;
            break;
        case MuiButtonStyle::Danger:
            spriteId = RetroSpriteId::PlateDanger;
            textColor = pal.dangerFg;
            break;
        case MuiButtonStyle::Normal:
        default:
            spriteId = (pressed || focused) ? RetroSpriteId::SymPlateActive : RetroSpriteId::SymPlateIdle;
            textColor = (pressed || focused) ? kSkinAmber : pal.textPrimary;
            break;
        }
    } else {
        bool activeTile = pressed || focused || style == MuiButtonStyle::Primary || style == MuiButtonStyle::AccentBorder;
        spriteId = activeTile ? RetroSpriteId::SlotActive : RetroSpriteId::SlotIdle;
        if (style == MuiButtonStyle::Danger) {
            textColor = pal.dangerFg;
        } else if (style == MuiButtonStyle::Primary) {
            textColor = kSkinFocusGold;
        } else if (style == MuiButtonStyle::AccentBorder) {
            textColor = kSkinCrtGreenBright;
        } else {
            textColor = activeTile ? kSkinAmber : pal.textPrimary;
        }
    }

    MuiColor tint = pressed ? MuiColor { 222, 212, 198, 255 } : MuiColor { 255, 255, 255, 255 };
    if (!isWidePlate && style == MuiButtonStyle::Danger) {
        tint = { 255, 190, 180, 255 };
    }

    float borderScale = isWidePlate ? 0.56f : 0.52f;
    bool drawn = muiRetroDrawNineSlice(spriteId, box, s, borderScale, tint);

    if (!drawn) {
        MuiColor topFill = pressed ? kSteelMidDark : muiRgb(0x454133);
        MuiColor botFill = pressed ? kSkinSteelDark : muiRgb(0x2D2A20);
        MuiColor hiBevel = pressed ? kSkinSteelDark : kSkinSteelLight;
        MuiColor loBevel = pressed ? kSteelMidLight : kSkinSteelDark;
        if (style == MuiButtonStyle::Primary) {
            topFill = muiRgb(0x5B4C20);
            botFill = muiRgb(0x3B3011);
            hiBevel = kSkinBronze;
        } else if (style == MuiButtonStyle::Danger) {
            topFill = muiRgb(0x3B1815);
            botFill = muiRgb(0x240D0B);
            hiBevel = kSkinDangerRed;
        }
        float chamfer = std::clamp(3.0f * s, 1.5f, std::min(box.w, box.h) * 0.18f);
        std::vector<SDL_FPoint> poly = chamferedOctagon(box, chamfer);
        muiFillConvex(poly, topFill);
        MuiRect grad = box.inset(1.5f * s);
        if (grad.w > 2.0f && grad.h > 2.0f) {
            muiFillGradient(grad, topFill, topFill, botFill, botFill);
        }
        float bevel = std::clamp(1.4f * s, 1.0f, 2.5f);
        muiDrawLine(poly[7].x, poly[7].y, poly[0].x, poly[0].y, bevel, hiBevel);
        muiDrawLine(poly[0].x, poly[0].y, poly[1].x, poly[1].y, bevel, hiBevel);
        muiDrawLine(poly[2].x, poly[2].y, poly[3].x, poly[3].y, bevel, loBevel);
        muiDrawLine(poly[3].x, poly[3].y, poly[4].x, poly[4].y, bevel, loBevel);
        muiDrawLine(poly[4].x, poly[4].y, poly[5].x, poly[5].y, bevel, loBevel);
    }

    if (!label.empty()) {
        // Symmetrical plates center text dead-on horizontally & vertically; Danger plate leaves clearance for its single left jewel pilot lamp.
        float padX = isDangerWide ? std::clamp(box.h * 0.56f, 22.0f * s, 30.0f * s) : std::clamp(7.0f * s, 4.0f, box.w * 0.10f);
        float rightPad = isDangerWide ? std::clamp(12.0f * s, 8.0f, box.w * 0.10f) : padX;
        MuiRect textRect = { box.x + padX, box.y + 1.0f * s, std::max(box.w - padX - rightPad, 8.0f), std::max(box.h - 2.0f * s, 6.0f) };
        float targetSz = textSize > 0.0f ? textSize : kUiFontSubBtnDp * s;
        float fit = muiFitTextSize(label, textRect.w, targetSz, 8.5f * s);
        muiPushClip(textRect);
        muiDrawTextAligned(label, { textRect.x + s * 0.7f, textRect.y + s * 0.9f, textRect.w, textRect.h }, fit, muiRgb(0x0E0B07, 230), MuiAlign::Center, MuiAlign::Center);
        muiDrawTextAligned(label, textRect, fit, textColor, MuiAlign::Center, MuiAlign::Center);
        muiPopClip();
    }

    // Single photorealistic circular jewel pilot-lamp over Danger wide plates.
    if (isDangerWide && drawn) {
        float ledSz = std::clamp(box.h * 0.44f, 13.0f * s, 18.0f * s);
        MuiRect ledBox = { box.x + 8.5f * s, box.centerY() - ledSz * 0.5f, ledSz, ledSz };
        muiRetroDrawUiIcon(RetroUiIconId::LedRedOn, ledBox);
    }

    if (focused) {
        muiSkinDrawFocusBrackets(rect, s, SDL_GetTicks());
    }
}

void muiSkinDrawToggleSwitch(const MuiRect& rect, float dpScale, bool on, bool pressed)
{
    if (rect.w <= 2.0f || rect.h <= 2.0f) {
        return;
    }

    float s = std::max(dpScale, 0.5f);
    float radius = std::clamp(3.0f * s, 1.5f, rect.h * 0.35f);

    if (!muiRetroDrawNineSlice(RetroSpriteId::LedTrough, rect, s, 0.40f)) {
        muiFillRoundRect(rect, radius, kSkinSteelDark);
        muiStrokeRoundRect(rect, radius, std::max(1.0f, 1.2f * s), kSkinSteelLight);
    }

    MuiRect track = rect.inset(3.0f * s);
    if (track.w <= 4.0f || track.h <= 4.0f) {
        return;
    }

    float ledR = std::clamp(track.h * 0.19f, 2.0f * s, 4.2f * s);
    drawLedBead(on ? track.x + track.w * 0.22f : track.right() - track.w * 0.22f, track.centerY(), ledR, on, !on);

    float leverW = std::max(track.w * 0.46f, track.h * 0.8f);
    float leverX = on ? track.right() - leverW : track.x;
    MuiRect lever = { leverX, track.y + (pressed ? 0.5f * s : 0.0f), leverW, track.h };
    if (!muiRetroDrawNineSlice(on ? RetroSpriteId::SlotActive : RetroSpriteId::SlotIdle, lever, s, 0.32f)) {
        muiFillRoundRect(lever, std::max(radius - 1.5f * s, 1.0f), pressed ? kSteelMidDark : kSkinSteelBg);
        muiStrokeRoundRect(lever, std::max(radius - 1.5f * s, 1.0f), std::max(1.0f, 1.0f * s), on ? kSkinBronze : kSkinSteelLight);
    }

    float ridgeX = lever.centerX();
    float ridgeSpan = lever.h * 0.26f;
    for (int offset = -1; offset <= 1; offset++) {
        float rx = ridgeX + offset * std::max(2.0f, 2.4f * s);
        muiDrawLine(rx, lever.centerY() - ridgeSpan, rx, lever.centerY() + ridgeSpan, std::max(1.0f, 1.0f * s), kSkinSteelDark);
    }
}

void muiSkinDrawLedHousing(const MuiRect& rect, float dpScale)
{
    if (rect.w <= 2.0f || rect.h <= 2.0f) {
        return;
    }
    const MuiThemePalette& pal = muiSkinPalette();
    float s = std::max(dpScale, 0.5f);
    if (!muiRetroDrawNineSlice(RetroSpriteId::LedTrough, rect, s, 0.52f)) {
        muiFillRect(rect, pal.crtShadow);
        muiStrokeRoundRect(rect, 1.5f * s, std::max(1.0f, 1.0f * s), pal.bezelInner);
    }
}

void muiSkinDrawLedNumber(const MuiRect& rect, float dpScale, const std::string& text, bool red)
{
    if (rect.w <= 2.0f || rect.h <= 2.0f) {
        return;
    }

    const MuiThemePalette& pal = muiSkinPalette();
    float s = std::max(dpScale, 0.5f);
    bool hasAtlas = muiRetroDrawNineSlice(RetroSpriteId::LedTrough, rect, s, 0.48f);
    if (!hasAtlas) {
        muiFillRect(rect, pal.crtShadow);
        muiStrokeRoundRect(rect, 1.5f * s, std::max(1.0f, 1.0f * s), pal.bezelInner);
    }

    if (text.empty()) {
        return;
    }

    float padX = hasAtlas ? std::clamp(rect.w * 0.11f, 3.0f * s, 9.0f * s) : std::clamp(2.5f * s, 1.5f, rect.w * 0.15f);
    float padY = hasAtlas ? std::clamp(rect.h * 0.22f, 2.5f * s, 7.0f * s) : std::clamp(2.0f * s, 1.0f, rect.h * 0.18f);
    MuiRect inner = rect.inset(padX, padY);
    if (inner.w <= 2.0f || inner.h <= 2.0f) {
        return;
    }

    MuiColor litColor = red ? pal.dangerBorder : pal.phosphorPrimary;
    MuiColor offColor = red ? muiRgb(0x2D110F) : pal.ledOff;

    // Fixed-aspect 7-segment proportions so 1-digit values (like AC "5") match 3-digit HP height cleanly.
    float digitH = std::min(inner.h, 17.5f * s);
    float digitY = inner.centerY() - digitH * 0.5f;
    float digitW = std::min(digitH * 0.52f, inner.w / std::max(static_cast<float>(text.size()), 1.0f) * 0.76f);
    float charGap = std::max(1.5f, digitW * 0.25f);
    float thickness = std::clamp(digitH * 0.115f, 1.3f, 2.6f * s);

    float totalW = 0.0f;
    for (size_t i = 0; i < text.size(); i++) {
        if (i > 0) {
            totalW += charGap;
        }
        char ch = text[i];
        totalW += (ch == '.' || ch == ':') ? digitW * 0.35f : digitW;
    }

    float cursorX = inner.x + std::max((inner.w - totalW) * 0.5f, 0.0f);
    for (size_t i = 0; i < text.size(); i++) {
        char ch = text[i];
        float w = (ch == '.' || ch == ':') ? digitW * 0.35f : digitW;
        MuiRect cell = { cursorX, digitY, w, digitH };

        if (ch >= '0' && ch <= '9') {
            drawSevenSegmentDigit(cell, thickness, sevenSegmentMask(ch), litColor, offColor, true);
        } else if (ch == '-') {
            drawSevenSegmentDigit(cell, thickness, 0x40, litColor, offColor, false);
        } else if (ch == '+') {
            drawSevenSegmentDigit(cell, thickness, 0x40, litColor, offColor, false);
            muiDrawLine(cell.centerX(), cell.y + cell.h * 0.22f, cell.centerX(), cell.bottom() - cell.h * 0.22f, thickness, litColor);
        } else if (ch == '/') {
            muiDrawLine(cell.x + w * 0.15f, cell.bottom() - thickness, cell.right() - w * 0.15f, cell.y + thickness, thickness, litColor);
        } else if (ch == ':') {
            muiFillCircle(cell.centerX(), cell.y + cell.h * 0.33f, thickness * 0.65f, litColor);
            muiFillCircle(cell.centerX(), cell.y + cell.h * 0.67f, thickness * 0.65f, litColor);
        } else if (ch == '.') {
            muiFillCircle(cell.centerX(), cell.bottom() - thickness, thickness * 0.65f, litColor);
        }

        cursorX += w + charGap;
    }
}

void muiSkinDrawFocusBrackets(const MuiRect& rect, float dpScale, unsigned int nowMs)
{
    if (rect.w <= 1.0f || rect.h <= 1.0f) {
        return;
    }

    const MuiThemePalette& pal = muiSkinPalette();
    float s = std::max(dpScale, 0.5f);
    float pulse = 0.5f + 0.5f * std::sin(static_cast<float>(nowMs) * 0.0055f);

    Uint8 bgAlpha = static_cast<Uint8>(24 + pulse * 20);
    muiFillRect(rect, pal.focusBracket.withAlpha(bgAlpha));

    float expand = (0.5f + pulse * 1.2f) * s;
    MuiRect box = rect.inset(-expand);
    float arm = std::clamp(std::min(box.w, box.h) * 0.26f, 5.0f * s, 14.0f * s);
    float thickness = std::clamp(2.2f * s, 1.5f, 4.0f);
    MuiColor bracketColor = pal.focusBracket.withAlpha(static_cast<Uint8>(215 + pulse * 40));

    muiDrawLine(box.x, box.y + arm, box.x, box.y, thickness, bracketColor);
    muiDrawLine(box.x, box.y, box.x + arm, box.y, thickness, bracketColor);
    muiDrawLine(box.right() - arm, box.y, box.right(), box.y, thickness, bracketColor);
    muiDrawLine(box.right(), box.y, box.right(), box.y + arm, thickness, bracketColor);
    muiDrawLine(box.right(), box.bottom() - arm, box.right(), box.bottom(), thickness, bracketColor);
    muiDrawLine(box.right(), box.bottom(), box.right() - arm, box.bottom(), thickness, bracketColor);
    muiDrawLine(box.x + arm, box.bottom(), box.x, box.bottom(), thickness, bracketColor);
    muiDrawLine(box.x, box.bottom(), box.x, box.bottom() - arm, thickness, bracketColor);
}

void muiSkinDrawSlot(const MuiRect& rect, float dpScale, bool active, bool pressed)
{
    if (rect.w <= 2.0f || rect.h <= 2.0f) {
        return;
    }
    float s = std::max(dpScale, 0.5f);
    RetroSpriteId id = active ? RetroSpriteId::SlotActive : RetroSpriteId::SlotIdle;
    MuiColor tint = pressed ? MuiColor { 222, 212, 198, 255 } : MuiColor { 255, 255, 255, 255 };
    if (!muiRetroDrawNineSlice(id, rect, s, 0.56f, tint)) {
        const MuiThemePalette& pal = muiSkinPalette();
        muiFillRoundRect(rect, 3.0f * s, pal.crtBg);
        muiStrokeRoundRect(rect, 3.0f * s, std::max(1.0f, 1.4f * s), active ? pal.warningAccent : pal.bezelOuter);
    }
}

void muiSkinDrawTooltipFrame(const MuiRect& rect, float dpScale)
{
    if (rect.w <= 2.0f || rect.h <= 2.0f) {
        return;
    }
    float s = std::max(dpScale, 0.5f);
    muiSkinDrawCastShadow(rect, s, 1.35f, 4.0f);
    if (muiRetroDrawNineSlice(RetroSpriteId::TooltipFrame, rect, s, 0.58f)) {
        MuiRect inner = rect.inset(5.0f * s);
        if (inner.w > 4.0f && inner.h > 6.0f) {
            muiPushClip(inner);
            muiDrawScanlines(inner, std::max(3.0f, std::round(3.0f * s)), std::max(1.0f, std::round(1.0f * s)), muiRgb(0x000000, 28));
            muiPopClip();
        }
        return;
    }
    const MuiThemePalette& pal = muiSkinPalette();
    muiFillRoundRect(rect, 4.0f * s, pal.crtBg.withAlpha(242));
    muiStrokeRoundRect(rect, 4.0f * s, std::max(1.0f, 1.4f * s), pal.warningAccent);
}

void muiSkinDrawApBar(const MuiRect& rect, float dpScale, int currentAp, int maxAp)
{
    if (rect.w <= 4.0f || rect.h <= 4.0f) {
        return;
    }
    float s = std::max(dpScale, 0.5f);
    const RetroSpriteMetrics& m = muiRetroSpriteMetrics(RetroSpriteId::ApBarStrip);
    // Fit ApBarStrip strictly at its native 256:48 aspect ratio so circular sockets NEVER distort into ovals!
    MuiRect stripRect = muiFitRect(rect, static_cast<float>(m.w), static_cast<float>(m.h));
    bool hasAtlas = false;
    if (stripRect.w > 4.0f && stripRect.h > 4.0f) {
        if (stripRect.w + 4.0f * s < rect.w) {
            // Subtle recessed steel mounting trough behind the fitted strip when outer slot is wider.
            muiFillRoundRect(rect, 2.5f * s, kSkinSteelDark.withAlpha(190));
            muiStrokeRoundRect(rect, 2.5f * s, std::max(1.0f, 1.0f * s), kSkinSteelLight.withAlpha(110));
        }
        hasAtlas = muiRetroDrawSprite(RetroSpriteId::ApBarStrip, stripRect);
    }
    if (!hasAtlas) {
        stripRect = rect;
        muiFillRoundRect(stripRect, 2.5f * s, kSkinSteelDark);
        muiStrokeRoundRect(stripRect, 2.5f * s, std::max(1.0f, 1.0f * s), kSkinSteelLight);
    }

    int bulbs = 10;
    int lit = std::clamp(currentAp, 0, bulbs);
    int cap = std::clamp(maxAp > 0 ? maxAp : bulbs, 1, bulbs);
    // Align bulbs dead-center inside the 10 physical circular sockets of the aspect-fitted ApBarStrip.
    float spanX0 = stripRect.x + stripRect.w * 0.095f;
    float spanX1 = stripRect.x + stripRect.w * 0.905f;
    float step = (spanX1 - spanX0) / static_cast<float>(bulbs - 1);
    float cy = stripRect.centerY();
    float r = std::clamp(std::min(step * 0.34f, stripRect.h * 0.29f), 2.2f, 7.5f * s);

    MuiColor litCol = (lit <= 2 && lit > 0) ? kSkinAmber : kSkinCrtGreen;
    for (int i = 0; i < bulbs; i++) {
        float cx = spanX0 + step * static_cast<float>(i);
        if (i < lit) {
            muiFillCircle(cx, cy, r * 1.48f, litCol.withAlpha(78));
            muiFillCircle(cx, cy, r, litCol);
            muiFillCircle(cx - r * 0.26f, cy - r * 0.26f, r * 0.34f, muiRgb(0xEAFFEA, 230));
        } else if (i < cap) {
            muiFillCircle(cx, cy, r * 0.68f, muiRgb(0x182A1B, 185));
        }
    }
}

void muiSkinDrawDrawerHandle(const MuiRect& rect, float dpScale, bool open, bool pressed)
{
    if (rect.w <= 2.0f || rect.h <= 2.0f) {
        return;
    }
    float s = std::max(dpScale, 0.5f);
    muiSkinDrawCastShadow(rect, s, pressed ? 0.35f : 0.9f, 3.0f);
    MuiColor tint = pressed ? MuiColor { 225, 215, 200, 255 } : (open ? MuiColor { 255, 240, 210, 255 } : MuiColor { 245, 242, 236, 255 });
    if (!muiRetroDrawNineSlice(RetroSpriteId::DrawerHandle, rect, s, 0.62f, tint)) {
        muiSkinDrawMetalPanel(rect, s, false, false);
        muiDrawLine(rect.centerX(), rect.y + rect.h * 0.25f, rect.centerX(), rect.bottom() - rect.h * 0.25f, 2.0f * s, kSkinBronze);
    }
}

void muiSkinDrawFoldLatch(const MuiRect& rect, float dpScale, bool expanded, bool ledLit, bool pressed)
{
    if (rect.w <= 2.0f || rect.h <= 2.0f) {
        return;
    }
    float s = std::max(dpScale, 0.5f);
    muiSkinDrawCastShadow(rect, s, pressed ? 0.3f : 0.8f, 2.5f);
    MuiColor tint = pressed ? MuiColor { 220, 210, 195, 255 } : MuiColor { 255, 255, 255, 255 };
    if (!muiRetroDrawNineSlice(RetroSpriteId::FoldLatch, rect, s, 0.52f, tint)) {
        muiSkinDrawMetalPanel(rect, s, false, false);
    }
    if (ledLit || expanded) {
        float r = std::clamp(rect.h * 0.14f, 2.0f, 4.0f * s);
        float cx = rect.x + std::clamp(rect.w * 0.22f, 8.0f * s, 16.0f * s);
        MuiColor glow = expanded ? kSkinAmber : kSkinCrtGreen;
        muiFillCircle(cx, rect.centerY(), r * 1.6f, glow.withAlpha(80));
        muiFillCircle(cx, rect.centerY(), r, glow);
    }
}

void muiSkinDrawVaultDial(const MuiRect& bounds)
{
    muiRetroDrawSpriteAspect(RetroSpriteId::VaultDial, bounds);
}

void muiSkinDrawSpeakerVent(const MuiRect& bounds)
{
    muiRetroDrawSpriteAspect(RetroSpriteId::SpeakerVent, bounds);
}

void muiSkinDrawSwapLever(const MuiRect& bounds, float dpScale, bool pressed)
{
    if (bounds.w <= 2.0f || bounds.h <= 2.0f) {
        return;
    }
    float s = std::max(dpScale, 0.5f);
    muiSkinDrawCastShadow(bounds, s, pressed ? 0.3f : 0.85f, 3.0f);
    MuiColor tint = pressed ? MuiColor { 220, 210, 195, 255 } : MuiColor { 255, 255, 255, 255 };
    if (!muiRetroDrawSpriteAspect(RetroSpriteId::SwapLever, bounds, tint)) {
        muiSkinDrawMetalPanel(bounds, s, false, false);
    }
}

void muiSkinDrawTogglePlate(const MuiRect& bounds, float dpScale, bool pressed)
{
    if (bounds.w <= 2.0f || bounds.h <= 2.0f) {
        return;
    }
    float s = std::max(dpScale, 0.5f);
    muiSkinDrawCastShadow(bounds, s, pressed ? 0.3f : 0.85f, 3.0f);
    MuiColor tint = pressed ? MuiColor { 220, 210, 195, 255 } : MuiColor { 255, 255, 255, 255 };
    if (!muiRetroDrawSpriteAspect(RetroSpriteId::ToggleSwitchPlate, bounds, tint)) {
        muiSkinDrawMetalPanel(bounds, s, false, false);
    }
}

void muiSkinDrawCircularRadarBezel(const MuiRect& bounds, float dpScale)
{
    if (bounds.w <= 4.0f || bounds.h <= 4.0f) {
        return;
    }
    float s = std::max(dpScale, 0.5f);
    float size = std::min(bounds.w, bounds.h);
    muiSkinDrawRoundCastShadow(bounds.centerX(), bounds.centerY(), size * 0.45f, s, 1.1f);
    if (!muiRetroDrawSpriteAspect(RetroSpriteId::CircularRadarBezel, bounds)) {
        muiSkinDrawCrtPanel(bounds, s, true);
    }
}

void muiSkinPlayButtonSound(bool bigRed)
{
    if (bigRed) {
        _gsound_red_butt_press(-1, 0);
    } else {
        _gsound_med_butt_press(-1, 0);
    }
}

} // namespace fallout
