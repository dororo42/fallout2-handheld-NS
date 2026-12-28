#ifndef FALLOUT_MUI_DISCLOSURE_H_
#define FALLOUT_MUI_DISCLOSURE_H_

#include <string>
#include <vector>

#include "mui.h"
#include "mui_draw.h"

namespace fallout {

// Three target device form factors driving Progressive Disclosure ergonomics:
// - Handheld: gamepad-first, >90% open viewport, minimal edge telemetry & brass radial.
// - Phone: touch-first thumb arcs, left-edge slide-out mechanical utility drawer, long-press CRT tooltips.
// - Tablet: reimagined 1998 Fallout 2 centered bottom steel console + foldable micro-log & sidecar drawer.
enum class UiFormFactor : int {
    Handheld = 0,
    Phone = 1,
    Tablet = 2,
};

// Pure-math form-factor resolver (unit-testable).
// [settingMode]: 0=Auto, 1=Handheld, 2=Phone, 3=Tablet.
UiFormFactor muiResolveFormFactor(int settingMode, float shortSideDp, float aspectRatio, bool gamepadActive);

// Resolves active form factor from live display metrics, controller activity, and settings.
UiFormFactor muiCurrentFormFactor();

// Pure-math damped slide animation progress in [0..1] (instant when reduceMotion is true).
float muiDisclosureSlideProgress(bool open, unsigned int toggleTimeMs, unsigned int nowMs, bool reduceMotion, unsigned int durationMs = 165);

// Draws a riveted heavy-rust CRT Tooltip popover automatically clamped within safe bounds,
// positioned above [anchor] in the lower half of the screen and below in the upper half.
void muiDisclosureDrawTooltip(
    MuiContext& ui,
    const MuiRect& anchor,
    const std::u32string& title,
    const std::vector<std::u32string>& lines);

// Draws a collapsible antique-brass accordion bar (`label ▾` / `label ▴`).
// Returns true on tap so the caller can toggle its expanded state.
bool muiDisclosureAccordionBar(
    MuiContext& ui,
    const std::string& id,
    const MuiRect& rect,
    const std::u32string& label,
    bool expanded);

// Draws a compact Pip-Boy fold-tab latch (e.g. `▲ 日志`, `▸ 辅助`, corner radar latch).
// Returns true on tap.
bool muiDisclosureFoldLatch(
    MuiContext& ui,
    const std::string& id,
    const MuiRect& rect,
    const std::u32string& label,
    bool expanded,
    bool ledLit);

// Draws the vertical knurled rusty-brass left-edge drawer pull-handle with enlarged touch hit-slop.
// Returns true on tap.
bool muiDisclosureDrawerHandle(
    MuiContext& ui,
    const std::string& id,
    const MuiRect& rect,
    bool open);

} // namespace fallout

#endif /* FALLOUT_MUI_DISCLOSURE_H_ */
