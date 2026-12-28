#include "mui_radial.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include <SDL.h>

#include "mui_disclosure.h"
#include "mui_draw.h"
#include "mui_retro_atlas.h"
#include "mui_skin.h"

namespace fallout {

namespace {

    constexpr float kPi = 3.14159265f;
    constexpr float kTwoPi = 6.28318530f;
    constexpr int kMaxUnpagedRadialItems = 10;
    constexpr int kRadialPageCapacity = 9;
    constexpr int kRadialNextPageItemId = -999999;

    struct RadialState {
        bool open = false;
        std::u32string title;
        float reqCenterX = 0.0f;
        float reqCenterY = 0.0f;
        std::vector<MuiRadialItem> allItems;
        std::vector<MuiRadialItem> items;
        int page = 0;
        std::function<void(int)> onSelect;

        int selectedIndex = -1;
        bool stickActive = false;
        bool holdFlickActive = false;
        unsigned int openTime = 0;

        bool wasPointerDown = false;
        bool pointerStartInside = false;
        bool pointerMovedOnWheel = false;
    };

    RadialState gRadial;

    void rebuildRadialPage()
    {
        gRadial.items.clear();
        gRadial.selectedIndex = -1;

        int total = static_cast<int>(gRadial.allItems.size());
        if (total <= kMaxUnpagedRadialItems) {
            gRadial.items = gRadial.allItems;
            gRadial.page = 0;
            return;
        }

        int pageCount = (total + kRadialPageCapacity - 1) / kRadialPageCapacity;
        if (gRadial.page < 0 || gRadial.page >= pageCount) {
            gRadial.page = 0;
        }

        int start = gRadial.page * kRadialPageCapacity;
        int end = std::min(total, start + kRadialPageCapacity);
        for (int i = start; i < end; i++) {
            gRadial.items.push_back(gRadial.allItems[static_cast<size_t>(i)]);
        }

        std::u32string pageDetail = muiDecodeUtf8((std::to_string(gRadial.page + 1) + "/" + std::to_string(pageCount)).c_str());
        gRadial.items.push_back({ kRadialNextPageItemId, MuiIcon::Play, muiDecodeGameText(muiText(1615, "More")), pageDetail, true, false });
    }

    int angleToSector(float dx, float dy, int count)
    {
        if (count <= 0) {
            return -1;
        }
        if (count == 1) {
            return 0;
        }

        float angle = std::atan2(dy, dx);
        float sectorSpan = kTwoPi / static_cast<float>(count);
        // Sector 0 is at -pi/2 (12 o'clock), going clockwise.
        float rel = angle - (-kPi * 0.5f) + sectorSpan * 0.5f;
        while (rel < 0.0f) {
            rel += kTwoPi;
        }
        while (rel >= kTwoPi) {
            rel -= kTwoPi;
        }
        return std::clamp(static_cast<int>(rel / sectorSpan), 0, count - 1);
    }

    bool mapRadialIconToPipboy(MuiIcon icon, PipboyIconId* outId)
    {
        switch (icon) {
        case MuiIcon::Inventory: *outId = PipboyIconId::Inventory; return true;
        case MuiIcon::Character: *outId = PipboyIconId::Character; return true;
        case MuiIcon::Review: *outId = PipboyIconId::Quests; return true;
        case MuiIcon::Pipboy: *outId = PipboyIconId::PipBoy; return true;
        case MuiIcon::Map: *outId = PipboyIconId::Map; return true;
        case MuiIcon::Skills: *outId = PipboyIconId::Skills; return true;
        case MuiIcon::QuickSave: *outId = PipboyIconId::QuickSave; return true;
        case MuiIcon::Menu: *outId = PipboyIconId::Settings; return true;
        case MuiIcon::Burst:
        case MuiIcon::FilterWeapons: *outId = PipboyIconId::AutoCombat; return true;
        case MuiIcon::Stimpak:
        case MuiIcon::Doctor: *outId = PipboyIconId::QuickMeds; return true;
        case MuiIcon::Highlight: *outId = PipboyIconId::Search; return true;
        case MuiIcon::FilterArmor: *outId = PipboyIconId::Loadout; return true;
        default: return false;
        }
    }

    void drawWedgeHighlight(float cx, float cy, float innerR, float outerR, float startAngle, float endAngle, MuiColor fillColor, MuiColor arcColor, float arcThickness)
    {
        constexpr int kSteps = 12;
        std::vector<SDL_FPoint> outerPts;
        std::vector<SDL_FPoint> innerPts;
        outerPts.reserve(kSteps + 1);
        innerPts.reserve(kSteps + 1);

        for (int i = 0; i <= kSteps; i++) {
            float t = static_cast<float>(i) / static_cast<float>(kSteps);
            float a = startAngle + (endAngle - startAngle) * t;
            float ca = std::cos(a);
            float sa = std::sin(a);
            outerPts.push_back({ cx + ca * outerR, cy + sa * outerR });
            innerPts.push_back({ cx + ca * innerR, cy + sa * innerR });
        }

        // Convex approximation per sub-quad along the wedge.
        for (int i = 0; i < kSteps; i++) {
            std::vector<SDL_FPoint> quad = {
                innerPts[i],
                outerPts[i],
                outerPts[i + 1],
                innerPts[i + 1],
            };
            muiFillConvex(quad, fillColor);
        }

        muiDrawPolyline(outerPts, arcThickness, arcColor, false);
    }

    void triggerItem(int index)
    {
        if (index < 0 || index >= static_cast<int>(gRadial.items.size())) {
            return;
        }
        if (!gRadial.items[index].enabled) {
            return;
        }

        int itemId = gRadial.items[index].id;
        if (itemId == kRadialNextPageItemId) {
            int total = static_cast<int>(gRadial.allItems.size());
            int pageCount = std::max(1, (total + kRadialPageCapacity - 1) / kRadialPageCapacity);
            gRadial.page = (gRadial.page + 1) % pageCount;
            rebuildRadialPage();
            gRadial.openTime = SDL_GetTicks();
            muiSkinPlayButtonSound(false);
            return;
        }
        auto callback = std::move(gRadial.onSelect);
        muiRadialClose();
        muiSkinPlayButtonSound(false);
        if (callback) {
            callback(itemId);
        }
    }

} // namespace

void muiRadialOpen(const std::string& title, float centerX, float centerY, const std::vector<MuiRadialItem>& items, std::function<void(int itemId)> onSelect)
{
    if (items.empty()) {
        muiRadialClose();
        return;
    }

    gRadial = RadialState();
    gRadial.open = true;
    gRadial.title = muiDecodeGameText(title.c_str());
    gRadial.reqCenterX = centerX;
    gRadial.reqCenterY = centerY;
    gRadial.allItems = items;
    gRadial.page = 0;
    rebuildRadialPage();
    gRadial.onSelect = std::move(onSelect);
    gRadial.openTime = SDL_GetTicks();
    muiSkinPlayButtonSound(false);
}

void muiRadialClose()
{
    gRadial = RadialState();
}

bool muiRadialIsOpen()
{
    return gRadial.open;
}

void muiRadialSetStick(float axisX, float axisY)
{
    if (!gRadial.open || gRadial.items.empty()) {
        return;
    }

    float mag = std::hypot(axisX, axisY);
    if (mag >= 0.35f) {
        gRadial.selectedIndex = angleToSector(axisX, axisY, static_cast<int>(gRadial.items.size()));
        gRadial.stickActive = true;
    } else if (mag < 0.20f && gRadial.stickActive) {
        gRadial.selectedIndex = -1;
        gRadial.stickActive = false;
    }
}

void muiRadialSetHoldFlickActive(bool active)
{
    if (gRadial.open) {
        gRadial.holdFlickActive = active;
    }
}

bool muiRadialConfirmSelected()
{
    if (!gRadial.open) {
        return false;
    }

    int idx = gRadial.selectedIndex;
    if (idx >= 0 && idx < static_cast<int>(gRadial.items.size()) && gRadial.items[idx].enabled) {
        triggerItem(idx);
        return true;
    }

    muiRadialClose();
    return false;
}

void muiRadialRender(MuiContext& ui)
{
    if (!gRadial.open || gRadial.items.empty()) {
        return;
    }

    MuiRect screen = ui.screenRect();
    MuiRect safe = ui.safeRect();
    ui.region(screen);

    // Subtle dark backdrop so the steel wheel pops against the wasteland.
    muiFillRect(screen, muiRgb(0x000000, 118));

    float dpScale = std::max(ui.pixelsPerDp, 0.5f);
    int count = static_cast<int>(gRadial.items.size());

    float maxRadius = std::max(ui.dp(32.0f), std::min(safe.w, safe.h) * 0.45f);
    float minOuter = std::min(ui.dp(102.0f), maxRadius);
    float outerRadius = std::clamp(ui.dp(158.0f), minOuter, maxRadius);
    float maxHub = std::max(ui.dp(16.0f), std::min(ui.dp(50.0f), outerRadius * 0.45f));
    float minHub = std::min(ui.dp(36.0f), maxHub);
    float hubRadius = std::clamp(outerRadius * 0.35f, minHub, maxHub);
    float ringRadius = (hubRadius + outerRadius) * 0.525f;

    float maxNode = std::max(ui.dp(10.0f), std::min(ui.dp(27.0f), (outerRadius - hubRadius) * 0.48f));
    float minNode = std::min(ui.dp(18.0f), maxNode);
    float nodeRadius = std::clamp(outerRadius * 0.20f, minNode, maxNode);
    if (count > 1) {
        float chord = 2.0f * ringRadius * std::sin(kPi / static_cast<float>(count));
        nodeRadius = std::min(nodeRadius, chord * 0.43f);
    }

    float cx = gRadial.reqCenterX > 0.0f ? gRadial.reqCenterX : safe.centerX();
    float cy = gRadial.reqCenterY > 0.0f ? gRadial.reqCenterY : safe.centerY();
    float edgePad = outerRadius + ui.dp(8.0f);
    if (safe.w > edgePad * 2.0f) {
        cx = std::clamp(cx, safe.x + edgePad, safe.right() - edgePad);
    } else {
        cx = safe.centerX();
    }
    if (safe.h > edgePad * 2.0f) {
        cy = std::clamp(cy, safe.y + edgePad, safe.bottom() - edgePad);
    } else {
        cy = safe.centerY();
    }

    // Handle touch / pointer input.
    if (ui.interactive()) {
        bool down = ui.pointerDown();
        float px = ui.pointerX();
        float py = ui.pointerY();
        float dx = px - cx;
        float dy = py - cy;
        float dist = std::hypot(dx, dy);
        float innerHit = hubRadius * 0.85f;
        float outerHit = outerRadius + ui.dp(24.0f);

        if (down) {
            if (!gRadial.wasPointerDown) {
                gRadial.pointerStartInside = dist <= outerHit;
                gRadial.pointerMovedOnWheel = false;
            }
            if (dist >= innerHit && dist <= outerHit) {
                gRadial.selectedIndex = angleToSector(dx, dy, count);
                gRadial.stickActive = false;
                gRadial.pointerMovedOnWheel = true;
            } else if (dist < innerHit && gRadial.pointerMovedOnWheel) {
                gRadial.selectedIndex = -1;
            }
        } else if (gRadial.wasPointerDown) {
            if (dist >= innerHit && dist <= outerHit) {
                int hitIdx = angleToSector(dx, dy, count);
                if (hitIdx >= 0 && hitIdx < count && gRadial.items[hitIdx].enabled) {
                    gRadial.wasPointerDown = false;
                    triggerItem(hitIdx);
                    return;
                }
            } else if (!gRadial.pointerStartInside) {
                muiRadialClose();
                return;
            } else if (dist < innerHit && (gRadial.pointerMovedOnWheel || SDL_GetTicks() - gRadial.openTime > 180)) {
                muiRadialClose();
                return;
            }
        }
        gRadial.wasPointerDown = down;
    }

    const MuiThemePalette& pal = muiSkinPalette();
    const bool retro = muiSkinIsRetroTheme();
    bool drewAtlasWheel = false;

    if (retro) {
        MuiRect wheelRect = { cx - outerRadius, cy - outerRadius, outerRadius * 2.0f, outerRadius * 2.0f };
        // Deep 3D cast shadow beneath the heavy-rust physical radial housing.
        muiSkinDrawRoundCastShadow(cx, cy, outerRadius, dpScale, 1.65f);
        drewAtlasWheel = muiRetroDrawSprite(RetroSpriteId::RadialWheel, wheelRect);
        if (!drewAtlasWheel) {
            muiFillCircle(cx, cy, outerRadius + ui.dp(3.5f), pal.crtShadow);
            muiFillCircle(cx, cy, outerRadius, pal.panelBg.withAlpha(242));
            muiStrokeCircle(cx, cy, outerRadius, ui.dp(2.0f), pal.bezelOuter);
            muiStrokeCircle(cx, cy, outerRadius - ui.dp(4.5f), ui.dp(1.2f), pal.bezelInner);
            muiStrokeCircle(cx, cy, ringRadius, ui.dp(1.2f), pal.divider.withAlpha(150));
        }
    } else {
        // Classic Modern sleek glass-matte wheel.
        muiFillCircle(cx, cy, outerRadius + ui.dp(2.5f), pal.crtShadow);
        muiFillCircle(cx, cy, outerRadius, pal.panelBg.withAlpha(242));
        muiStrokeCircle(cx, cy, outerRadius, ui.dp(1.6f), pal.bezelOuter);
        muiStrokeCircle(cx, cy, ringRadius, ui.dp(1.0f), pal.divider.withAlpha(150));
    }

    float sectorSpan = kTwoPi / static_cast<float>(count);
    // Sector radial divider lines (skip when physical 8-spoke atlas wheel matches count == 8).
    if (count > 1 && !(drewAtlasWheel && count == 8)) {
        MuiColor spokeCol = pal.divider.withAlpha(190);
        for (int i = 0; i < count; i++) {
            float divAngle = -kPi * 0.5f + (static_cast<float>(i) - 0.5f) * sectorSpan;
            float ca = std::cos(divAngle);
            float sa = std::sin(divAngle);
            muiDrawLine(cx + ca * (hubRadius + ui.dp(2.0f)), cy + sa * (hubRadius + ui.dp(2.0f)),
                cx + ca * (outerRadius - ui.dp(5.5f)), cy + sa * (outerRadius - ui.dp(5.5f)),
                ui.dp(1.1f), spokeCol);
        }
    }

    // When rendering on the 8-pocket physical cast-iron atlas wheel, align sector centroids
    // to the exact measured pocket midpoint (0.45..0.76 R => center 0.606 R) so every
    // raised Pip-Boy CRT keycap button sits strictly inside its recessed dark iron cell!
    const bool exactAtlasPockets = (drewAtlasWheel && count == 8);
    const float effectiveRingR = exactAtlasPockets ? (outerRadius * 0.606f) : ringRadius;
    const float effectiveNodeR = exactAtlasPockets ? (outerRadius * 0.144f) : nodeRadius;
    const bool animate = !muiReduceMotion();
    const float animSec = static_cast<float>(ui.now) * 0.001f;
    const float sinceOpenSec = static_cast<float>(ui.now >= gRadial.openTime ? (ui.now - gRadial.openTime) : 0u) * 0.001f;

    // Highlighted wedge glow inside the selected trough.
    if (gRadial.selectedIndex >= 0 && gRadial.selectedIndex < count) {
        float centerAngle = -kPi * 0.5f + static_cast<float>(gRadial.selectedIndex) * sectorSpan;
        bool enabled = gRadial.items[gRadial.selectedIndex].enabled;
        float glowPulse = animate ? (0.85f + 0.15f * std::sin(animSec * 6.0f)) : 1.0f;
        MuiColor wedgeFill = enabled
            ? pal.focusBracket.withAlpha(static_cast<unsigned char>(std::round(64.0f * glowPulse)))
            : pal.dangerBorder.withAlpha(38);
        MuiColor arcCol = enabled ? pal.focusBracket : pal.dangerBorder;
        float wInner = exactAtlasPockets ? (outerRadius * 0.44f) : (hubRadius + ui.dp(3.0f));
        float wOuter = exactAtlasPockets ? (outerRadius * 0.77f) : (outerRadius - ui.dp(10.0f));
        drawWedgeHighlight(cx, cy, wInner, wOuter,
            centerAngle - sectorSpan * 0.42f, centerAngle + sectorSpan * 0.42f,
            wedgeFill, arcCol, ui.dp(2.6f));
    }

    // Draw each sector as a tactile raised Pip-Boy CRT push-button keycap with live Vault Boy animation!
    float minLabelSize = ui.dp(9.5f);
    float labelSize = std::max(minLabelSize, std::clamp(effectiveNodeR * 0.46f, minLabelSize, ui.dp(11.5f)));
    float detailSize = std::clamp(effectiveNodeR * 0.34f, ui.dp(7.5f), ui.dp(9.5f));
    for (int i = 0; i < count; i++) {
        const MuiRadialItem& item = gRadial.items[i];
        float angle = -kPi * 0.5f + static_cast<float>(i) * sectorSpan;
        float nx = cx + std::cos(angle) * effectiveRingR;
        float ny = cy + std::sin(angle) * effectiveRingR;
        bool selected = (i == gRadial.selectedIndex);

        // Staggered mechanical spring pop-in when wheel opens (clockwise wave).
        float popScale = 1.0f;
        if (animate) {
            float localT = std::clamp((sinceOpenSec - static_cast<float>(i) * 0.018f) / 0.18f, 0.0f, 1.0f);
            float ease = 1.0f - (1.0f - localT) * (1.0f - localT);
            float overshoot = std::sin(localT * kPi) * 0.07f;
            popScale = 0.78f + 0.22f * ease + overshoot;
        }

        float phase = static_cast<float>(i) * 0.82f;
        float breathWave = animate ? std::sin(animSec * 3.6f + phase) : 0.0f;
        float btnR = effectiveNodeR * popScale * (selected ? 1.07f : 1.0f);

        MuiRect podBounds = { nx - effectiveNodeR, ny - effectiveNodeR, effectiveNodeR * 2.0f, effectiveNodeR * 2.0f };
        ui.mark("radial.item." + std::to_string(item.id), podBounds);

        MuiColor podFill = retro ? muiRgb(0x09160B, 248) : pal.panelBg.withAlpha(240);
        MuiColor podBorder = pal.bezelOuter;
        MuiColor iconColor = pal.textPrimary;
        MuiColor textColor = pal.textPrimary;
        float borderThick = ui.dp(1.4f);

        if (!item.enabled) {
            podFill = pal.crtShadow.withAlpha(195);
            podBorder = pal.divider;
            iconColor = pal.textMuted;
            textColor = pal.textMuted;
        } else if (selected) {
            podFill = retro ? muiRgb(0x132B16, 252) : pal.selectedFill;
            podBorder = pal.focusBracket;
            iconColor = pal.focusBracket;
            textColor = pal.warningAccent;
            borderThick = ui.dp(2.4f);
        } else if (item.active) {
            podFill = pal.selectedFill;
            podBorder = pal.phosphorPrimary;
            iconColor = pal.phosphorBright;
            textColor = pal.phosphorBright;
            borderThick = ui.dp(1.8f);
        }

        if (retro) {
            // 1) Raised 3D cast shadow so each sector keycap physically protrudes from the iron pocket.
            muiSkinDrawRoundCastShadow(nx, ny, btnR * 1.03f, dpScale, selected ? 1.30f : 0.85f);

            // 2) Machined weathered-brass / cast-iron circular button housing + top-left metallic catchlight.
            MuiColor skirtCol = muiRgb(0x14110C, 245);
            MuiColor bezelCol = !item.enabled
                ? muiRgb(0x34312A, 230)
                : (selected ? muiRgb(0x9E7B2E, 252) : (item.active ? muiRgb(0x3C6440, 248) : muiRgb(0x5A503E, 245)));
            MuiColor rimHi = selected ? muiRgb(0xFFE07A, 235) : muiRgb(0x9E8E6E, 175);
            muiFillCircle(nx, ny + ui.dp(1.4f), btnR, skirtCol);
            muiFillCircle(nx, ny, btnR, bezelCol);
            muiStrokeCircle(nx, ny, btnR, selected ? ui.dp(2.0f) : ui.dp(1.3f), rimHi);

            // 3) Recessed dark smoked-green curved Pip-Boy CRT screen well inside the keycap.
            float crtWellR = btnR * 0.86f;
            muiFillCircle(nx, ny, crtWellR + ui.dp(1.0f), muiRgb(0x0B0906, 245));
            muiFillCircle(nx, ny, crtWellR, podFill);

            // Live pulsing CRT phosphor backlight halo + animated sweeping horizontal scanline!
            if (item.enabled) {
                float pulseAlpha = selected
                    ? (62.0f + 22.0f * (0.5f + 0.5f * std::sin(animSec * 6.5f)))
                    : (22.0f + 14.0f * (0.5f + 0.5f * breathWave));
                MuiColor glowCol = selected
                    ? muiRgb(0xD8FF6B, static_cast<unsigned char>(std::round(pulseAlpha)))
                    : muiRgb(0x3CFF68, static_cast<unsigned char>(std::round(pulseAlpha)));
                muiFillCircle(nx, ny - btnR * 0.10f, crtWellR * 0.72f, glowCol);

                if (animate) {
                    float scanCycle = std::fmod(animSec * 0.44f + static_cast<float>(i) * 0.13f, 1.0f);
                    float scanY = (ny - crtWellR * 0.82f) + scanCycle * (crtWellR * 1.64f);
                    float halfChord = std::sqrt(std::max(0.0f, crtWellR * crtWellR - (scanY - ny) * (scanY - ny))) * 0.92f;
                    if (halfChord > 2.0f) {
                        MuiColor scanCol = selected ? muiRgb(0xE8FF8A, 52) : muiRgb(0x4CFF78, 34);
                        muiFillRect({ nx - halfChord, scanY, halfChord * 2.0f, ui.dp(2.6f) }, scanCol);
                    }
                }
            }

            // Subtle curved-glass top-left specular highlight so the keycap feels glossy & pressable.
            muiFillCircle(nx - crtWellR * 0.28f, ny - crtWellR * 0.34f, crtWellR * 0.36f, muiRgb(0xD8F2D8, selected ? 28 : 18));
            muiStrokeCircle(nx, ny, crtWellR, ui.dp(1.0f), selected ? muiRgb(0xF5D26B, 210) : muiRgb(0x2B4A2E, 170));
        } else {
            muiFillCircle(nx, ny, btnR + ui.dp(1.2f), pal.crtShadow.withAlpha(150));
            muiFillCircle(nx, ny, btnR, podFill);
            muiStrokeCircle(nx, ny, btnR, borderThick, podBorder);
        }

        // Enlarged & Animated Vault Boy mascot icon!
        float iconSize = std::clamp(btnR * 0.88f, ui.dp(16.0f), ui.dp(24.0f));
        float iconY = item.label.empty() ? ny : ny - btnR * 0.18f;
        PipboyIconId pbIcon = PipboyIconId::Inventory;
        bool drewPipboy = false;
        if (retro && mapRadialIconToPipboy(item.icon, &pbIcon)) {
            // Noticeably enlarged Vault Boy (~+40% larger than v3) with continuous Pip-Boy bob + squash-stretch!
            float baseVb = exactAtlasPockets
                ? std::clamp(outerRadius * (selected ? 0.218f : 0.198f), ui.dp(24.0f), ui.dp(36.0f))
                : std::clamp(btnR * 1.18f, ui.dp(24.0f), ui.dp(36.0f));
            float bobY = 0.0f;
            float stretchX = 1.0f;
            float stretchY = 1.0f;
            if (animate && item.enabled) {
                if (selected) {
                    // Energetic celebratory Vault Boy hop on focused button!
                    float hop = std::fabs(std::sin(animSec * 6.8f));
                    bobY = -hop * ui.dp(3.2f);
                    stretchX = 1.0f + (0.5f - hop) * 0.07f;
                    stretchY = 1.0f + (hop - 0.5f) * 0.07f;
                } else {
                    // Lively staggered Pip-Boy breathing bob so every keycap feels alive!
                    bobY = breathWave * ui.dp(1.9f);
                    float sq = std::sin(animSec * 3.6f + phase - 0.55f);
                    stretchX = 1.0f + sq * 0.038f;
                    stretchY = 1.0f - sq * 0.028f;
                }
            }
            float vbW = baseVb * popScale * stretchX;
            float vbH = baseVb * popScale * stretchY;
            float vbY = (item.label.empty() ? ny : (ny - btnR * 0.16f)) + bobY;
            MuiColor vbTint = !item.enabled
                ? MuiColor { 115, 130, 115, 165 }
                : (selected ? MuiColor { 255, 250, 192, 255 } : MuiColor { 235, 255, 232, 255 });
            MuiRect vbBox = { nx - vbW * 0.5f, vbY - vbH * 0.5f, vbW, vbH };
            drewPipboy = muiRetroDrawPipboyIcon(pbIcon, vbBox, vbTint);
        }
        if (!drewPipboy) {
            muiDrawIcon(item.icon, nx, iconY, iconSize, iconColor);
        }

        // Embossed dark-metal nameplate pill at the lower chord of the push-button keycap.
        if (!item.label.empty()) {
            float lblW = std::min(btnR * 1.72f, outerRadius * 0.285f);
            float lblH = ui.dp(14.0f);
            float lblTop = ny + btnR * 0.44f;
            MuiRect lblRect = { nx - lblW * 0.5f, lblTop, lblW, lblH };
            if (retro) {
                muiFillRoundRect(lblRect, ui.dp(3.0f), selected ? muiRgb(0x2F240D, 242) : muiRgb(0x16140F, 236));
                muiStrokeRoundRect(lblRect, ui.dp(3.0f), ui.dp(1.0f), selected ? kSkinFocusGold : muiRgb(0x75674D, 195));
            }
            std::u32string sectorLabel = item.label;
            if (muiTextWidth(sectorLabel, minLabelSize) > lblRect.w - ui.dp(4.0f) && sectorLabel.size() > 4) {
                sectorLabel = sectorLabel.substr(0, 4);
            }
            float fit = muiFitTextSize(sectorLabel, lblRect.w - ui.dp(4.0f), labelSize, minLabelSize);
            muiDrawTextShadowed(sectorLabel, lblRect.x + std::max((lblRect.w - muiTextWidth(sectorLabel, fit)) * 0.5f, 0.0f), lblRect.centerY() - muiLineHeight(fit) * 0.5f, fit, textColor, muiRgb(0x0B0906, 235));
        }

        // Mini jewel pilot-lamp mounted on the upper-right rim of each retro button keycap.
        if (retro) {
            float lampSz = ui.dp(selected ? 10.5f : 8.5f);
            float lx = nx + btnR * 0.68f - lampSz * 0.5f;
            float ly = ny - btnR * 0.68f - lampSz * 0.5f;
            if (selected) {
                muiRetroDrawUiIcon(RetroUiIconId::LedRedOn, { lx, ly, lampSz, lampSz });
            } else if (item.active) {
                float dotR = lampSz * 0.42f;
                muiFillCircle(lx + lampSz * 0.5f, ly + lampSz * 0.5f, dotR * 1.3f, pal.crtShadow);
                muiFillCircle(lx + lampSz * 0.5f, ly + lampSz * 0.5f, dotR, pal.phosphorBright);
            } else {
                muiRetroDrawUiIcon(RetroUiIconId::LedOff, { lx, ly, lampSz, lampSz });
            }
        } else if (item.active) {
            float dotX = nx + effectiveNodeR * 0.68f;
            float dotY = ny - effectiveNodeR * 0.68f;
            float dotR = std::max(2.0f, ui.dp(3.0f));
            muiFillCircle(dotX, dotY, dotR * 1.3f, pal.crtShadow);
            muiFillCircle(dotX, dotY, dotR, pal.phosphorPrimary);
        }

        if (!item.detail.empty()) {
            float dw = std::min(muiTextWidth(item.detail, detailSize) + ui.dp(6.0f), effectiveNodeR * 1.6f);
            float dh = muiLineHeight(detailSize) + ui.dp(1.5f);
            MuiRect badge = { nx - dw * 0.5f, ny - effectiveNodeR - dh * 0.35f, dw, dh };
            muiFillRoundRect(badge, ui.dp(3.0f), pal.crtBg);
            muiStrokeRoundRect(badge, ui.dp(3.0f), ui.dp(1.0f), selected ? pal.focusBracket : (item.active ? pal.phosphorPrimary : pal.divider));
            float fitD = muiFitTextSize(item.detail, dw - ui.dp(3.0f), detailSize, ui.dp(6.5f));
            muiDrawTextAligned(item.detail, badge, fitD, selected ? pal.warningAccent : (item.active ? pal.phosphorBright : pal.textMuted), MuiAlign::Center, MuiAlign::Center);
        }
    }

    // Center hub: reuse the physical smoked-glass CRT hub from RadialWheel when atlas is active,
    // plus a subtle rotating Pip-Boy radar sweep line so the central console feels alive!
    float crtR = std::max(hubRadius - ui.dp(4.5f), ui.dp(14.0f));
    if (!drewAtlasWheel) {
        muiFillCircle(cx, cy, hubRadius + ui.dp(3.0f), pal.crtShadow);
        muiFillCircle(cx, cy, hubRadius, pal.panelBg);
        muiStrokeCircle(cx, cy, hubRadius, ui.dp(1.8f), pal.bezelOuter);
        muiFillCircle(cx, cy, crtR, pal.crtBg);
        muiStrokeCircle(cx, cy, crtR, ui.dp(1.5f), pal.crtShadow);
    }
    if (retro && animate) {
        float sweepAngle = std::fmod(animSec * 1.65f, kTwoPi);
        float sweepR = crtR * 0.68f;
        muiDrawLine(cx, cy, cx + std::cos(sweepAngle) * sweepR, cy + std::sin(sweepAngle) * sweepR,
            ui.dp(1.4f), muiRgb(0x4CFF78, 72));
        muiStrokeCircle(cx, cy, crtR * (0.42f + 0.06f * std::sin(animSec * 3.0f)),
            ui.dp(1.0f), pal.phosphorDim.withAlpha(96));
    }

    float innerW = crtR * 1.68f;
    if (gRadial.selectedIndex >= 0 && gRadial.selectedIndex < count) {
        const MuiRadialItem& sel = gRadial.items[gRadial.selectedIndex];
        float titleSize = muiFitTextSize(gRadial.title, innerW * 0.85f, ui.dp(9.5f), ui.dp(8.0f));
        float mainSize = ui.dp(13.0f);
        float subSize = muiFitTextSize(sel.detail, innerW * 0.9f, ui.dp(11.0f), ui.dp(9.0f));

        std::vector<std::u32string> nameLines = muiWrapText(sel.label, innerW, mainSize);
        if (nameLines.empty()) {
            nameLines.push_back(sel.label);
        } else if (nameLines.size() > 2) {
            std::u32string tail = nameLines[1];
            for (size_t li = 2; li < nameLines.size(); li++) {
                tail += nameLines[li];
            }
            nameLines.resize(2);
            nameLines[1] = tail;
        }
        float lineH = muiLineHeight(mainSize);
        float blockH = lineH * static_cast<float>(nameLines.size());
        float nameTopY = cy - blockH * 0.5f - (sel.detail.empty() ? 0.0f : ui.dp(3.0f));

        if (!gRadial.title.empty()) {
            muiDrawTextAligned(gRadial.title, { cx - innerW * 0.5f, cy - crtR * 0.72f, innerW, muiLineHeight(titleSize) }, titleSize, pal.textMuted, MuiAlign::Center, MuiAlign::Center);
        }
        MuiColor mainColor = sel.enabled ? (sel.active ? pal.phosphorBright : pal.warningAccent) : pal.dangerBorder;
        for (size_t li = 0; li < nameLines.size(); li++) {
            float fitLine = muiFitTextSize(nameLines[li], innerW, mainSize, ui.dp(10.5f));
            muiDrawTextAligned(nameLines[li], { cx - innerW * 0.5f, nameTopY + static_cast<float>(li) * lineH, innerW, lineH }, fitLine, mainColor, MuiAlign::Center, MuiAlign::Center);
        }
        if (!sel.detail.empty()) {
            float detailY = std::max(nameTopY + blockH + ui.dp(1.0f), cy + crtR * 0.34f);
            muiDrawTextAligned(sel.detail, { cx - innerW * 0.5f, detailY, innerW, muiLineHeight(subSize) }, subSize, sel.enabled ? pal.phosphorPrimary : pal.dangerBorder, MuiAlign::Center, MuiAlign::Center);
        }
    } else {
        muiStrokeCircle(cx, cy, crtR * 0.45f, ui.dp(1.0f), pal.phosphorDim.withAlpha(110));
        if (!gRadial.title.empty()) {
            float titleSize = muiFitTextSize(gRadial.title, innerW, ui.dp(13.0f), ui.dp(10.0f));
            float titleY = gRadial.holdFlickActive ? (cy - muiLineHeight(titleSize) * 0.85f) : (cy - muiLineHeight(titleSize) * 0.5f);
            muiDrawTextAligned(gRadial.title, { cx - innerW * 0.5f, titleY, innerW, muiLineHeight(titleSize) }, titleSize, pal.warningAccent, MuiAlign::Center, MuiAlign::Center);
        }
    }

    if (gRadial.holdFlickActive) {
        std::u32string hintText = gRadial.selectedIndex >= 0
            ? muiDecodeGameText(muiText(1669, "Release to Confirm"))
            : muiDecodeGameText(muiText(1670, "Center to Cancel"));
        float hintSize = ui.dp(9.5f);
        float hintW = std::min(outerRadius * 1.3f, muiTextWidth(hintText, hintSize) + ui.dp(14.0f));
        float hintH = muiLineHeight(hintSize) + ui.dp(4.0f);
        MuiRect hintPill = { cx - hintW * 0.5f, cy + hubRadius - hintH * 0.35f, hintW, hintH };
        muiFillRoundRect(hintPill, ui.dp(4.0f), pal.crtBg.withAlpha(235));
        muiStrokeRoundRect(hintPill, ui.dp(4.0f), ui.dp(1.0f), gRadial.selectedIndex >= 0 ? pal.focusBracket : pal.divider);
        muiDrawTextAligned(hintText, hintPill, hintSize, gRadial.selectedIndex >= 0 ? pal.warningAccent : pal.textMuted, MuiAlign::Center, MuiAlign::Center);
    }
    (void)dpScale;
}

} // namespace fallout
