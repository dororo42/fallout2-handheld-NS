#include "mui_disclosure.h"

#include <algorithm>
#include <cmath>

#ifndef MUI_DISCLOSURE_LOGIC_ONLY
#include "gamepad_input.h"
#include "hud_layout.h"
#include "mui_skin.h"
#include "settings.h"
#endif

namespace fallout {

UiFormFactor muiResolveFormFactor(int settingMode, float shortSideDp, float aspectRatio, bool gamepadActive)
{
    if (settingMode == 1) {
        return UiFormFactor::Handheld;
    }
    if (settingMode == 2) {
        return UiFormFactor::Phone;
    }
    if (settingMode == 3) {
        return UiFormFactor::Tablet;
    }

    // Auto detection:
    // - Short side >= 540 dp covers 8.8"+ tablets (e.g. Y700 3K ~690 dp) and desktop/large windows.
    // - Compact 4:3 / 3:2 handhelds (shortSideDp < 540, aspect <= 1.55) or active gamepad -> Handheld.
    // - Otherwise touch-first landscape smartphone -> Phone.
    if (shortSideDp >= 540.0f) {
        return UiFormFactor::Tablet;
    }
    if (gamepadActive) {
        return UiFormFactor::Handheld;
    }
    if (shortSideDp > 0.0f && aspectRatio > 0.0f && aspectRatio <= 1.55f && shortSideDp < 440.0f) {
        return UiFormFactor::Handheld;
    }
    return UiFormFactor::Phone;
}

float muiDisclosureSlideProgress(bool open, unsigned int toggleTimeMs, unsigned int nowMs, bool reduceMotion, unsigned int durationMs)
{
    if (reduceMotion || toggleTimeMs == 0 || durationMs == 0) {
        return open ? 1.0f : 0.0f;
    }
    unsigned int elapsed = (nowMs >= toggleTimeMs) ? (nowMs - toggleTimeMs) : 0;
    float t = std::clamp(static_cast<float>(elapsed) / static_cast<float>(durationMs), 0.0f, 1.0f);
    // Ease-out cubic for tactile damped mechanical slide rail feel.
    float eased = 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
    return open ? eased : (1.0f - eased);
}

#ifndef MUI_DISCLOSURE_LOGIC_ONLY
UiFormFactor muiCurrentFormFactor()
{
    HudMetrics m = hudMetricsGet();
    float density = std::max(hudGetScreenDensity(), 1.0f);
    float shortSideDp = (m.screenWidth > 0 && m.screenHeight > 0)
        ? static_cast<float>(std::min(m.screenWidth, m.screenHeight)) / density
        : 0.0f;
    float aspect = (m.screenHeight > 0)
        ? static_cast<float>(std::max(m.screenWidth, m.screenHeight)) / static_cast<float>(std::min(m.screenWidth, m.screenHeight))
        : 1.77f;
    return muiResolveFormFactor(settings.handheld.ui_form_factor, shortSideDp, aspect, gamepadIsActive());
}

void muiDisclosureDrawTooltip(
    MuiContext& ui,
    const MuiRect& anchor,
    const std::u32string& title,
    const std::vector<std::u32string>& lines)
{
    if (title.empty() && lines.empty()) {
        return;
    }

    const MuiTheme& theme = muiTheme();
    const MuiThemePalette& pal = muiSkinPalette();
    bool retro = muiSkinIsRetroTheme();

    float titleSize = ui.dp(13.0f);
    float bodySize = ui.dp(11.5f);
    float padX = ui.dp(12.0f);
    float padY = ui.dp(9.0f);
    float lineGap = ui.dp(3.0f);
    MuiRect safe = ui.safeRect();
    float maxW = std::min(ui.dp(280.0f), safe.w - ui.dp(16.0f));

    float contentW = 0.0f;
    if (!title.empty()) {
        contentW = std::max(contentW, muiTextWidth(title, titleSize));
    }
    std::vector<std::u32string> wrapped;
    for (const auto& ln : lines) {
        if (ln.empty()) {
            continue;
        }
        auto parts = muiWrapText(ln, std::max(maxW - padX * 2.0f, ui.dp(80.0f)), bodySize);
        for (auto& p : parts) {
            contentW = std::max(contentW, muiTextWidth(p, bodySize));
            wrapped.push_back(std::move(p));
        }
    }

    float boxW = std::clamp(contentW + padX * 2.0f, ui.dp(104.0f), maxW);
    float boxH = padY * 2.0f;
    if (!title.empty()) {
        boxH += muiLineHeight(titleSize);
        if (!wrapped.empty()) {
            boxH += ui.dp(4.0f);
        }
    }
    if (!wrapped.empty()) {
        boxH += static_cast<float>(wrapped.size()) * muiLineHeight(bodySize)
            + static_cast<float>(wrapped.size() - 1) * lineGap;
    }

    float gap = ui.dp(8.0f);
    float y = (anchor.centerY() > safe.centerY())
        ? (anchor.y - gap - boxH)
        : (anchor.bottom() + gap);
    y = std::clamp(y, safe.y + ui.dp(4.0f), std::max(safe.y + ui.dp(4.0f), safe.bottom() - boxH - ui.dp(4.0f)));
    float x = std::clamp(anchor.centerX() - boxW * 0.5f, safe.x + ui.dp(4.0f), std::max(safe.x + ui.dp(4.0f), safe.right() - boxW - ui.dp(4.0f)));

    MuiRect box = { x, y, boxW, boxH };
    // Subtle drop shadow grounding popover over the map.
    muiFillRoundRect({ box.x + ui.dp(2.0f), box.y + ui.dp(3.0f), box.w, box.h }, ui.dp(4.0f), muiRgb(0x000000, 145));

    if (retro) {
        muiSkinDrawTooltipFrame(box, ui.pixelsPerDp);
    } else {
        muiFillRoundRect(box, ui.dp(6.0f), theme.panel);
        muiStrokeRoundRect(box, ui.dp(6.0f), ui.dp(1.2f), theme.accent);
    }

    float cy = box.y + padY;
    if (!title.empty()) {
        float fit = muiFitTextSize(title, box.w - padX * 2.0f, titleSize, ui.dp(9.5f));
        MuiColor titleCol = retro ? kSkinFocusGold : theme.accent;
        muiDrawTextShadowed(title, box.x + padX, cy, fit, titleCol, muiRgb(0x050805, 220));
        cy += muiLineHeight(titleSize);
        if (!wrapped.empty()) {
            muiDrawLine(box.x + padX, cy + ui.dp(1.5f), box.right() - padX, cy + ui.dp(1.5f), std::max(1.0f, ui.dp(1.0f)),
                retro ? kSkinBronze.withAlpha(110) : theme.panelBorder);
            cy += ui.dp(4.0f);
        }
    }

    MuiColor bodyCol = retro ? pal.phosphorBright : theme.text;
    for (const auto& ln : wrapped) {
        muiDrawText(ln, box.x + padX, cy, bodySize, bodyCol);
        cy += muiLineHeight(bodySize) + lineGap;
    }
}

bool muiDisclosureAccordionBar(
    MuiContext& ui,
    const std::string& id,
    const MuiRect& rect,
    const std::u32string& label,
    bool expanded)
{
    bool pressed = false;
    bool tapped = ui.touchable(id, rect, &pressed);
    bool focused = ui.isFocused(id);

    std::u32string full = label + (expanded ? U" \u25B2" : U" \u25BC");
    if (muiSkinIsRetroTheme()) {
        muiSkinDrawIndustrialButton(rect, ui.pixelsPerDp, full, ui.dp(12.5f),
            expanded ? MuiButtonStyle::Primary : MuiButtonStyle::Normal, pressed, focused);
    } else {
        const MuiTheme& theme = muiTheme();
        muiFillRoundRect(rect, ui.dp(theme.radius * 0.75f), pressed ? theme.buttonPressed : theme.button);
        muiStrokeRoundRect(rect, ui.dp(theme.radius * 0.75f), ui.dp(1.2f), expanded ? theme.accent : theme.buttonBorder);
        float fit = muiFitTextSize(full, std::max(rect.w - ui.dp(16.0f), ui.dp(24.0f)), ui.dp(12.5f), ui.dp(9.0f));
        muiDrawTextAligned(full, rect, fit, expanded ? theme.accent : theme.buttonText, MuiAlign::Center, MuiAlign::Center);
        if (focused) {
            muiSkinDrawFocusBrackets(rect, ui.pixelsPerDp, ui.now);
        }
    }
    if (tapped && muiSkinIsRetroTheme()) {
        muiSkinPlayButtonSound(false);
    }
    return tapped;
}

bool muiDisclosureFoldLatch(
    MuiContext& ui,
    const std::string& id,
    const MuiRect& rect,
    const std::u32string& label,
    bool expanded,
    bool ledLit)
{
    bool pressed = false;
    bool tapped = ui.touchable(id, rect, &pressed);
    bool focused = ui.isFocused(id);

    if (muiSkinIsRetroTheme()) {
        muiSkinDrawFoldLatch(rect, ui.pixelsPerDp, expanded, ledLit, pressed);
        if (!label.empty()) {
            float leftPad = std::clamp(rect.w * 0.28f, ui.dp(14.0f), ui.dp(26.0f));
            float rightPad = ui.dp(6.0f);
            MuiRect textRect = { rect.x + leftPad, rect.y, std::max(rect.w - leftPad - rightPad, ui.dp(12.0f)), rect.h };
            float fit = muiFitTextSize(label, textRect.w, ui.dp(11.5f), ui.dp(8.5f));
            MuiColor col = expanded ? kSkinFocusGold : muiRgb(0xE8DEC0);
            float tw = muiTextWidth(label, fit);
            muiDrawTextShadowed(label, textRect.x + std::max((textRect.w - tw) * 0.5f, 0.0f), textRect.centerY() - muiLineHeight(fit) * 0.5f, fit, col, muiRgb(0x0D0A06, 220));
        }
    } else {
        const MuiTheme& theme = muiTheme();
        muiFillRoundRect(rect, ui.dp(6.0f), pressed ? theme.buttonPressed : theme.button);
        muiStrokeRoundRect(rect, ui.dp(6.0f), ui.dp(1.2f), expanded ? theme.accent : theme.buttonBorder);
        if (!label.empty()) {
            float fit = muiFitTextSize(label, std::max(rect.w - ui.dp(8.0f), ui.dp(12.0f)), ui.dp(11.5f), ui.dp(8.5f));
            muiDrawTextAligned(label, rect, fit, theme.buttonText, MuiAlign::Center, MuiAlign::Center);
        }
    }

    if (focused) {
        muiSkinDrawFocusBrackets(rect, ui.pixelsPerDp, ui.now);
    }
    if (tapped && muiSkinIsRetroTheme()) {
        muiSkinPlayButtonSound(false);
    }
    return tapped;
}

bool muiDisclosureDrawerHandle(
    MuiContext& ui,
    const std::string& id,
    const MuiRect& rect,
    bool open)
{
    // Expand horizontal hit-slop to >= 40 dp so slender visual grab handle stays effortless to tap.
    float minHitW = ui.dp(40.0f);
    MuiRect hit = rect;
    if (hit.w < minHitW) {
        hit.w = minHitW;
    }
    bool pressed = false;
    bool tapped = ui.touchable(id, hit, &pressed);
    if (muiSkinIsRetroTheme()) {
        muiSkinDrawDrawerHandle(rect, ui.pixelsPerDp, open, pressed);
    } else {
        const MuiTheme& theme = muiTheme();
        muiFillRoundRect(rect, ui.dp(6.0f), pressed ? theme.buttonPressed : theme.button);
        muiStrokeRoundRect(rect, ui.dp(6.0f), ui.dp(1.2f), open ? theme.accent : theme.buttonBorder);
        muiDrawTextAligned(open ? U"<" : U">", rect, ui.dp(13.0f), theme.accent, MuiAlign::Center, MuiAlign::Center);
    }
    if (tapped && muiSkinIsRetroTheme()) {
        muiSkinPlayButtonSound(false);
    }
    return tapped;
}
#endif

} // namespace fallout
