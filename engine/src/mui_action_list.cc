#include "mui_screens.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "hud_layout.h"
#include "mui_skin.h"
#include "object.h"
#include "svga.h"
#include "touch_hud.h"
#include "world_view.h"

namespace fallout {

namespace {

    bool intersects(const MuiRect& a, const MuiRect& b)
    {
        return a.x < b.right() && b.x < a.right() && a.y < b.bottom() && b.y < a.bottom();
    }

    // Popup list of actions, see `muiShowActionList`.
    class ActionListScreen : public MuiScreen {
    public:
        ActionListScreen()
        {
            modal = true;
        }

        bool isActive() override
        {
            if (open && keepOpen && !keepOpen()) {
                open = false;
                if (blocking) {
                    finished = true;
                }
            }
            return open;
        }

        void back() override
        {
            close(-1);
        }

        void build(MuiContext& ui) override;

        bool open = false;
        std::string id;
        std::vector<MuiActionItem> items;
        MuiRect anchor;
        MuiRect avoid;
        std::function<void(int)> onChoose;
        std::function<bool()> keepOpen;

        // Synchronous use (`muiChooseAction`): the chosen index, -1.
        bool blocking = false;
        int result = -1;

        void close(int chosen)
        {
            open = false;
            result = chosen;
            if (blocking) {
                finished = true;
            }
        }
    };

    ActionListScreen gActionListScreen;

    void ActionListScreen::build(MuiContext& ui)
    {
        const MuiTheme& theme = muiTheme();
        const bool retro = muiSkinIsRetroTheme();

        float rowHeight = ui.dp(44.0f);
        float iconSize = ui.dp(20.0f);
        float padding = ui.dp(12.0f);
        float textSize = ui.dp(retro ? 15.5f : 15.0f);
        float insetX = ui.dp(retro ? 15.0f : 6.0f);
        float insetY = ui.dp(retro ? 15.0f : 6.0f);
        float rowGap = retro ? ui.dp(4.0f) : 0.0f;

        float labelWidth = 0.0f;
        float detailWidth = 0.0f;
        for (const MuiActionItem& item : items) {
            labelWidth = std::max(labelWidth, muiTextWidth(item.label, textSize));
            detailWidth = std::max(detailWidth, muiTextWidth(item.detail, textSize));
        }
        if (detailWidth > 0.0f) {
            labelWidth += padding + detailWidth + (retro ? ui.dp(14.0f) : 0.0f);
        }

        MuiRect safe = ui.safeRect();
        float width = std::clamp(insetX * 2.0f + padding + iconSize + padding + labelWidth + padding, ui.dp(retro ? 210.0f : 180.0f), safe.w * 0.6f);

        // Rows get a bit lower to fit all of them (skills), then it scrolls.
        float maxHeight = safe.h - ui.dp(16.0f);
        float totalGaps = items.size() > 1 ? (items.size() - 1) * rowGap : 0.0f;
        if (!items.empty()) {
            rowHeight = std::clamp((maxHeight - insetY * 2.0f - totalGaps) / items.size(), ui.dp(36.0f), rowHeight);
        }
        float contentHeight = items.size() * rowHeight + totalGaps;
        float height = std::min(contentHeight + insetY * 2.0f, maxHeight);

        MuiRect panel = muiPlacePopup(ui, anchor, avoid, width, height);
        float appear = ui.appear();
        Uint8 alpha = static_cast<Uint8>(255 * std::min(appear * 1.5f, 1.0f));
        float prevLayerAlpha = muiLayerAlpha();

        if (retro) {
            muiSetLayerAlpha(prevLayerAlpha * (static_cast<float>(alpha) / 255.0f));
            muiSkinDrawCastShadow(panel, ui.pixelsPerDp, 1.25f, 4.0f);
            muiSkinDrawMetalPanel(panel, ui.pixelsPerDp, true, false);
            MuiRect crtWell = panel.inset(insetX - ui.dp(4.0f), insetY - ui.dp(4.0f));
            muiSkinDrawCrtPanel(crtWell, ui.pixelsPerDp, true);
        } else {
            muiFillRoundRect(panel, ui.dp(theme.radius), theme.panel.withAlpha(alpha));
            muiStrokeRoundRect(panel, ui.dp(theme.radius), ui.dp(theme.borderWidth), theme.accent.withAlpha(alpha));
        }
        ui.region(panel);

        MuiRect area = panel.inset(0.0f, insetY);
        float offset = ui.scroll(id + ".scroll", area, contentHeight);
        bool scrolling = ui.isScrolling(id + ".scroll");

        int chosen = -1;
        muiPushClip(area);
        for (int index = 0; index < static_cast<int>(items.size()); index++) {
            MuiRect row = { area.x + insetX, area.y - offset + index * (rowHeight + rowGap), area.w - insetX * 2.0f, rowHeight };
            if (row.bottom() < area.y || row.y > area.bottom()) {
                continue;
            }

            bool enabled = items[index].enabled;
            bool pressed;
            bool tapped = ui.touchable(id + ".scroll." + std::to_string(index), row, &pressed) && enabled;
            pressed = pressed && enabled;
            ui.mark(id + "." + std::to_string(index), row);

            if (retro) {
                muiSkinDrawIndustrialButton(
                    row,
                    ui.pixelsPerDp,
                    U"",
                    0.0f,
                    pressed ? MuiButtonStyle::AccentBorder : MuiButtonStyle::Normal,
                    pressed,
                    false);
                if (!enabled) {
                    muiFillRect(row, muiRgb(0x000000, 110));
                }

                float sink = pressed ? ui.dp(1.0f) : 0.0f;
                MuiColor iconCol = pressed ? kSkinFocusGold : (enabled ? kSkinAmber : muiSkinPalette().textMuted);
                MuiColor lblCol = pressed ? kSkinFocusGold : (enabled ? kSkinCrtGreenBright : muiSkinPalette().textMuted);
                muiDrawIcon(items[index].icon, row.x + padding + iconSize * 0.5f, row.centerY() + sink, iconSize, iconCol);

                float rightPad = padding;
                if (!items[index].detail.empty()) {
                    float badgeW = std::max(muiTextWidth(items[index].detail, ui.dp(13.5f)) + ui.dp(14.0f), ui.dp(46.0f));
                    float badgeH = std::min(row.h - ui.dp(10.0f), ui.dp(24.0f));
                    MuiRect badgeR = { row.right() - padding - badgeW, row.centerY() - badgeH * 0.5f + sink, badgeW, badgeH };
                    muiSkinDrawSlot(badgeR, ui.pixelsPerDp, pressed, pressed);
                    muiDrawTextAligned(items[index].detail, badgeR, ui.dp(13.0f), pressed ? kSkinFocusGold : kSkinAmber, MuiAlign::Center, MuiAlign::Center);
                    rightPad = padding + badgeW + ui.dp(8.0f);
                }

                MuiRect label = {
                    row.x + padding + iconSize + padding * 0.85f,
                    row.y + sink,
                    std::max(row.w - padding - iconSize - padding * 0.85f - rightPad, ui.dp(32.0f)),
                    row.h,
                };
                muiDrawTextAligned(items[index].label, label, muiFitTextSize(items[index].label, label.w, textSize, ui.dp(12.0f)), lblCol, MuiAlign::Start, MuiAlign::Center);
            } else {
                if (pressed) {
                    muiFillRoundRect(row, ui.dp(6.0f), theme.buttonPressed.withAlpha(alpha));
                }
                if (index > 0) {
                    muiFillRect({ row.x + padding, row.y, row.w - padding * 2.0f, ui.dp(1.0f) }, theme.panelBorder.withAlpha(alpha));
                }

                MuiColor color = pressed ? theme.buttonText : (enabled ? theme.accent : theme.textDim);
                muiDrawIcon(items[index].icon, row.x + padding + iconSize / 2.0f, row.centerY(), iconSize, color.withAlpha(alpha));
                MuiRect label = { row.x + padding + iconSize + padding, row.y, row.right() - row.x - padding * 3.0f - iconSize, row.h };
                muiDrawTextAligned(items[index].label, label, textSize, (pressed ? theme.buttonText : (enabled ? theme.text : theme.textDim)).withAlpha(alpha), MuiAlign::Start, MuiAlign::Center);
                if (!items[index].detail.empty()) {
                    muiDrawTextAligned(items[index].detail, label, textSize, (pressed ? theme.buttonText : theme.textDim).withAlpha(alpha), MuiAlign::End, MuiAlign::Center);
                }
            }

            if (tapped && !scrolling) {
                chosen = index;
            }
        }
        muiPopClip();

        if (retro) {
            muiSetLayerAlpha(prevLayerAlpha);
        }

        if (chosen != -1) {
            auto callback = onChoose;
            close(chosen);
            if (callback) {
                callback(chosen);
            }
        } else if (ui.tappedOutside(panel)) {
            close(-1);
        }
    }

} // namespace

// Right of the anchor, left of it, below, above: the first one inside the
// screen which doesn't cover what the popup is for.
MuiRect muiPlacePopup(MuiContext& ui, const MuiRect& anchor, const MuiRect& avoid, float width, float height)
{
    MuiRect safe = ui.safeRect().inset(ui.dp(8.0f));
    float gap = ui.dp(8.0f);

    auto clampX = [&](float x) { return std::clamp(x, safe.x, std::max(safe.right() - width, safe.x)); };
    auto clampY = [&](float y) { return std::clamp(y, safe.y, std::max(safe.bottom() - height, safe.y)); };

    const MuiRect candidates[4] = {
        { anchor.right() + gap, clampY(anchor.centerY() - height / 2.0f), width, height },
        { anchor.x - gap - width, clampY(anchor.centerY() - height / 2.0f), width, height },
        { clampX(anchor.centerX() - width / 2.0f), anchor.bottom() + gap, width, height },
        { clampX(anchor.centerX() - width / 2.0f), anchor.y - gap - height, width, height },
    };

    auto inside = [&](const MuiRect& rect) {
        return rect.x >= safe.x && rect.right() <= safe.right() && rect.y >= safe.y && rect.bottom() <= safe.bottom();
    };

    for (const MuiRect& rect : candidates) {
        if (inside(rect) && !intersects(rect, avoid)) {
            return rect;
        }
    }

    for (const MuiRect& rect : candidates) {
        if (inside(rect)) {
            return rect;
        }
    }

    return { clampX(candidates[0].x), clampY(candidates[0].y), width, height };
}

bool muiObjectRect(Object* object, MuiRect* rect)
{
    if (object == nullptr) {
        return false;
    }

    Rect world;
    objectGetRect(object, &world);

    int left;
    int top;
    int right;
    int bottom;
    worldViewWorldToScreen(world.left, world.top, &left, &top);
    worldViewWorldToScreen(world.right, world.bottom, &right, &bottom);

    int outputWidth = 0;
    int outputHeight = 0;
    if (gSdlRenderer == nullptr || SDL_GetRendererOutputSize(gSdlRenderer, &outputWidth, &outputHeight) != 0 || screenGetWidth() <= 0) {
        return false;
    }

    float scale = static_cast<float>(outputWidth) / screenGetWidth();
    *rect = { left * scale, top * scale, (right - left + 1) * scale, (bottom - top + 1) * scale };
    return true;
}

void muiPopupAnchor(Object* target, HudElementId fallback, MuiRect* anchor, MuiRect* avoid)
{
    MuiRect rect;
    if (muiObjectRect(target, &rect) || touchHudGetElementRect(fallback, &rect)) {
        *anchor = rect;
        *avoid = rect;
        return;
    }

    *anchor = MuiRect();
    *avoid = MuiRect();
}

int muiChooseAction(const std::string& id, const std::vector<MuiActionItem>& items, const MuiRect& anchor, const MuiRect& avoid)
{
    ActionListScreen screen;
    screen.id = id;
    screen.items = items;
    screen.anchor = anchor;
    screen.avoid = avoid;
    screen.onChoose = nullptr;
    screen.keepOpen = nullptr;
    screen.blocking = true;
    screen.result = -1;
    screen.open = true;

    muiRunModal(&screen);

    screen.blocking = false;
    screen.open = false;
    return screen.result;
}

void muiShowActionList(const std::string& id, const std::vector<MuiActionItem>& items, const MuiRect& anchor, const MuiRect& avoid, std::function<void(int)> onChoose, std::function<bool()> keepOpen)
{
    ActionListScreen& screen = gActionListScreen;
    screen.blocking = false;
    screen.id = id;
    screen.items = items;
    screen.anchor = anchor;
    screen.avoid = avoid;
    screen.onChoose = std::move(onChoose);
    screen.keepOpen = std::move(keepOpen);
    screen.open = true;

    // On top of the screen it was opened from.
    muiPush(&screen);
}

void muiCloseActionList()
{
    // A blocking list returns "nothing chosen".
    gActionListScreen.close(-1);
}

bool muiIsActionListOpen(const std::string& id)
{
    return gActionListScreen.open && gActionListScreen.id == id;
}

} // namespace fallout
