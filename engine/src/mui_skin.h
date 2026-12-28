#ifndef FALLOUT_MUI_SKIN_H_
#define FALLOUT_MUI_SKIN_H_

#include <string>

#include <SDL.h>

#include "mui.h"
#include "mui_draw.h"

namespace fallout {

// Visual theme engine & drawing primitives:
// - ClassicModern (0): rounded dark-emerald mobile UI (retained optional theme)
// - RetroAuthentic (1): 1998 heavy-rust Fallout 2 / Pip-Boy 2000 tiled 9-slice hardware UI (default)

enum class HandheldTheme : int {
    ClassicModern = 0,
    RetroAuthentic = 1,
    IndustrialWasteland = 1, // Compatibility alias for RetroAuthentic
};

enum class MuiSurfaceVariant {
    Window,
    Card,
    RecessedCrt,
};

// Unified 5-tier Retro UI typography scale (dp) to guarantee harmonious sizing across screens.
constexpr float kUiFontTitleDp = 17.0f;
constexpr float kUiFontPrimaryBtnDp = 15.5f;
constexpr float kUiFontSubBtnDp = 13.5f;
constexpr float kUiFontBodyDp = 13.0f;
constexpr float kUiFontHudDp = 12.5f;

struct MuiThemePalette {
    MuiColor screenBg;
    MuiColor crtBg;
    MuiColor crtShadow;
    MuiColor panelBg;
    MuiColor bezelOuter;
    MuiColor bezelInner;
    MuiColor divider;
    MuiColor phosphorPrimary;
    MuiColor phosphorBright;
    MuiColor phosphorDim;
    MuiColor scanlineTint;
    MuiColor selectedFill;
    MuiColor selectedFg;
    MuiColor focusBracket;
    MuiColor focusWash;
    MuiColor dangerBorder;
    MuiColor dangerFill;
    MuiColor dangerPressedFill;
    MuiColor dangerFg;
    MuiColor warningAccent;
    MuiColor textPrimary;
    MuiColor textMuted;
    MuiColor ledOff;
};

HandheldTheme muiCurrentTheme();
bool muiSkinIsRetroTheme();
const MuiThemePalette& muiSkinPaletteFor(HandheldTheme theme);
const MuiThemePalette& muiSkinPalette();

// Authentic 1998 weathered olive-bronze / Pip-Boy 2000 color constants.
constexpr MuiColor kSkinSteelBg = muiRgb(0x363125);
constexpr MuiColor kSkinSteelLight = muiRgb(0x74684B);
constexpr MuiColor kSkinSteelDark = muiRgb(0x16140F);
constexpr MuiColor kSkinHazardYellow = muiRgb(0xC89B28);

constexpr MuiColor kSkinCrtBg = muiRgb(0x070E08);
constexpr MuiColor kSkinCrtShadow = muiRgb(0x020503);
constexpr MuiColor kSkinCrtGreen = muiRgb(0x4CE856);
constexpr MuiColor kSkinCrtGreenBright = muiRgb(0x9EF59A);
constexpr MuiColor kSkinCrtGreenDim = muiRgb(0x276B2C);
constexpr MuiColor kSkinAmber = muiRgb(0xE8B93A);
constexpr MuiColor kSkinBronze = muiRgb(0xB39E4D);
constexpr MuiColor kSkinDangerRed = muiRgb(0xE54238);
constexpr MuiColor kSkinLedRed = muiRgb(0xE0362B);
constexpr MuiColor kSkinLedOff = muiRgb(0x19231A);
constexpr MuiColor kSkinFocusGold = muiRgb(0xF5CE63);

// Dual-layer top-left 45° directional cast shadows (tight contact + soft ambient) for tactile 3D hardware depth.
void muiSkinDrawCastShadow(const MuiRect& rect, float dpScale, float elevation = 1.0f, float radiusDp = 4.0f);
void muiSkinDrawRoundCastShadow(float cx, float cy, float radius, float dpScale, float elevation = 1.0f);

// Unified theme-aware surface container (Classic rounded card / Heavy-rust tiled 9-slice Pip-Boy chassis / Curved CRT well).
void muiSkinDrawSurfacePanel(const MuiRect& rect, float dpScale, MuiSurfaceVariant variant, bool withHeader = false, const std::u32string& title = U"");

// Draws a heavy-rust 1998 Pip-Boy / Vault-Tec riveted metal panel (tiled 9-slice atlas with procedural fallback).
void muiSkinDrawMetalPanel(const MuiRect& rect, float dpScale, bool withRivets = true, bool withHazardHeader = false, const std::u32string& title = U"");

// Draws a recessed curved CRT glass screen well with optional subtle scanlines.
void muiSkinDrawCrtPanel(const MuiRect& rect, float dpScale, bool scanlines = true);

// Draws Fallout's iconic glossy ruby-red Bakelite pushbutton (round or wide rectangular action bar).
void muiSkinDrawRedButton(const MuiRect& rect, float dpScale, const std::u32string& label, float textSize, bool pressed, bool primaryBig = false, bool focused = false);

// Draws a symmetrical heavy-rust raised steel plate button with cast drop shadow and dead-center typography.
void muiSkinDrawIndustrialButton(const MuiRect& rect, float dpScale, const std::u32string& label, float textSize, MuiButtonStyle style, bool pressed, bool focused = false);

// Draws a mechanical metal toggle switch with status LED.
void muiSkinDrawToggleSwitch(const MuiRect& rect, float dpScale, bool on, bool pressed);

// Draws a fixed-aspect 7-segment LED digital counter inside a smoked-glass trough housing.
void muiSkinDrawLedNumber(const MuiRect& rect, float dpScale, const std::string& text, bool red = false);

// Draws wasteland amber-gold corner lock-on brackets with breathing glow.
void muiSkinDrawFocusBrackets(const MuiRect& rect, float dpScale, unsigned int nowMs);

// Heavy-rust Pip-Boy 2000 modular hardware drawing helpers:
void muiSkinDrawSlot(const MuiRect& rect, float dpScale, bool active, bool pressed = false);
void muiSkinDrawTooltipFrame(const MuiRect& rect, float dpScale);
void muiSkinDrawLedHousing(const MuiRect& rect, float dpScale);
void muiSkinDrawApBar(const MuiRect& rect, float dpScale, int currentAp, int maxAp);
void muiSkinDrawDrawerHandle(const MuiRect& rect, float dpScale, bool open, bool pressed);
void muiSkinDrawFoldLatch(const MuiRect& rect, float dpScale, bool expanded, bool ledLit, bool pressed);
void muiSkinDrawVaultDial(const MuiRect& bounds);
void muiSkinDrawSpeakerVent(const MuiRect& bounds);
void muiSkinDrawSwapLever(const MuiRect& bounds, float dpScale, bool pressed);
void muiSkinDrawTogglePlate(const MuiRect& bounds, float dpScale, bool pressed);
void muiSkinDrawCircularRadarBezel(const MuiRect& bounds, float dpScale);

// Plays the classic mechanical button click sound.
void muiSkinPlayButtonSound(bool bigRed = false);

} // namespace fallout

#endif /* FALLOUT_MUI_SKIN_H_ */
