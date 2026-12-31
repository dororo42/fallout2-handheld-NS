#include "touch_hud.h"

#include <string.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <deque>
#include <string>
#include <unordered_map>
#include <vector>

#include "actions.h"
#include "animation.h"
#include "art.h"
#include "combat.h"
#include "combat_tactics.h"
#include "combat_tactics_logic.h"
#include "critter.h"
#include "dbox.h"
#include "display_monitor.h"
#include "exploration_ux.h"
#include "game.h"
#include "game_charset.h"
#include "game_commands.h"
#include "game_mouse.h"
#include "game_sound.h"
#include "gamepad_input.h"
#include "input.h"
#include "interface.h"
#include "inventory.h"
#include "item.h"
#include "kb.h"
#include "map.h"
#include "map_defs.h"
#include "message.h"
#include "movie.h"
#include "mui.h"
#include "mui_disclosure.h"
#include "mui_focus.h"
#include "mui_icons.h"
#include "mui_notify.h"
#include "mui_radial.h"
#include "mui_retro_atlas.h"
#include "mui_screens.h"
#include "mui_skin.h"
#include "object.h"
#include "party_member.h"
#include "pipboy.h"
#include "preferences.h"
#include "proto.h"
#include "proto_instance.h"
#include "proto_types.h"
#include "quest_guidance.h"
#include "settings.h"
#include "sfall_ini.h"
#include "sfall_kb_helpers.h"
#include "skill.h"
#include "stat.h"
#include "svga.h"
#include "tactical_view.h"
#include "tile.h"
#include "touch_controls.h"
#include "window_manager.h"

namespace fallout {

namespace {

    // HUD's own actions (`GameCommandType::Hud`; other buttons post the
    // game's commands, the same as the original bar buttons). Taps become
    // commands, so actions run in the game loop, not while drawing.
    constexpr int kEventQuickLoad = 1;
    constexpr int kEventHighlight = 2;
    constexpr int kEventCancelTarget = 3;
    constexpr int kEventTacticalView = 4;
    constexpr int kEventControlCenter = 5;
    constexpr int kEventQuickMeds = 6;
    constexpr int kEventAreaInfo = 7;
    constexpr int kEventOpenSystemRadial = 8;
    constexpr int kEventOpenTacticalRadial = 9;
    constexpr int kEventSearchPulse = 10;
    constexpr int kEventSwitchLoadout = 11;
    constexpr int kEventQuestLog = 12;
    // Attack mode chip `index` - `kEventModeBase + index`.
    constexpr int kEventModeBase = 100;
    // Custom pinned wheel slot `index` - `kEventPinnedWheelBase + index`.
    constexpr int kEventPinnedWheelBase = 200;

    // Highlight follows dude's line of sight (the mod updates every 10
    // frames while its key is held).
    constexpr unsigned int kHighlightRefreshMs = 250;
    constexpr size_t kMessagesCapacity = 100;

    // Game modes of screens covering the map, HUD hides under them. "Use
    // item on" is a small panel next to the target in the mobile UI, the
    // map stays visible (like with the skills list).
    constexpr int kScreenGameModes = ~(GameMode::kCombat | GameMode::kPlayerTurn | GameMode::kSpecial | GameMode::kUseOn);

    // Texts in `game\ce.msg` (localized with game data), with English
    // fallbacks for data without them.
    struct HudText {
        int id;
        const char* fallback;
    };

    constexpr HudText kTextQuickLoadConfirm = { 116, "Load current session save?" };
    constexpr HudText kTextStartCombat = { 390, "Start combat" };
    constexpr HudText kTextReload = { 391, "Reload" };
    constexpr HudText kTextUse = { 392, "Use" };

    struct ElementInfo {
        GameCommand command;
        MuiIcon icon;
        // Shown on long press, and next to the icon on wide buttons.
        HudText name;
    };

    constexpr HudText kNoText = { -1, "" };

    // Indexed by `HudElementId`.
    const ElementInfo kElementInfos[static_cast<int>(HudElementId::Count)] = {
        { { GameCommandType::Menu }, MuiIcon::Menu, { 100, "Menu" } }, // Menu
        { { GameCommandType::QuickSave }, MuiIcon::QuickSave, { 101, "Quick save" } }, // QuickSave (game's quick save)
        { { GameCommandType::Hud, kEventQuickLoad }, MuiIcon::QuickLoad, { 102, "Quick load" } }, // QuickLoad
        { { GameCommandType::Inventory }, MuiIcon::Inventory, { 103, "Inventory" } }, // Inventory
        { { GameCommandType::Character }, MuiIcon::Character, { 104, "Character" } }, // Character
        { { GameCommandType::Pipboy }, MuiIcon::Pipboy, { 105, "Pip-Boy" } }, // Pipboy
        { { GameCommandType::Automap }, MuiIcon::Map, { 106, "Map" } }, // Map
        { { GameCommandType::Skilldex }, MuiIcon::Skills, { 107, "Skills" } }, // Skills
        { { GameCommandType::Hud, kEventHighlight }, MuiIcon::Highlight, { 108, "Highlight items" } }, // Highlight
        { { GameCommandType::Sneak }, MuiIcon::Sneak, { 109, "Sneak" } }, // Sneak
        { {}, MuiIcon::Log, { 110, "Messages" } }, // Log (HUD state only)
        { { GameCommandType::EndTurn }, MuiIcon::EndTurn, { 111, "END TURN" } }, // EndTurn
        { { GameCommandType::EndCombat }, MuiIcon::EndCombat, { 112, "END COMBAT" } }, // EndCombat
        { {}, MuiIcon::Count, kNoText }, // Status
        { {}, MuiIcon::Count, kNoText }, // Modes
        { {}, MuiIcon::Count, kNoText }, // HandLeft
        { {}, MuiIcon::Count, kNoText }, // HandRight
        { {}, MuiIcon::Count, kNoText }, // Indicators
        { {}, MuiIcon::PartyOrders, { 160, "Party orders" } }, // PartyOrders (HUD state only)
        { { GameCommandType::Hud, kEventTacticalView }, MuiIcon::TacticalView, { 373, "Tactical view" } }, // TacticalView
        { {}, MuiIcon::Target, { 1753, "Auto-Combat (tap to toggle, B to stop)" } }, // AutoCombat
        { {}, MuiIcon::Count, kNoText }, // StatusCapsule
        { { GameCommandType::Hud, kEventOpenSystemRadial }, MuiIcon::Menu, { 1305, "System Wheel" } }, // RadialSystem
        { { GameCommandType::Hud, kEventOpenTacticalRadial }, MuiIcon::Target, { 1306, "Tactics Wheel" } }, // RadialTactical
        { {}, MuiIcon::Count, kNoText }, // GamepadHints
    };
    static_assert(sizeof(kElementInfos) / sizeof(kElementInfos[0]) == static_cast<size_t>(HudElementId::Count), "kElementInfos count mismatch");

    // Orders of the Party Orders mod: the button presses the mod's hotkeys
    // from its ini (DirectInput codes, "35" or "48+29").
    struct PartyOrder {
        const char* iniKey;
        MuiIcon icon;
        HudText name;
    };

    const PartyOrder kPartyOrders[] = {
        { "SETTINGS|HolsterOrderKey", MuiIcon::Holster, { 161, "Holster weapons" } },
        { "SETTINGS|HealingOrderKey", MuiIcon::Stimpak, { 162, "Heal yourselves" } },
        { "SETTINGS|LootingOrderKey", MuiIcon::Inventory, { 163, "Loot bodies" } },
        { "SETTINGS|RegroupOrderKey", MuiIcon::Regroup, { 164, "Regroup" } },
        { "SETTINGS|SpreadOrderKey", MuiIcon::Spread, { 165, "Spread out" } },
        { "SETTINGS|PickUpKey", MuiIcon::Use, { 166, "Pick up items" } },
        { "SETTINGS|SwitchKey", MuiIcon::AutoLoot, { 167, "Auto loot by you" } },
        { "BURST_CONTROL|burst_key", MuiIcon::Burst, { 168, "Burst fire" } },
        { "SETTINGS|AmmoTypeOrderKey", MuiIcon::Reload, { 169, "Switch ammo type" } },
    };

    struct AvailableOrder {
        const PartyOrder* order;
        std::vector<int> keys;
    };

    // Names of item actions, the same as the text art of the item button.
    struct ActionName {
        InterfaceFrameId frameId;
        HudText text;
    };

    const ActionName kActionNames[] = {
        { InterfaceFrameId::SingleText, { 124, "SINGLE" } },
        { InterfaceFrameId::BurstText, { 125, "BURST" } },
        { InterfaceFrameId::ThrustText, { 126, "THRUST" } },
        { InterfaceFrameId::SwingText, { 127, "SWING" } },
        { InterfaceFrameId::ThrowText, { 128, "THROW" } },
        { InterfaceFrameId::PunchText, { 129, "PUNCH" } },
        { InterfaceFrameId::KickText, { 130, "KICK" } },
        { InterfaceFrameId::ReloadText, { 131, "RELOAD" } },
        { InterfaceFrameId::UseText, { 132, "USE" } },
        { InterfaceFrameId::UseOnText, { 133, "USE ON" } },
        // Unarmed specials without "punch" / "kick": the hand tells it.
        { InterfaceFrameId::StrongPunch, { 134, "STRONG" } },
        { InterfaceFrameId::HammerPunch, { 135, "HAMMER" } },
        { InterfaceFrameId::LightningPunch, { 136, "HAYMAKER" } },
        { InterfaceFrameId::ChopPunch, { 137, "JAB" } },
        { InterfaceFrameId::DragonPunch, { 138, "PALM STRIKE" } },
        { InterfaceFrameId::ForcePunch, { 139, "PIERCING" } },
        { InterfaceFrameId::StrongKick, { 140, "STRONG" } },
        { InterfaceFrameId::SnapKick, { 141, "SNAP" } },
        { InterfaceFrameId::RoundhouseKick, { 142, "POWER" } },
        { InterfaceFrameId::HipKick, { 143, "HIP" } },
        { InterfaceFrameId::JumpKick, { 144, "HOOK" } },
        { InterfaceFrameId::DeathBlossomKick, { 145, "PIERCING" } },
    };

    enum class ButtonLook {
        Normal,
        Active,
        Disabled,
    };

    struct ModeChip {
        InterfaceItemAction action;
        MuiRect rect;
    };

    class HudScreen : public MuiScreen {
    public:
        HudScreen()
        {
            modal = false;
        }

        void build(MuiContext& ui) override;
        bool isActive() override;
        void back() override;
    };

    class VanillaModalBackScreen : public MuiScreen {
    public:
        VanillaModalBackScreen()
        {
            modal = false;
        }

        void build(MuiContext& ui) override;
        bool isActive() override;
        void back() override;
    };

    HudScreen gHudScreen;
    VanillaModalBackScreen gVanillaModalBackScreen;

    bool gInitialized = false;
    bool gVisible = false;
    bool gEnabled = true;
    bool gTickerAdded = false;

    bool gCombatButtonsVisible = false;
    // What ending combat would do, as of the player's turn (kept while the
    // others act, the buttons dimmed): which of End Turn and End Combat
    // show (`[enhancements] combat_end_buttons_by_situation`).
    CombatEndOutlook gCombatEndOutlook = CombatEndOutlook::Refused;
    bool gCombatButtonsEnabled = false;

    int gActionPoints = 0;
    int gBonusActionPoints = 0;
    int gMaxActionPoints = 10;

    bool gHighlightActive = false;
    unsigned int gHighlightTime = 0;

    // Name and rich details of the button held down (long press), drawn over everything.
    std::string gTooltipWidget;
    MuiRect gTooltipAnchor;
    std::u32string gTooltipText;
    std::vector<std::u32string> gTooltipLines;
    bool gTooltipVisible = false;

    // Progressive Disclosure state for RetroAuthentic three-device HUD.
    bool gUtilityDrawerOpen = false;
    unsigned int gUtilityDrawerToggleMs = 0;
    bool gCombatOverflowOpen = false;
    unsigned int gCombatOverflowToggleMs = 0;
    bool gVitalsTooltipOpen = false;

    std::vector<InterfaceIndicator> gIndicators;

    std::deque<std::string> gMessages;
    bool gLogOpen = false;
    bool gLogScrollToEnd = false;

    std::vector<ModeChip> gModeChips;
    // Selected mode and how many there are when last brought into view.
    int gModeShownKey = -1;

    MessageList gMessageList;
    bool gMessageListLoaded = false;

    // Orders with keys, empty without the mod.
    std::vector<AvailableOrder> gPartyOrders;

    // Element rects of the last frame (output pixels) and output width, for
    // tests.
    std::unordered_map<int, MuiRect> gElementRects;
    std::vector<MuiRect> gExtraHudAvoidRects;
    float gOutputWidth = 1.0f;

    // Smooth opacity for touch-only corner buttons when switching between
    // gamepad and touch input.
    float gTouchButtonsAlpha = 1.0f;
    unsigned int gTouchAlphaLastMs = 0;
    EndTurnConfirmState gEndTurnConfirm;
    HudElementId gEndTurnConfirmButton = HudElementId::Count;

    enum RadialSysId {
        kRadialSysInventory = 1,
        kRadialSysCharacter,
        kRadialSysQuestLog,
        kRadialSysPipboy,
        kRadialSysMap,
        kRadialSysSkills,
        kRadialSysQuickSave,
        kRadialSysControlCenter,
    };

    enum RadialTacId {
        kRadialTacAutoCombat = 10,
        kRadialTacQuickMeds,
        kRadialTacSearchPulse,
        kRadialTacSwitchLoadout,
        kRadialTacPinnedBase = 1000,
    };

    const char* text(const HudText& text)
    {
        if (gMessageListLoaded && text.id != -1) {
            MessageListItem item;
            item.num = text.id;
            if (messageListGetItem(&gMessageList, &item)) {
                return item.text;
            }
        }

        return text.fallback;
    }

    std::u32string actionName(const InterfaceFrmId& frmId)
    {
        for (const ActionName& name : kActionNames) {
            if (frmId == InterfaceFrmId(name.frameId)) {
                return muiDecodeGameText(text(name.text));
            }
        }
        return std::u32string();
    }

    // MARK: Fallback: the game's label art

    // A FALLBACK only, not the way modes are named: kActionNames names every
    // label the engine has (`interfaceGetItemActionFrmId`, the same for any
    // mod's weapons). Should the engine get a label kActionNames doesn't
    // know, its chip shows the game's own label art (the text the PC shows
    // on the item button) instead of no name. Remove with its two callers
    // and `Chip::fallbackArt` once not wanted.

    // The art's width at the chip's label height, 0 without the art.
    float fallbackArtWidth(const InterfaceFrmId& frmId, float height)
    {
        int width;
        int artHeight;
        if (muiArtTexture(frmId, 0, &width, &artHeight) == nullptr || artHeight <= 0) {
            return 0.0f;
        }
        return width * height / artHeight;
    }

    void drawFallbackArt(const InterfaceFrmId& frmId, float x, float centerY, float height)
    {
        int width;
        int artHeight;
        SDL_Texture* texture = muiArtTexture(frmId, 0, &width, &artHeight);
        if (texture != nullptr && artHeight > 0) {
            muiDrawTexture(texture, { x, centerY - height / 2.0f, width * height / artHeight, height });
        }
    }

    void sendCommand(const GameCommand& command)
    {
        if (command.type == GameCommandType::None) {
            return;
        }

        _gsound_med_butt_press(-1, 0);
        gameCommandPost(command.type, command.value);
    }

    bool hudVisible()
    {
        return gVisible
            && (GameMode::getCurrentGameMode() & kScreenGameModes) == 0
            && !windowIsModalShown()
            && !muiHidesHud()
            && !mapIsLoading();
    }

    // MARK: Drawing

    void drawPanel(MuiContext& ui, const MuiRect& rect, MuiColor fill, MuiColor border)
    {
        float radius = ui.dp(6.0f);
        muiFillRoundRect(rect, radius, fill);
        muiStrokeRoundRect(rect, radius, ui.dp(1.0f), border);
    }

    // Skill the game waits for a target of (chosen in the skills list),
    // SKILL_INVALID otherwise.
    Skill targetingSkill()
    {
        return gameMouseGetModeSkill(gameMouseGetMode());
    }

    ButtonLook buttonLook(HudElementId id)
    {
        switch (id) {
        case HudElementId::Skills:
            return targetingSkill() != SKILL_INVALID ? ButtonLook::Active : ButtonLook::Normal;
        case HudElementId::Highlight:
            return gHighlightActive ? ButtonLook::Active : ButtonLook::Normal;
        case HudElementId::Sneak:
            return gDude != nullptr && dudeHasState(DUDE_STATE_SNEAKING) ? ButtonLook::Active : ButtonLook::Normal;
        case HudElementId::Log:
            return gLogOpen ? ButtonLook::Active : ButtonLook::Normal;
        case HudElementId::EndTurn:
        case HudElementId::EndCombat:
            return gCombatButtonsEnabled ? ButtonLook::Normal : ButtonLook::Disabled;
        case HudElementId::TacticalView:
            return tacticalViewIsOn() ? ButtonLook::Active : ButtonLook::Normal;
        case HudElementId::AutoCombat:
            return settings.handheld.combat_auto ? ButtonLook::Active : ButtonLook::Normal;
        default:
            return ButtonLook::Normal;
        }
    }

    std::string elementWidgetId(HudElementId id)
    {
        return "hud." + std::to_string(static_cast<int>(id));
    }

    // Text with a dark shadow, readable over item art.
    void drawShadowedText(MuiContext& ui, const std::u32string& label, const MuiRect& rect, float size, MuiColor color, MuiAlign horizontal, MuiAlign vertical)
    {
        float offset = ui.dp(1.0f);
        MuiRect shadowRect = { rect.x + offset, rect.y + offset, rect.w, rect.h };
        muiDrawTextAligned(label, shadowRect, size, muiRgb(0x000000, static_cast<Uint8>(color.a * 0.8f)), horizontal, vertical);
        muiDrawTextAligned(label, rect, size, color, horizontal, vertical);
    }

    // Keys of an order ("35" or "48+29"), empty when the mod or the key is
    // missing.
    std::vector<int> partyOrderKeys(const char* iniKey)
    {
        std::string triplet = std::string("mods\\party_orders.ini|") + iniKey;
        char value[64];
        std::vector<int> keys;
        if (!sfall_ini_get_string(triplet.c_str(), value, sizeof(value))) {
            return keys;
        }

        const char* cursor = value;
        while (*cursor != '\0') {
            char* end;
            long key = strtol(cursor, &end, 10);
            if (end == cursor) {
                break;
            }
            if (key > 0 && key < 256) {
                keys.push_back(static_cast<int>(key));
            }
            cursor = *end == '+' ? end + 1 : end;
        }
        return keys;
    }

    void loadPartyOrders()
    {
        gPartyOrders.clear();
        for (const PartyOrder& order : kPartyOrders) {
            std::vector<int> keys = partyOrderKeys(order.iniKey);
            if (!keys.empty()) {
                gPartyOrders.push_back({ &order, keys });
            }
        }
    }

    // The Party Orders mod is installed and there is someone to order (a
    // living party member on the map).
    bool partyOrdersAvailable()
    {
        if (gPartyOrders.empty() || gDude == nullptr) {
            return false;
        }

        for (Object* member : get_all_party_members_objects(false)) {
            if (member != gDude) {
                return true;
            }
        }
        return false;
    }

    // List of orders next to the button; choosing one presses its hotkey.
    void openPartyOrders(const MuiRect& button)
    {
        if (muiIsActionListOpen("hud.orders")) {
            muiCloseActionList();
            return;
        }

        std::vector<MuiActionItem> items;
        for (const AvailableOrder& order : gPartyOrders) {
            items.push_back({ order.order->icon, muiDecodeGameText(text(order.order->name)) });
        }

        muiShowActionList(
            "hud.orders", items, button, button,
            [](int index) {
                if (!gEnabled || !interfaceBarEnabled()) {
                    return;
                }
                if (index >= 0 && index < static_cast<int>(gPartyOrders.size())) {
                    _gsound_med_butt_press(-1, 0);
                    const std::vector<int>& keys = gPartyOrders[index].keys;
                    sfall_kb_press_hotkey(keys.data(), static_cast<int>(keys.size()));
                }
            },
            []() { return hudVisible() && gEnabled; });
    }

    // While the game waits for a skill's or Use-On item's target: show active action at the top.
    void buildTargetHint(MuiContext& ui)
    {
        Skill skill = targetingSkill();
        int mouseMode = gameMouseGetMode();
        std::u32string name;
        if (skill != SKILL_INVALID) {
            name = muiDecodeGameText(skillGetName(skill));
        } else if (mouseMode == GAME_MOUSE_MODE_USE_CROSSHAIR) {
            Object* item = nullptr;
            if (interfaceGetActiveItem(&item) != -1 && item != nullptr) {
                name = muiDecodeGameText(itemGetName(item));
            } else {
                name = muiDecodeGameText(text({ 1324, "Use Item" }));
            }
        } else {
            return;
        }

        const MuiTheme& theme = muiTheme();
        float size = ui.dp(14.0f);
        float iconSize = ui.dp(18.0f);
        float padding = ui.dp(10.0f);
        float width = padding + iconSize + ui.dp(8.0f) + muiTextWidth(name, size) + padding;
        float height = ui.dp(30.0f);
        MuiRect safe = ui.safeRect();
        MuiRect hint = { safe.centerX() - width / 2.0f, safe.y + ui.dp(38.0f), width, height };
        bool pressed = false;
        bool tapped = ui.touchable("hud.target_hint", hint, &pressed);
        muiFillRoundRect(hint, ui.dp(6.0f), pressed ? theme.buttonPressed : muiSkinPalette().crtBg.withAlpha(205));
        muiStrokeRoundRect(hint, ui.dp(6.0f), ui.dp(1.2f), theme.accent);
        muiDrawIcon(MuiIcon::Target, hint.x + padding + iconSize / 2.0f, hint.centerY(), iconSize, theme.accent);
        muiDrawTextAligned(name, { hint.x + padding + iconSize + ui.dp(8.0f), hint.y, width, hint.h }, size, theme.text, MuiAlign::Start, MuiAlign::Center);
        if (tapped && gEnabled) {
            sendCommand({ GameCommandType::Hud, kEventCancelTarget });
        }
    }

    void drawIconLabelButton(MuiContext& ui, const MuiRect& rect, MuiIcon icon, const std::u32string& label, MuiButtonStyle style, bool pressed)
    {
        const MuiTheme& theme = muiTheme();
        const MuiThemePalette& pal = muiSkinPalette();
        bool skin = muiSkinIsRetroTheme();
        MuiColor textColor = theme.buttonText;

        if (skin) {
            muiSkinDrawIndustrialButton(rect, ui.pixelsPerDp, U"", 0.0f, style, pressed, false);
            if (style == MuiButtonStyle::Danger) {
                textColor = pal.dangerFg;
            } else if (style == MuiButtonStyle::Primary) {
                textColor = pal.warningAccent;
            } else if (style == MuiButtonStyle::AccentBorder) {
                textColor = pal.phosphorBright;
            } else {
                textColor = pal.textPrimary;
            }
        } else {
            MuiColor fill = pressed ? theme.buttonPressed : (style == MuiButtonStyle::Danger ? pal.dangerFill : (style == MuiButtonStyle::Primary ? theme.buttonPrimary : theme.button));
            MuiColor border = style == MuiButtonStyle::Danger ? pal.dangerBorder : (pressed || style == MuiButtonStyle::AccentBorder ? theme.accent : theme.buttonBorder);
            textColor = style == MuiButtonStyle::Danger ? pal.dangerFg : (style == MuiButtonStyle::Primary && !pressed ? theme.buttonPrimaryText : theme.accent);
            muiFillRoundRect(rect, ui.dp(theme.radius), fill);
            muiStrokeRoundRect(rect, ui.dp(theme.radius), ui.dp(1.5f), border);
        }

        float sink = (skin && pressed) ? ui.dp(1.0f) : 0.0f;
        float iconSize = std::min(rect.h * 0.38f, ui.dp(15.0f));
        float iconGap = ui.dp(6.0f);
        float maxTextW = std::max(rect.w - iconSize - iconGap - ui.dp(16.0f), ui.dp(24.0f));
        float textSize = muiFitTextSize(label, maxTextW, ui.dp(14.0f), ui.dp(10.0f));
        float textW = std::min(muiTextWidth(label, textSize), maxTextW);
        float totalW = iconSize + iconGap + textW;
        float startX = rect.centerX() - totalW * 0.5f;

        muiDrawIcon(icon, startX + iconSize * 0.5f, rect.centerY() + sink, iconSize, textColor);
        MuiRect textRect = { startX + iconSize + iconGap, rect.y + sink, textW, rect.h };
        muiPushClip(textRect);
        muiDrawTextAligned(label, textRect, textSize, textColor, MuiAlign::Start, MuiAlign::Center);
        muiPopClip();
    }

    void buildCancelTargetingButton(MuiContext& ui, float leftBound, float rightBound)
    {
        std::u32string label = muiDecodeGameText(text({ 1309, "Cancel" }));
        MuiRect safe = ui.safeRect();
        float btnH = ui.dp(44.0f);
        float minW = ui.dp(104.0f);
        float textSize = ui.dp(14.0f);
        float iconSize = ui.dp(15.0f);
        float btnW = std::max(minW, muiTextWidth(label, textSize) + iconSize + ui.dp(36.0f));
        if (rightBound > leftBound + ui.dp(48.0f)) {
            btnW = std::min(btnW, rightBound - leftBound);
        }
        float btnX = (rightBound > leftBound + btnW)
            ? std::clamp(safe.centerX() - btnW * 0.5f, leftBound, rightBound - btnW)
            : (safe.centerX() - btnW * 0.5f);
        MuiRect rect = { btnX, safe.bottom() - ui.dp(6.0f) - btnH, btnW, btnH };

        bool pressed = false;
        bool tapped = ui.touchable("hud.cancel_target", rect, &pressed);
        drawIconLabelButton(ui, rect, MuiIcon::Cancel, label, MuiButtonStyle::Danger, pressed);

        if (tapped && gEnabled) {
            sendCommand({ GameCommandType::Hud, kEventCancelTarget });
        }
    }

    // Long press on a button shows its name/details instead of acting.
    void updateTooltip(MuiContext& ui, const std::string& widget, const MuiRect& rect, bool pressed, bool longPressed, const std::u32string& name, const std::vector<std::u32string>& extraLines = {})
    {
        if (longPressed) {
            gTooltipWidget = widget;
        }

        if (gTooltipWidget != widget) {
            return;
        }

        if (!ui.pointerDown()) {
            gTooltipWidget.clear();
        } else if (pressed) {
            gTooltipAnchor = rect;
            gTooltipText = name;
            gTooltipLines = extraLines;
            gTooltipVisible = true;
        }
    }

    void buildTooltip(MuiContext& ui)
    {
        if (!gTooltipVisible) {
            return;
        }

        if (muiSkinIsRetroTheme()) {
            muiDisclosureDrawTooltip(ui, gTooltipAnchor, gTooltipText, gTooltipLines);
            return;
        }

        const MuiTheme& theme = muiTheme();
        float size = ui.dp(14.0f);
        float padding = ui.dp(10.0f);
        float gap = ui.dp(8.0f);
        MuiRect safe = ui.safeRect();
        float width = std::min(muiTextWidth(gTooltipText, size) + padding * 2.0f, safe.w);
        float height = muiLineHeight(size) + padding;

        float y = gTooltipAnchor.centerY() < safe.centerY()
            ? gTooltipAnchor.bottom() + gap
            : gTooltipAnchor.y - gap - height;
        float x = std::clamp(gTooltipAnchor.centerX() - width / 2.0f, safe.x, std::max(safe.x, safe.right() - width));

        MuiRect bubble = { x, y, width, height };
        muiFillRoundRect(bubble, ui.dp(6.0f), theme.panel);
        muiStrokeRoundRect(bubble, ui.dp(6.0f), ui.dp(1.0f), theme.accent);
        muiDrawTextAligned(gTooltipText, bubble, size, theme.text, MuiAlign::Center, MuiAlign::Center);
    }

    // Icon button; wide buttons (end turn, end combat) draw Fallout's red
    // push-button; compact corner buttons draw 1998 cold-rolled steel plates.
    void buildButton(MuiContext& ui, HudElementId id, const MuiRect& rect, bool framed)
    {
        const MuiTheme& theme = muiTheme();
        const ElementInfo& info = kElementInfos[static_cast<int>(id)];
        ButtonLook look = buttonLook(id);
        std::string widget = elementWidgetId(id);

        bool pressed = false;
        bool longPressed = false;
        bool tapped = ui.touchable(widget, rect, &pressed, &longPressed);

        // Allow stopping Auto-Combat immediately on tap or long-press, even mid-animation when !gEnabled.
        if (id == HudElementId::AutoCombat && settings.handheld.combat_auto && (tapped || longPressed)) {
            gEndTurnConfirm.reset();
            gEndTurnConfirmButton = HudElementId::Count;
            gTooltipWidget.clear();
            gTooltipVisible = false;
            muiSkinPlayButtonSound(false);
            settings.handheld.combat_auto = false;
            muiNotify(text(HudText { 1751, "Auto" }), MuiNoticeKind::Log);
            return;
        }

        // Long-pressing the top-right Map button quickly restores/hides the HUD minimap.
        if (id == HudElementId::Map && longPressed && gEnabled && look != ButtonLook::Disabled) {
            gTooltipWidget.clear();
            gTooltipVisible = false;
            _gsound_med_butt_press(-1, 0);
            settings.handheld.hud_minimap = !settings.handheld.hud_minimap;
            settingsSave();
            muiNotify(text(settings.handheld.hud_minimap
                    ? HudText { 1760, "Minimap enabled" }
                    : HudText { 1759, "Minimap hidden (long-press Map button or use Control Center to restore)" }),
                MuiNoticeKind::Log);
            return;
        }

        updateTooltip(ui, widget, rect, pressed, longPressed, muiDecodeGameText(text(info.name)));

        std::u32string inventoryCost;
        bool inventoryBlocked = false;
        bool inventoryHasCost = id == HudElementId::Inventory && muiInventoryCost(&inventoryCost, &inventoryBlocked);
        bool unavailable = (id == HudElementId::Pipboy && pipboyUnavailableReason() != PipboyUnavailable::None) || inventoryBlocked;
        bool focused = muiFocusIsFocused(widget);

        bool isConfirmableEndTurn = (id == HudElementId::EndTurn)
            || (id == HudElementId::EndCombat && settings.enhancements.combat_end_buttons_by_situation && gCombatEndOutlook == CombatEndOutlook::EndsThisRound);
        bool confirmArmed = isConfirmableEndTurn && settings.handheld.end_turn_confirm && !gamepadIsActive() && gEndTurnConfirmButton == id && gEndTurnConfirm.isArmed(ui.now);

        const MuiThemePalette& pal = muiSkinPalette();
        if (id == HudElementId::AutoCombat) {
            bool autoOn = settings.handheld.combat_auto;
            std::u32string label = muiDecodeGameText(text(autoOn ? HudText { 1752, "Auto ON" } : HudText { 1751, "Auto" }));
            MuiButtonStyle style = autoOn ? MuiButtonStyle::AccentBorder : MuiButtonStyle::Normal;
            float sz = muiFitTextSize(label, rect.w - ui.dp(10.0f), ui.dp(11.5f), ui.dp(9.5f));
            muiSkinDrawIndustrialButton(rect, ui.pixelsPerDp, label, sz, style, pressed, focused);
            if (autoOn) {
                float pulse = 0.55f + 0.45f * std::sin(static_cast<float>(ui.now) * 0.012f);
                muiStrokeRoundRect(rect.inset(-ui.dp(1.2f)), ui.dp(5.0f), ui.dp(1.8f), pal.phosphorBright.withAlpha(static_cast<Uint8>(130 + 125 * pulse)));
                muiFillCircle(rect.right() - ui.dp(9.0f), rect.y + ui.dp(8.5f), ui.dp(3.2f), muiRgb(0x10140E, 235));
                muiFillCircle(rect.right() - ui.dp(9.0f), rect.y + ui.dp(8.5f), ui.dp(2.3f), pal.phosphorBright);
            }
        } else if (id == HudElementId::EndTurn || id == HudElementId::EndCombat) {
            std::u32string label = muiDecodeGameText(text(id == HudElementId::EndTurn ? HudText { 1364, "End Turn" } : HudText { 1365, "End Combat" }));
            bool activePress = pressed && look != ButtonLook::Disabled;
            muiSkinDrawRedButton(rect, ui.pixelsPerDp, label, ui.dp(11.5f), activePress || confirmArmed, true, focused || confirmArmed);
            if (confirmArmed) {
                float pulse = 0.55f + 0.45f * std::sin(static_cast<float>(ui.now) * 0.015f);
                muiStrokeRoundRect(rect.inset(-ui.dp(1.5f)), ui.dp(5.0f), ui.dp(2.0f), pal.focusBracket.withAlpha(static_cast<Uint8>(140 + 115 * pulse)));
            }
            if (look == ButtonLook::Disabled) {
                muiFillRect(rect, muiRgb(0x000000, 120));
            }
        } else {
            MuiButtonStyle style = MuiButtonStyle::Normal;
            if (look == ButtonLook::Active) {
                style = MuiButtonStyle::AccentBorder;
            } else if (id == HudElementId::RadialSystem || id == HudElementId::RadialTactical) {
                style = MuiButtonStyle::Primary;
            }
            bool activePress = pressed && look != ButtonLook::Disabled;
            muiSkinDrawIndustrialButton(rect, ui.pixelsPerDp, U"", ui.dp(11.0f), style, activePress, focused);

            MuiColor iconColor = look == ButtonLook::Disabled
                ? theme.textDim
                : (activePress ? pal.warningAccent
                               : (look == ButtonLook::Active ? pal.phosphorBright : pal.textPrimary));
            if (id == HudElementId::RadialSystem || id == HudElementId::RadialTactical) {
                iconColor = activePress ? pal.focusBracket : pal.warningAccent;
            }

            float iconSize = std::min(rect.h * 0.52f, ui.dp(20.0f));
            float sink = activePress ? ui.dp(1.0f) : 0.0f;
            bool drewRetroBtnIcon = false;
            if (muiSkinIsRetroTheme() && id == HudElementId::Menu) {
                float sz = std::min(rect.w, rect.h) * 0.68f;
                drewRetroBtnIcon = muiRetroDrawUiIcon(RetroUiIconId::HudSettings,
                    { rect.centerX() - sz * 0.5f, rect.centerY() - sz * 0.5f + sink, sz, sz },
                    activePress ? MuiColor { 255, 232, 165, 255 } : MuiColor { 242, 236, 222, 255 });
            }
            if (!drewRetroBtnIcon) {
                muiDrawIcon(info.icon, rect.centerX(), rect.centerY() + sink, iconSize, iconColor);
            }

            if (look == ButtonLook::Active) {
                float dotR = ui.dp(2.5f);
                muiFillCircle(rect.right() - ui.dp(9.0f), rect.y + ui.dp(8.5f), dotR + ui.dp(1.0f), muiRgb(0x10140E, 235));
                muiFillCircle(rect.right() - ui.dp(9.0f), rect.y + ui.dp(8.5f), dotR, pal.phosphorPrimary);
            }
        }

        if (unavailable) {
            muiDrawUnavailableOverlay(ui, rect, 4.0f);
        }

        // In combat: what opening the inventory costs (red: not enough).
        if (inventoryHasCost) {
            muiDrawCostBadge(ui, rect, inventoryCost, inventoryBlocked);
        }

        if (!tapped || !gEnabled || look == ButtonLook::Disabled) {
            return;
        }

        if (id == HudElementId::AutoCombat) {
            gEndTurnConfirm.reset();
            gEndTurnConfirmButton = HudElementId::Count;
            muiSkinPlayButtonSound(false);
            settings.handheld.combat_auto = !settings.handheld.combat_auto;
            muiNotify(text(settings.handheld.combat_auto ? HudText { 1752, "Auto ON" } : HudText { 1751, "Auto" }), MuiNoticeKind::Log);
            return;
        }

        if (isConfirmableEndTurn && settings.handheld.end_turn_confirm && !gamepadIsActive()) {
            if (gEndTurnConfirmButton != id) {
                gEndTurnConfirm.reset();
                gEndTurnConfirmButton = id;
            }
            if (!gEndTurnConfirm.armOrConfirm(ui.now)) {
                muiSkinPlayButtonSound(false);
                muiNotify(text({ 1466, "Tap again to End Turn" }), MuiNoticeKind::Warning);
                return;
            }
            gEndTurnConfirmButton = HudElementId::Count;
        } else {
            gEndTurnConfirm.reset();
            gEndTurnConfirmButton = HudElementId::Count;
        }

        if (id == HudElementId::Log) {
            muiSkinPlayButtonSound(false);
            gLogOpen = !gLogOpen;
            gLogScrollToEnd = true;
            return;
        }

        if (id == HudElementId::RadialSystem) {
            touchHudOpenSystemRadial();
            return;
        }

        if (id == HudElementId::RadialTactical) {
            touchHudOpenTacticalRadial();
            return;
        }

        if (id == HudElementId::PartyOrders) {
            muiSkinPlayButtonSound(false);
            openPartyOrders(rect);
            return;
        }

        // End Combat alone: refused (a bystander joins), it ends the turn.
        if (id == HudElementId::EndCombat && settings.enhancements.combat_end_buttons_by_situation && gCombatEndOutlook == CombatEndOutlook::EndsThisRound) {
            sendCommand({ GameCommandType::EndCombat, kGameCommandEndCombatOrTurn });
            return;
        }

        // Skills again while choosing the skill's target: cancel it.
        if (id == HudElementId::Skills && targetingSkill() != SKILL_INVALID) {
            sendCommand({ GameCommandType::Hud, kEventCancelTarget });
            return;
        }

        sendCommand(info.command);
        (void)framed;
    }

    std::u32string numberText(int value)
    {
        return muiDecodeUtf8(std::to_string(value).c_str());
    }

    // Top-left compact wasteland steel status capsule: LED HP / AC + active
    // status badges (SNEAK / POISON / RAD / LEVEL) tucked cleanly underneath.
    void buildStatusCapsule(MuiContext& ui, const MuiRect& rect)
    {
        if (gDude == nullptr) {
            return;
        }

        const MuiThemePalette& pal = muiSkinPalette();
        const bool retro = muiSkinIsRetroTheme();
        gElementRects[static_cast<int>(HudElementId::StatusCapsule)] = rect;
        ui.mark(elementWidgetId(HudElementId::StatusCapsule), rect);
        if (retro) {
            muiSkinDrawCastShadow(rect, ui.pixelsPerDp, 0.9f, 4.0f);
            muiSkinDrawMetalPanel(rect, ui.pixelsPerDp, false, false);
        } else {
            muiSkinDrawSurfacePanel(rect, ui.pixelsPerDp, MuiSurfaceVariant::Card, false);
        }

        int hp = std::max(critterGetHitPoints(gDude), 0);
        int maxHp = std::max(critterGetStat(gDude, STAT_MAXIMUM_HIT_POINTS), 1);
        int ac = critterGetStat(gDude, STAT_ARMOR_CLASS);
        bool lowHp = hp < static_cast<int>(maxHp * 0.25f);

        // Generous inset keeps HP/AC labels and recessed dark-glass readouts 100% clear of the outer bezel.
        MuiRect inner = retro ? rect.inset(ui.dp(13.0f), ui.dp(8.0f)) : rect.inset(ui.dp(6.0f), ui.dp(4.0f));
        float labelW = std::min(ui.dp(19.0f), inner.w * 0.14f);
        float gap = ui.dp(4.0f);
        float acSectionW = std::min(ui.dp(56.0f), inner.w * 0.36f);
        float hpSectionW = std::max(inner.w - acSectionW - ui.dp(8.0f), ui.dp(56.0f));

        auto drawCompactGlassLed = [&](const MuiRect& box, const std::string& val, bool red) {
            if (retro) {
                // Sleek unified recessed smoked-glass readout (eliminates multi-box splicing feel!).
                muiFillRoundRect(box, ui.dp(2.5f), kSkinCrtShadow);
                muiStrokeRoundRect(box, ui.dp(2.5f), ui.dp(1.0f), kSkinSteelLight.withAlpha(155));
                muiFillRect({ box.x + ui.dp(1.0f), box.y + ui.dp(1.0f), box.w - ui.dp(2.0f), ui.dp(1.8f) }, muiRgb(0x000000, 180));
                float textSz = muiFitTextSize(muiDecodeUtf8(val.c_str()), std::max(box.w - ui.dp(6.0f), ui.dp(12.0f)), ui.dp(13.0f), ui.dp(9.5f));
                MuiColor col = red ? pal.dangerBorder : pal.phosphorBright;
                muiDrawTextAligned(muiDecodeUtf8(val.c_str()), box, textSz, col, MuiAlign::Center, MuiAlign::Center);
            } else {
                muiSkinDrawLedNumber(box, ui.pixelsPerDp, val, red);
            }
        };

        float labelSize = ui.dp(10.5f);
        // HP label + readout
        muiDrawTextAligned(U"HP", { inner.x, inner.y, labelW, inner.h }, labelSize, retro ? kSkinBronze : pal.textMuted, MuiAlign::Center, MuiAlign::Center);
        MuiRect hpLed = { inner.x + labelW + gap, inner.y, std::max(hpSectionW - labelW - gap, ui.dp(34.0f)), inner.h };
        std::string hpStr = std::to_string(hp) + "/" + std::to_string(maxHp);
        drawCompactGlassLed(hpLed, hpStr, lowHp);

        // Subtle engraved vertical seam + AC label + readout
        float divX = inner.x + hpSectionW + ui.dp(3.0f);
        muiDrawLine(divX, inner.y + ui.dp(2.0f), divX, inner.bottom() - ui.dp(2.0f), ui.dp(1.0f), pal.divider);
        float acX = divX + ui.dp(4.0f);
        muiDrawTextAligned(U"AC", { acX, inner.y, labelW, inner.h }, labelSize, retro ? kSkinBronze : pal.textMuted, MuiAlign::Center, MuiAlign::Center);
        MuiRect acLed = { acX + labelW + gap, inner.y, std::max(inner.right() - (acX + labelW + gap), ui.dp(24.0f)), inner.h };
        drawCompactGlassLed(acLed, std::to_string(std::max(ac, 0)), false);

        // Compact status pills directly underneath the capsule (Sneak / Poison / Rad / Indicators).
        struct StatusPill {
            std::u32string text;
            MuiColor color;
        };
        std::vector<StatusPill> pills;

        unsigned char* palette = directDrawGetPalette();
        for (const InterfaceIndicator& indicator : gIndicators) {
            Color palIdx = indicator.color;
            MuiColor col = {
                static_cast<Uint8>(palette[palIdx * 3] << 2),
                static_cast<Uint8>(palette[palIdx * 3 + 1] << 2),
                static_cast<Uint8>(palette[palIdx * 3 + 2] << 2),
                255,
            };
            pills.push_back({ muiDecodeGameText(indicator.text), col });
        }

        if (pills.empty()) {
            if (dudeHasState(DUDE_STATE_SNEAKING)) {
                pills.push_back({ muiDecodeGameText(text({ 109, "Sneak" })), pal.phosphorPrimary });
            }
            if (critterGetPoison(gDude) > 0) {
                pills.push_back({ muiDecodeGameText(text({ 1359, "Poisoned" })), muiRgb(0xA45BFF) });
            }
            if (critterGetRadiation(gDude) >= RADATION_INDICATOR_THRESHOLD) {
                pills.push_back({ muiDecodeGameText(text({ 1360, "Radiated" })), pal.dangerBorder });
            }
        }

        if (!pills.empty()) {
            float pillSize = ui.dp(9.5f);
            float pillH = ui.dp(16.0f);
            float pillGap = ui.dp(4.0f);
            float px = rect.x;
            float py = rect.bottom() + ui.dp(3.0f);
            for (const StatusPill& pill : pills) {
                float pw = muiTextWidth(pill.text, pillSize) + ui.dp(10.0f);
                if (px + pw > ui.safeRect().right()) {
                    break;
                }
                MuiRect chip = { px, py, pw, pillH };
                muiFillRoundRect(chip, ui.dp(2.5f), pal.crtBg.withAlpha(230));
                muiStrokeRoundRect(chip, ui.dp(2.5f), ui.dp(1.0f), pill.color.withAlpha(210));
                muiDrawTextAligned(pill.text, chip, pillSize, pill.color, MuiAlign::Center, MuiAlign::Center);
                px += pw + pillGap;
            }
        }
    }

    // MARK: Status (AP LED bulbs and AP readout on Weapon Console)

    void buildStatus(MuiContext& ui, const MuiRect& rect)
    {
        if (gDude == nullptr) {
            return;
        }

        const MuiThemePalette& pal = muiSkinPalette();
        bool showApNumber = isInCombat() && gActionPoints >= 0;
        int bulbCount = std::clamp(gMaxActionPoints, 1, 16);

        const bool retro = muiSkinIsRetroTheme();
        float ledW = ui.dp(retro ? 32.0f : 29.0f);
        float apLblW = ui.dp(retro ? 16.0f : 18.0f);
        float rightBoxW = ledW + apLblW + ui.dp(3.0f);
        float gap = ui.dp(5.0f);
        MuiRect ledRect = { rect.right() - ledW, rect.y + ui.dp(1.0f), ledW, rect.h - ui.dp(2.0f) };
        MuiRect apLabelRect = { ledRect.x - apLblW - ui.dp(2.0f), rect.y, apLblW, rect.h };
        muiDrawTextAligned(U"AP", apLabelRect, ui.dp(10.0f), retro ? kSkinBronze : pal.textMuted, MuiAlign::End, MuiAlign::Center);
        muiSkinDrawLedNumber(ledRect, ui.pixelsPerDp, showApNumber ? std::to_string(gActionPoints) : "--", gActionPoints == -1);

        // Glowing circular green AP LED domes inside a dark CRT trough (or heavy-rust Pip-Boy AP bar).
        MuiRect trough = { rect.x, rect.y + ui.dp(0.5f), std::max(rect.w - rightBoxW - gap, ui.dp(40.0f)), rect.h - ui.dp(1.0f) };
        if (retro) {
            muiSkinDrawApBar(trough, ui.pixelsPerDp, gActionPoints < 0 ? 0 : gActionPoints, bulbCount);
            return;
        }

        muiFillRoundRect(trough, ui.dp(3.0f), pal.crtBg);
        muiStrokeRoundRect(trough, ui.dp(3.0f), ui.dp(1.0f), pal.divider);

        float pad = ui.dp(4.0f);
        float avail = std::max(trough.w - pad * 2.0f, 4.0f);
        float bulbGap = ui.dp(2.0f);
        float minDiameter = ui.dp(4.0f);
        float maxDiameter = std::max(minDiameter, std::min(trough.h - ui.dp(4.0f), ui.dp(9.0f)));
        float diameter = std::clamp((avail + bulbGap) / bulbCount - bulbGap, minDiameter, maxDiameter);
        if (bulbCount > 1) {
            bulbGap = std::clamp((avail - diameter * bulbCount) / (bulbCount - 1), ui.dp(1.0f), ui.dp(4.0f));
        }
        float totalW = diameter * bulbCount + bulbGap * std::max(bulbCount - 1, 0);
        float cx = trough.x + (trough.w - totalW) * 0.5f + diameter * 0.5f;
        float cy = trough.centerY();
        float r = diameter * 0.5f;

        for (int index = 0; index < bulbCount; index++) {
            MuiColor bulb = pal.ledOff;
            bool lit = false;
            if (gActionPoints == -1) {
                bulb = pal.dangerBorder;
                lit = true;
            } else if (index < gActionPoints) {
                bulb = pal.phosphorPrimary;
                lit = true;
            } else if (index < gActionPoints + gBonusActionPoints) {
                bulb = pal.warningAccent;
                lit = true;
            }
            muiFillCircle(cx, cy, r * 1.15f, pal.crtShadow);
            muiFillCircle(cx, cy, r, bulb);
            if (lit) {
                muiFillCircle(cx - r * 0.25f, cy - r * 0.25f, r * 0.35f, muiRgb(0xFFFFFF, 160));
            }
            cx += diameter + bulbGap;
        }
    }

    // MARK: Weapon

    // Hand slot (`HandLeft`, `HandRight`): the item's art and name (bare
    // hands: the attack's icon and name), a weapon's rounds over the loaded
    // ammo's art beside them, all centered as one. The active hand is
    // framed, the other dimmed; a tap on the other one is the bar's swap
    // (free), on the active one nothing; a long press shows the name and
    // the ammo like the other buttons' names.
    void buildHand(MuiContext& ui, const MuiRect& rect, Hand hand)
    {
        InterfaceHandInfo info;
        if (!interfaceGetHandInfo(hand, &info)) {
            return;
        }

        bool active = interfaceGetCurrentHand() == hand;
        std::string widget = elementWidgetId(hand == HAND_LEFT ? HudElementId::HandLeft : HudElementId::HandRight);
        bool pressed;
        bool longPressed;
        bool tapped = ui.touchable(widget, rect, &pressed, &longPressed);

        // Bare hands: punch and kick (the attack modes' names are short,
        // without them).
        std::u32string name = info.item != nullptr
            ? muiDecodeGameText(itemGetName(info.item))
            : actionName(InterfaceFrmId(hand == HAND_LEFT ? InterfaceFrameId::PunchText : InterfaceFrameId::KickText));
        bool ammo = info.ammoCapacity > 0;
        std::vector<std::u32string> tipLines;
        if (info.item != nullptr && itemGetType(info.item) == ITEM_TYPE_WEAPON) {
            int minDmg = 0;
            int maxDmg = 0;
            if (weaponGetDamageMinMax(info.item, &minDmg, &maxDmg) == 0 && maxDmg > 0) {
                int rng = weaponGetRange(gDude, hand == HAND_LEFT ? HIT_MODE_LEFT_WEAPON_PRIMARY : HIT_MODE_RIGHT_WEAPON_PRIMARY);
                std::u32string statLine = U"DMG " + numberText(minDmg) + U"-" + numberText(maxDmg);
                if (rng > 0) {
                    statLine += U"  |  RNG " + numberText(rng);
                }
                tipLines.push_back(statLine);
            }
        }
        if (ammo) {
            std::u32string ammoLine = numberText(info.ammoQuantity) + U"/" + numberText(info.ammoCapacity);
            if (info.ammoPid.valid()) {
                ammoLine += U"  " + muiDecodeGameText(protoGetName(info.ammoPid));
            }
            tipLines.push_back(ammoLine);
        }
        updateTooltip(ui, widget, rect, pressed, longPressed, name, tipLines);

        const MuiThemePalette& pal = muiSkinPalette();
        bool focused = muiFocusIsFocused(widget);
        if (muiSkinIsRetroTheme()) {
            if (active) {
                muiSkinDrawCrtPanel(rect, ui.pixelsPerDp, false);
                if (pressed) {
                    muiStrokeRoundRect(rect, ui.dp(2.5f), ui.dp(1.5f), pal.focusBracket);
                }
            } else {
                muiSkinDrawSlot(rect, ui.pixelsPerDp, pressed, pressed);
            }
        } else if (active) {
            muiSkinDrawCrtPanel(rect, ui.pixelsPerDp, false);
            MuiColor activeBorder = pressed ? pal.focusBracket : pal.warningAccent;
            muiStrokeRoundRect(rect, ui.dp(2.5f), ui.dp(1.5f), activeBorder);
        } else {
            muiFillRoundRect(rect, ui.dp(2.5f), pressed ? pal.selectedFill : pal.panelBg.withAlpha(235));
            muiStrokeRoundRect(rect, ui.dp(2.5f), ui.dp(1.0f), pal.bezelOuter.withAlpha(140));
        }

        const bool retro = muiSkinIsRetroTheme();
        Uint8 alpha = active && !info.disabled ? 255 : 135;
        // Inset safely inside the thick heavy-rust curved CRT bezel so weapon names NEVER overflow outside the glass.
        float padX = retro ? std::clamp(rect.w * 0.095f, ui.dp(7.5f), ui.dp(11.0f)) : ui.dp(4.0f);
        float padY = retro ? std::clamp(rect.h * 0.145f, ui.dp(6.5f), ui.dp(10.0f)) : ui.dp(3.0f);
        MuiRect inner = rect.inset(padX, padY);
        if (inner.w < ui.dp(20.0f) || inner.h < ui.dp(18.0f)) {
            inner = rect.inset(ui.dp(3.0f), ui.dp(2.0f));
        }

        muiPushClip(inner);

        // Crisp readable single-line weapon/attack name seated cleanly inside the bottom of the CRT glass.
        bool compactSlot = inner.h <= ui.dp(38.0f);
        float nameSize = ui.dp(retro ? (compactSlot ? 11.0f : 12.8f) : (compactSlot ? 8.5f : 9.5f));
        float nameLine = muiLineHeight(nameSize);
        float badgeH = active ? ui.dp(retro ? 13.0f : (compactSlot ? 10.5f : 12.0f)) : 0.0f;
        float rowHeight = std::max(inner.h - nameLine - ui.dp(1.5f), ui.dp(14.0f));

        // Ammo LED counter on the right when weapon uses ammo.
        float ammoWidth = ammo ? std::min(ui.dp(compactSlot ? 32.0f : 38.0f), inner.w * 0.42f) : 0.0f;
        float gap = ammo ? ui.dp(3.0f) : 0.0f;
        float artWidth = std::max(inner.w - ammoWidth - gap, ui.dp(20.0f));
        MuiRect art = { inner.x, inner.y + (active ? ui.dp(2.0f) : 0.0f), artWidth, std::max(rowHeight - (active ? ui.dp(2.0f) : 0.0f), ui.dp(12.0f)) };

        if (info.itemFrmId.valid()) {
            int width;
            int height;
            SDL_Texture* texture = muiArtTexture(info.itemFrmId, 0, &width, &height);
            if (texture != nullptr) {
                muiDrawTexture(texture, muiFitRect(art, static_cast<float>(width), static_cast<float>(height)), { 255, 255, 255, alpha });
            }
        } else {
            bool drewRetroUnarmed = false;
            if (retro) {
                float sz = std::min(art.w * 0.92f, art.h * 0.96f);
                MuiRect iconBox = { art.centerX() - sz * 0.5f, art.centerY() - sz * 0.5f, sz, sz };
                RetroUiIconId unarmedId = (hand == HAND_LEFT) ? RetroUiIconId::UnarmedFist : RetroUiIconId::UnarmedKick;
                drewRetroUnarmed = muiRetroDrawUiIcon(unarmedId, iconBox, { 255, 255, 255, alpha });
            }
            if (!drewRetroUnarmed) {
                float iconSize = std::min(art.h * 0.84f, ui.dp(24.0f));
                muiDrawIcon(hand == HAND_LEFT ? MuiIcon::Fist : MuiIcon::Kick, art.centerX(), art.centerY(), iconSize, (active ? pal.phosphorBright : pal.textMuted).withAlpha(alpha));
            }
        }

        if (ammo) {
            std::u32string count = numberText(info.ammoQuantity);
            std::u32string size = U"/" + numberText(info.ammoCapacity);
            float countSize = ui.dp(retro ? 13.5f : 12.0f);
            float sizeSize = ui.dp(retro ? 9.5f : 8.5f);
            MuiColor countColor = info.ammoQuantity == 0 ? pal.dangerBorder : pal.phosphorBright;
            MuiRect ammoCol = { art.right() + gap, inner.y + badgeH * 0.45f, ammoWidth, std::max(rowHeight - badgeH * 0.45f, ui.dp(12.0f)) };
            float countH = muiLineHeight(countSize);
            muiDrawTextAligned(count, { ammoCol.x, ammoCol.centerY() - countH * 0.68f, ammoCol.w, countH }, countSize, countColor.withAlpha(alpha), MuiAlign::Center, MuiAlign::Center);
            muiDrawTextAligned(size, { ammoCol.x, ammoCol.centerY() + ui.dp(2.0f), ammoCol.w, muiLineHeight(sizeSize) }, sizeSize, pal.phosphorDim.withAlpha(alpha), MuiAlign::Center, MuiAlign::Center);
        }

        // Mode + AP corner badge on the active hand slot.
        if (active) {
            InterfaceItemAction currentAction = interfaceGetCurrentItemAction();
            int cost = interfaceGetItemActionCost(currentAction);
            std::u32string modeText;
            if (currentAction == INTERFACE_ITEM_ACTION_RELOAD) {
                modeText = muiDecodeGameText(text(kTextReload));
            } else if (currentAction == INTERFACE_ITEM_ACTION_USE) {
                modeText = muiDecodeGameText(text(kTextUse));
            } else if (currentAction >= INTERFACE_ITEM_ACTION_PRIMARY && currentAction <= INTERFACE_ITEM_ACTION_SECONDARY_AIMING) {
                bool aiming = false;
                InterfaceFrmId actionFrm = interfaceGetItemActionFrmId(currentAction, &aiming);
                modeText = actionName(actionFrm);
                if (aiming && !modeText.empty()) {
                    modeText += U"·" + muiDecodeGameText(text({ 1368, "Aim" }));
                }
            }
            if (!modeText.empty()) {
                if (cost >= 0) {
                    modeText += U" " + numberText(cost) + U"AP";
                }
                float bSize = ui.dp(retro ? 9.5f : 8.5f);
                float bw = std::min(muiTextWidth(modeText, bSize) + ui.dp(7.0f), inner.w * 0.82f);
                MuiRect badge = { inner.right() - bw, inner.y, bw, badgeH };
                muiFillRoundRect(badge, ui.dp(2.0f), pal.crtShadow.withAlpha(225));
                muiStrokeRoundRect(badge, ui.dp(2.0f), ui.dp(0.8f), pal.divider);
                float fitB = muiFitTextSize(modeText, bw - ui.dp(4.0f), bSize, ui.dp(7.5f));
                muiDrawTextAligned(modeText, badge, fitB, pal.warningAccent, MuiAlign::Center, MuiAlign::Center);
            }
        }

        // Item / attack name centered along bottom of CRT glass (never clipped outside bezel).
        float nameY = inner.bottom() - nameLine;
        float fitN = muiFitTextSize(name, inner.w - ui.dp(2.0f), nameSize, ui.dp(retro ? 9.5f : 7.5f));
        drawShadowedText(ui, name, { inner.x, nameY, inner.w, nameLine }, fitN, (active ? pal.phosphorBright : pal.textMuted).withAlpha(alpha), MuiAlign::Center, MuiAlign::Center);

        muiPopClip();

        if (focused) {
            muiSkinDrawFocusBrackets(rect, ui.pixelsPerDp, ui.now);
        }

        if (tapped && gEnabled) {
            if (!active) {
                sendCommand({ GameCommandType::SwapHands });
            } else if (retro) {
                // Classic Fallout 2 ergonomics: tapping the active weapon bay readies attack / starts combat / uses held item.
                sendCommand({ GameCommandType::UseItem });
            }
        }
    }

    // Actions strip over the hands. In combat: the active weapon's attack
    // modes (the game's names; aimed ones a crosshair) and its reload with
    // their AP, an item's use. Out of combat, named: start combat (the A
    // key) and the reload or use. Over the world above the panel: centered
    // over the hands while they fit, else growing left up to the screen's
    // middle, past it scrolling sideways with a position bar, the chosen
    // mode (an empty weapon's reload) brought into view. Reload and use act
    // at once (the bar reached them as modes of its one button).
    void buildModes(MuiContext& ui, const MuiRect& rect)
    {
        const MuiTheme& theme = muiTheme();
        gModeChips.clear();

        enum class ChipKind {
            Mode,
            Reload,
            Use,
            StartCombat,
        };

        struct Chip {
            ChipKind kind;
            InterfaceItemAction action;
            MuiIcon icon;
            std::u32string label;
            int cost;
            bool selected;
            bool warning;
            // Index among the weapon's actions (`gModeChips`), -1.
            int modeIndex;
            float width;
            // Fallback (`fallbackArtWidth`): the game's label art when the
            // mode has no name, else empty.
            InterfaceFrmId fallbackArt = InterfaceFrmId();
        };

        bool combat = isInCombat();
        InterfaceItemAction actions[INTERFACE_ITEM_ACTION_COUNT];
        int count = interfaceGetAvailableItemActions(actions, INTERFACE_ITEM_ACTION_COUNT);
        InterfaceItemAction current = interfaceGetCurrentItemAction();
        int quantity = 0;
        int capacity = 0;
        bool empty = interfaceGetCurrentItemAmmo(&quantity, &capacity) && quantity == 0;
        bool canReload = std::find(actions, actions + count, INTERFACE_ITEM_ACTION_RELOAD) != actions + count;
        InterfaceItemButtonInfo itemInfo;
        bool usable = count == 0 && interfaceGetItemButtonInfo(&itemInfo) && !itemInfo.disabled && itemInfo.textFrmId.valid();

        std::vector<Chip> chips;
        if (combat) {
            gModeChips.resize(count, { INTERFACE_ITEM_ACTION_DEFAULT, { 0, 0, 0, 0 } });
            for (int index = 0; index < count; index++) {
                gModeChips[index].action = actions[index];
                int cost = interfaceGetItemActionCost(actions[index]);
                if (actions[index] == INTERFACE_ITEM_ACTION_RELOAD) {
                    chips.push_back({ ChipKind::Reload, actions[index], MuiIcon::Reload, std::u32string(), cost, false, empty, index, 0.0f });
                    continue;
                }
                bool aiming;
                InterfaceFrmId frmId = interfaceGetItemActionFrmId(actions[index], &aiming);
                chips.push_back({ ChipKind::Mode, actions[index], aiming ? MuiIcon::Aim : MuiIcon::Count, aiming ? std::u32string() : actionName(frmId), cost, actions[index] == current, false, index, 0.0f });
                // Fallback: a label kActionNames doesn't know.
                if (!aiming && chips.back().label.empty()) {
                    chips.back().fallbackArt = frmId;
                }
            }
            if (usable) {
                chips.push_back({ ChipKind::Use, INTERFACE_ITEM_ACTION_USE, MuiIcon::Use, std::u32string(), interfaceGetItemActionCost(INTERFACE_ITEM_ACTION_USE), false, false, -1, 0.0f });
            }
        } else {
            chips.push_back({ ChipKind::StartCombat, INTERFACE_ITEM_ACTION_DEFAULT, MuiIcon::Aim, muiDecodeGameText(text(kTextStartCombat)), -1, false, false, -1, 0.0f });
            if (canReload) {
                chips.push_back({ ChipKind::Reload, INTERFACE_ITEM_ACTION_RELOAD, MuiIcon::Reload, muiDecodeGameText(text(kTextReload)), -1, false, empty, -1, 0.0f });
            } else if (usable) {
                chips.push_back({ ChipKind::Use, INTERFACE_ITEM_ACTION_USE, MuiIcon::Use, muiDecodeGameText(text(kTextUse)), -1, false, false, -1, 0.0f });
            }
        }

        // Chips over the top, the position bar under them while they
        // scroll; else they take its place.
        float barHeight = ui.dp(4.0f);
        float barGap = ui.dp(4.0f);
        MuiRect strip = { rect.x, rect.y, rect.w, rect.h - barHeight - barGap };

        // A long name smaller to fit, not below 10 dp (the chip wider then).
        // The AP right after the name: the bolt at the top left, the number
        // a bit lower on its right part.
        float textSize = ui.dp(12.0f);
        float minTextSize = ui.dp(10.0f);
        float labelWidth = ui.dp(72.0f);
        float costSize = ui.dp(13.0f);
        float boltSize = ui.dp(12.0f);
        float costIndent = ui.dp(5.0f);
        float padding = ui.dp(7.0f);
        float iconGap = ui.dp(3.0f);
        float costGap = ui.dp(2.0f);
        float iconSize = std::min(strip.h * 0.5f, ui.dp(16.0f));
        std::vector<float> labelSizes;
        for (Chip& chip : chips) {
            float width = padding * 2.0f;
            float labelSize = textSize;
            if (chip.icon != MuiIcon::Count) {
                width += iconSize;
            }
            if (!chip.label.empty()) {
                labelSize = muiFitTextSize(chip.label, labelWidth, textSize, minTextSize);
                width += (chip.icon != MuiIcon::Count ? iconGap : 0.0f) + muiTextWidth(chip.label, labelSize);
            } else if (chip.fallbackArt != InterfaceFrmId()) {
                width += fallbackArtWidth(chip.fallbackArt, textSize);
            }
            if (chip.cost >= 0) {
                bool named = !chip.label.empty() || chip.fallbackArt != InterfaceFrmId();
                width += (named ? costGap : (chip.icon != MuiIcon::Count ? iconGap : 0.0f));
                width += costIndent + muiTextWidth(numberText(chip.cost), costSize);
            }
            chip.width = width;
            labelSizes.push_back(labelSize);
        }

        // A mode and its aimed one (next to it) as a pair: 2 dp apart, their
        // facing corners less round; 6 dp between the rest.
        std::vector<bool> pairStarts;
        for (size_t index = 0; index < chips.size(); index++) {
            pairStarts.push_back(chips[index].kind == ChipKind::Mode
                && chips[index].icon != MuiIcon::Aim
                && index + 1 < chips.size()
                && chips[index + 1].kind == ChipKind::Mode
                && chips[index + 1].icon == MuiIcon::Aim);
        }
        float total = 0.0f;
        std::vector<float> starts;
        int shownIndex = 0;
        for (size_t index = 0; index < chips.size(); index++) {
            if (index > 0) {
                total += pairStarts[index - 1] ? ui.dp(2.0f) : ui.dp(6.0f);
            }
            starts.push_back(total);
            total += chips[index].width;
            if (chips[index].selected || (chips[index].kind == ChipKind::Reload && chips[index].warning)) {
                shownIndex = static_cast<int>(index);
            }
        }

        // Centered over the hands while they fit; wider, their right edge
        // stays at the hands' and they grow left over the world, up to the
        // screen's middle - past it they scroll there.
        MuiRect screen = ui.screenRect();
        float widest = std::max(strip.right() - (screen.x + screen.w / 2.0f), strip.w);
        float viewWidth = std::clamp(total, strip.w, widest);
        MuiRect view = { strip.right() - viewWidth, strip.y, viewWidth, strip.h };
        bool overflow = total > view.w;

        // Without the bar they sit down on its place, nearer the panel.
        if (!overflow) {
            view.y = rect.bottom() - view.h;
        }

        // A finger moves them sideways; a mode chosen anew (the weapon
        // switched, combat begun, the magazine emptied) is brought into view
        // once.
        float offset = ui.scrollHorizontal("hud.mode", view, total, false);
        int shownKey = (((static_cast<int>(current) * 64 + static_cast<int>(chips.size())) * 2 + (combat ? 1 : 0)) * 2) + (empty ? 1 : 0);
        if (shownKey != gModeShownKey && !chips.empty()) {
            gModeShownKey = shownKey;
            float maxOffset = std::max(total - view.w, 0.0f);
            float start = starts[shownIndex];
            float end = start + chips[shownIndex].width;
            float wanted = offset;
            if (start < offset) {
                wanted = start;
            } else if (end > offset + view.w) {
                wanted = end - view.w;
            }
            if (wanted != offset) {
                offset = std::clamp(wanted, 0.0f, maxOffset);
                ui.setScroll("hud.mode", offset);
            }
        }

        float left = overflow ? view.x - offset : view.x + (view.w - total) / 2.0f;

        // 4 dp Hit-Slop catcher around chips so mis-taps never bleed onto the map to waste AP walking.
        ui.region(view.inset(-ui.dp(4.0f)));

        muiPushClip(view);
        for (size_t index = 0; index < chips.size(); index++) {
            const Chip& chip = chips[index];
            MuiRect chipRect = { left + starts[index], view.y, chip.width, view.h };
            if (chipRect.right() <= view.x || chipRect.x >= view.right()) {
                continue;
            }

            // Only its visible part takes touches.
            float touchLeft = std::max(chipRect.x, view.x);
            float touchRight = std::min(chipRect.right(), view.right());
            MuiRect touchRect = { touchLeft, chipRect.y, touchRight - touchLeft, chipRect.h };
            if (chip.modeIndex >= 0) {
                gModeChips[chip.modeIndex].rect = touchRect;
            }

            bool pressed;
            bool tapped = ui.touchable("hud.mode." + std::to_string(index), touchRect, &pressed);

            // The name and the lightning as the HUD's icons, the AP as the
            // inventory's values. A mode whose aimed one is chosen is lit as
            // the active hand: framed, its fill.
            const MuiThemePalette& pal = muiSkinPalette();
            bool parent = pairStarts[index] && chips[index + 1].selected;
            MuiColor fill = pressed ? theme.buttonPressed : (chip.selected ? theme.buttonPrimary : (parent ? pal.selectedFill : theme.button));
            MuiColor border = chip.selected || pressed || parent ? theme.accent : (chip.warning ? pal.warningAccent : theme.buttonBorder);
            MuiColor color = chip.selected && !pressed ? theme.buttonPrimaryText : (chip.warning ? pal.warningAccent : theme.accent);
            MuiColor costColor = chip.selected && !pressed ? theme.buttonPrimaryText : (chip.warning ? pal.warningAccent : theme.text);
            if (muiSkinIsRetroTheme()) {
                muiSkinDrawSlot(chipRect, ui.pixelsPerDp, chip.selected || parent || chip.warning, pressed);
                color = (chip.selected || chip.warning) ? kSkinFocusGold : pal.textPrimary;
                costColor = (chip.selected || chip.warning) ? kSkinCrtGreenBright : kSkinAmber;
            } else {
                float round = ui.dp(6.0f);
                float facing = ui.dp(3.0f);
                float leftRound = index > 0 && pairStarts[index - 1] ? facing : round;
                float rightRound = pairStarts[index] ? facing : round;
                muiFillRoundRect(chipRect, leftRound, rightRound, fill);
                muiStrokeRoundRect(chipRect, leftRound, rightRound, ui.dp(chip.warning || parent ? 2.0f : 1.0f), border);
            }

            float x = chipRect.x + padding;
            if (chip.icon != MuiIcon::Count) {
                muiDrawIcon(chip.icon, x + iconSize / 2.0f, chipRect.centerY(), iconSize, color);
                x += iconSize;
            }
            if (!chip.label.empty()) {
                x += chip.icon != MuiIcon::Count ? iconGap : 0.0f;
                float width = muiTextWidth(chip.label, labelSizes[index]);
                muiDrawTextAligned(chip.label, { x, chipRect.y, width, chipRect.h }, labelSizes[index], color, MuiAlign::Start, MuiAlign::Center);
                x += width;
            } else if (chip.fallbackArt != InterfaceFrmId()) {
                drawFallbackArt(chip.fallbackArt, x, chipRect.centerY(), textSize);
                x += fallbackArtWidth(chip.fallbackArt, textSize);
            }
            if (chip.cost >= 0) {
                bool named = !chip.label.empty() || chip.fallbackArt != InterfaceFrmId();
                x += named ? costGap : (chip.icon != MuiIcon::Count ? iconGap : 0.0f);
                muiDrawIcon(MuiIcon::ActionPoints, x + boltSize / 2.0f - ui.dp(1.0f), chipRect.centerY() - ui.dp(4.0f), boltSize, color);

                // The number over the bolt's lower right, cut out of it by
                // the chip's fill.
                std::u32string cost = numberText(chip.cost);
                float costWidth = muiTextWidth(cost, costSize);
                MuiRect costRect = { x + costIndent, chipRect.centerY() - costSize / 2.0f + ui.dp(2.5f), costWidth, costSize };
                float edge = ui.dp(1.0f);
                muiDrawTextAligned(cost, { costRect.x - edge, costRect.y, costRect.w, costRect.h }, costSize, fill, MuiAlign::Start, MuiAlign::Center);
                muiDrawTextAligned(cost, { costRect.x, costRect.y - edge, costRect.w, costRect.h }, costSize, fill, MuiAlign::Start, MuiAlign::Center);
                muiDrawTextAligned(cost, costRect, costSize, costColor, MuiAlign::Start, MuiAlign::Center);
            }

            if (tapped && gEnabled) {
                switch (chip.kind) {
                case ChipKind::Mode:
                    sendCommand({ GameCommandType::Hud, kEventModeBase + chip.modeIndex });
                    break;
                case ChipKind::Reload:
                    sendCommand({ GameCommandType::Reload });
                    break;
                case ChipKind::Use:
                    sendCommand({ GameCommandType::UseItem });
                    break;
                case ChipKind::StartCombat:
                    sendCommand({ GameCommandType::StartCombat });
                    break;
                }
            }
        }
        muiPopClip();

        // Where the visible part is in the whole list (not touchable), only
        // while they scroll: the accent thumb on a dark track, seen over the
        // world.
        if (overflow) {
            MuiRect track = { view.x, strip.bottom() + barGap, view.w, barHeight };
            muiFillRoundRect(track, barHeight / 2.0f, muiSkinPalette().crtBg.withAlpha(205));
            float thumbWidth = std::max(track.w * view.w / total, ui.dp(16.0f));
            float maxOffset = total - view.w;
            float thumbX = track.x + (track.w - thumbWidth) * std::clamp(offset / maxOffset, 0.0f, 1.0f);
            muiFillRoundRect({ thumbX, track.y, thumbWidth, track.h }, barHeight / 2.0f, theme.accent);
        }
    }

    // MARK: Indicators

    void buildIndicators(MuiContext& ui, const MuiRect& rect)
    {
        float size = ui.dp(12.0f);
        float padding = ui.dp(8.0f);
        float gap = ui.dp(6.0f);

        std::vector<std::u32string> texts;
        std::vector<float> widths;
        float total = 0.0f;
        for (const InterfaceIndicator& indicator : gIndicators) {
            texts.push_back(muiDecodeGameText(indicator.text));
            widths.push_back(muiTextWidth(texts.back(), size) + padding * 2.0f);
            total += widths.back() + (total > 0.0f ? gap : 0.0f);
        }

        float x = rect.x + std::max((rect.w - total) / 2.0f, 0.0f);
        unsigned char* palette = directDrawGetPalette();
        for (size_t index = 0; index < gIndicators.size(); index++) {
            if (x + widths[index] > rect.right()) {
                break;
            }

            // Indicator color is a palette index (green - good, red - bad,
            // custom for sfall tags).
            Color paletteColor = gIndicators[index].color;
            MuiColor color = {
                static_cast<Uint8>(palette[paletteColor * 3] << 2),
                static_cast<Uint8>(palette[paletteColor * 3 + 1] << 2),
                static_cast<Uint8>(palette[paletteColor * 3 + 2] << 2),
                255,
            };

            MuiRect chip = { x, rect.y, widths[index], rect.h };
            drawPanel(ui, chip, muiSkinPalette().crtBg.withAlpha(205), color);
            muiDrawTextAligned(texts[index], chip, size, color, MuiAlign::Center, MuiAlign::Center);
            x += widths[index] + gap;
        }
    }

    // MARK: Messages

    std::vector<std::u32string> wrapMessages(const std::vector<std::string>& messages, float width, float size, bool bullets)
    {
        std::vector<std::u32string> lines;
        for (const std::string& message : messages) {
            std::u32string text = muiDecodeGameText(message.c_str());
            if (bullets) {
                text = U"• " + text;
            }
            std::vector<std::u32string> wrapped = muiWrapText(text, width, size);
            lines.insert(lines.end(), wrapped.begin(), wrapped.end());
        }
        return lines;
    }

    // New messages pop up next to the log button for a few seconds.
    // Message log panel: scrolls with the finger, newest at the bottom.
    void buildLog(MuiContext& ui, const MuiRect& rect)
    {
        const MuiTheme& theme = muiTheme();
        float size = ui.dp(14.0f);
        float padding = ui.dp(10.0f);

        drawPanel(ui, rect, muiSkinPalette().crtBg.withAlpha(225), theme.panelBorder);

        std::vector<std::string> messages(gMessages.begin(), gMessages.end());
        MuiRect content = rect.inset(padding);
        std::vector<std::u32string> lines = wrapMessages(messages, content.w, size, true);
        float lineHeight = muiLineHeight(size);
        float height = lines.size() * lineHeight;

        if (gLogScrollToEnd) {
            ui.setScroll("hud.log", std::max(height - content.h, 0.0f));
            gLogScrollToEnd = false;
        }

        float offset = ui.scroll("hud.log", content, height, false);

        muiPushClip(content);
        float y = content.y - offset + std::max(content.h - height, 0.0f);
        for (const std::u32string& line : lines) {
            if (y + lineHeight >= content.y && y <= content.bottom()) {
                muiDrawText(line, content.x, y, size, theme.text);
            }
            y += lineHeight;
        }
        muiPopClip();
    }

    // MARK: Highlight

    // Highlight button: outlines what can be picked up or searched, by the
    // options of sfall's highlighting mod (`[Highlighting]` of
    // mods\sfall-mods.ini, gl_highlighting.ssl, which works while its key is
    // held) with the same rules and colors, toggled instead of held. The
    // port's settings decide containers, corpses and the things the game
    // keeps out of highlighting (`EnhancementSettings`). Own option in the
    // same section: ExcludePids=a,b,... - protos never outlined.
    struct HighlightConfig {
        bool containers = false;
        bool corpses = false;
        bool critters = false;
        bool checkLineOfSight = false;
        bool hiddenItems = false;
        int itemColor = 16;
        int containerColor = 32;
        int containerEmptyColor = 4;
        int corpseColor = 32;
        int corpseEmptyColor = 4;
        int motionScanner = 0;
        std::vector<int> excludedPids;
    };

    constexpr HudText kTextNoMotionSensor = { 170, "You aren't carrying a motion sensor." };
    constexpr HudText kTextMotionSensorEmpty = { 171, "Your motion sensor is out of charge." };

    // Objects outlined by the highlight, with the outline they got. Keys are
    // only compared with live objects, never dereferenced.
    std::unordered_map<Object*, int> gHighlighted;

    int highlightOption(const char* key, int fallback)
    {
        std::string triplet = std::string("mods\\sfall-mods.ini|Highlighting|") + key;
        int value = fallback;
        sfall_ini_get_int(triplet.c_str(), &value);
        return value;
    }

    HighlightConfig readHighlightConfig()
    {
        HighlightConfig config;
        // The port's settings, not the mod's Containers / Corpses (see
        // `EnhancementSettings`).
        config.containers = settings.enhancements.highlight_containers;
        config.corpses = settings.enhancements.highlight_corpses;
        config.hiddenItems = settings.enhancements.highlight_hidden_items;
        config.critters = highlightOption("Critters", 0) != 0;
        config.checkLineOfSight = highlightOption("CheckLOS", 0) != 0;
        config.motionScanner = highlightOption("MotionScanner", 0);

        // Fallbacks as in the mod.
        config.itemColor = highlightOption("OutlineColor", 16);
        if (config.itemColor < 1) config.itemColor = 64;
        config.containerColor = highlightOption("OutlineColorContainers", 32);
        if (config.containerColor < 1) config.containerColor = 64;
        config.containerEmptyColor = highlightOption("OutlineColorContainersEmpty", 4);
        if (config.containerEmptyColor < 0) config.containerEmptyColor = 64;
        config.corpseColor = highlightOption("OutlineColorCorpses", 32);
        if (config.corpseColor < 1) config.corpseColor = 64;
        config.corpseEmptyColor = highlightOption("OutlineColorCorpsesEmpty", 4);
        if (config.corpseEmptyColor < 0) config.corpseEmptyColor = 64;

        char excluded[512] = "";
        sfall_ini_get_string("mods\\sfall-mods.ini|Highlighting|ExcludePids", excluded, sizeof(excluded));
        for (char* token = strtok(excluded, ", "); token != nullptr; token = strtok(nullptr, ", ")) {
            config.excludedPids.push_back(atoi(token));
        }
        return config;
    }

    // Nothing blocks the sight from dude to the object. The mod checks the
    // line of fire, where people and critter statues standing between hide
    // things at dude's feet; CheckLOS is "only in the player's
    // line-of-sight", so walls and opaque objects block, critters don't.
    bool dudeCanSee(Object* object)
    {
        Object* obstacle = nullptr;
        _make_straight_path_func(gDude, gDude->tile, object->tile, nullptr, &obstacle, 0, _obj_sight_blocking_at);
        return obstacle == nullptr || obstacle == object || obstacle->tile == object->tile;
    }

    bool dudeCanHear(Object* object)
    {
        int distance = critterGetStat(gDude, STAT_PERCEPTION) * 5;
        if ((object->flags & OBJECT_TRANS_GLASS) != 0) {
            distance /= 2;
        }
        return objectGetDistanceBetween(gDude, object) <= distance;
    }

    // Outline the highlight wants for the object, 0 - none.
    int highlightOutline(Object* object, const HighlightConfig& config)
    {
        if ((object->flags & OBJECT_HIDDEN) != 0) {
            return 0;
        }

        int pid = object->pid & 0xFFFFFF;
        if (std::find(config.excludedPids.begin(), config.excludedPids.end(), pid) != config.excludedPids.end()) {
            return 0;
        }

        ObjectType type = FrmId(object).objectType();
        if (type == OBJ_TYPE_ITEM) {
            bool container = itemGetType(object) == ITEM_TYPE_CONTAINER;
            if (container && !config.containers) {
                return 0;
            }
            if (!container && !_proto_action_can_pickup(ProtoId(object))) {
                return 0;
            }
            // The game's "no highlight" things: containers as the mod has
            // them (furniture, graves), the rest that can be picked up by
            // the port's setting.
            if ((object->flags & OBJECT_NO_HIGHLIGHT) != 0 && !container && !(config.hiddenItems && _proto_action_can_pickup(ProtoId(object)))) {
                return 0;
            }
            if (config.checkLineOfSight && !dudeCanSee(object)) {
                return 0;
            }
            if (container) {
                if (objectIsLocked(object)) {
                    return OUTLINE_TYPE_SAME_TEAM;
                }
                return !explorationUxObjectHasVisibleLoot(object) ? config.containerEmptyColor : config.containerColor;
            }
            return config.itemColor;
        }

        if (type != OBJ_TYPE_CRITTER || object == gDude) {
            return 0;
        }

        if (critterIsDead(object)) {
            if (!config.corpses || critterFlagCheck(object, CRITTER_NO_STEAL)) {
                return 0;
            }
            if (config.checkLineOfSight && !dudeCanSee(object)) {
                return 0;
            }
            return !explorationUxObjectHasVisibleLoot(object) ? config.corpseEmptyColor : config.corpseColor;
        }

        // Living critters as combat highlights them; in combat the game
        // outlines them itself.
        if (!config.critters || isInCombat()) {
            return 0;
        }
        if (object->data.critter.combat.team == gDude->data.critter.combat.team) {
            return OUTLINE_TYPE_FRIENDLY;
        }
        if (!dudeCanSee(object)) {
            return dudeCanHear(object) ? OUTLINE_TYPE_BLOCKED : 0;
        }
        return OUTLINE_TYPE_HOSTILE;
    }

    void setObjectOutline(Object* object, int outline)
    {
        // The rect of an outlined object covers its outline.
        Rect before;
        objectGetRect(object, &before);
        object->outline = static_cast<OutlineType>(outline);
        Rect after;
        objectGetRect(object, &after);
        rectUnion(&before, &after, &before);
        tileWindowRefreshRect(&before, object->elevation);
    }

    // Outlines what should be outlined on the current elevation now (objects
    // appear, disappear, come into sight) and takes the outline off what
    // shouldn't. Objects outlined by others (combat, the object dude acts on)
    // are left alone.
    void applyHighlight()
    {
        // Entries of other elevations stay, so switching off clears them too.
        HighlightConfig config = readHighlightConfig();
        for (Object* object = objectFindFirstAtElevation(gElevation); object != nullptr; object = objectFindNextAtElevation()) {
            auto it = gHighlighted.find(object);
            bool ours = it != gHighlighted.end() && object->outline == it->second;
            if (!ours) {
                if (it != gHighlighted.end()) {
                    gHighlighted.erase(it);
                }
                if (object->outline != OUTLINE_TYPE_NONE) {
                    continue;
                }
            }

            int outline = highlightOutline(object, config);
            if (outline != 0) {
                if (object->outline != outline) {
                    setObjectOutline(object, outline);
                }
                gHighlighted[object] = outline;
            } else if (ours) {
                setObjectOutline(object, OUTLINE_TYPE_NONE);
                gHighlighted.erase(object);
            }
        }
    }

    void clearHighlight()
    {
        for (MapElevation elevation = ELEVATION_FIRST; elevation < ELEVATION_COUNT; elevation++) {
            for (Object* object = objectFindFirstAtElevation(elevation); object != nullptr; object = objectFindNextAtElevation()) {
                auto it = gHighlighted.find(object);
                if (it != gHighlighted.end() && object->outline == it->second) {
                    setObjectOutline(object, OUTLINE_TYPE_NONE);
                }
            }
        }
        gHighlighted.clear();
    }

    // The mod's MotionScanner option: 1 - a motion sensor must be carried,
    // 2 - and each switching on takes a charge.
    bool highlightMotionScannerAllows()
    {
        int mode = highlightOption("MotionScanner", 0);
        if (mode == 0) {
            return true;
        }

        Object* scanner = objectGetCarriedObjectByProtoId(gDude, ItemProtoTypeId::MotionSensor);
        if (scanner == nullptr) {
            displayMonitorAddMessage(const_cast<char*>(text(kTextNoMotionSensor)));
            return false;
        }

        if (mode >= 2) {
            if (miscItemGetCharges(scanner) <= 0) {
                displayMonitorAddMessage(const_cast<char*>(text(kTextMotionSensorEmpty)));
                return false;
            }
            miscItemConsumeCharge(scanner);
        }
        return true;
    }

    void setHighlight(bool active)
    {
        if (gHighlightActive == active) {
            return;
        }

        if (active && !highlightMotionScannerAllows()) {
            return;
        }

        gHighlightActive = active;
        gHighlightTime = getTicks();
        if (active) {
            applyHighlight();
        } else {
            clearHighlight();
        }
    }

    void ticker()
    {
        if (!gInitialized) {
            return;
        }

        // Items appear (dropped, map changed), keep them outlined.
        unsigned int now = getTicks();
        if (gHighlightActive && getTicksBetween(now, gHighlightTime) >= kHighlightRefreshMs) {
            gHighlightTime = now;
            if (gGameLoaded) {
                applyHighlight();
            }
        }
    }

    // MARK: Bottom Gamepad Hint Bar (20dp black-gold strip)

    void buildGamepadHints(MuiContext& ui, const MuiRect& safe)
    {
        const MuiThemePalette& pal = muiSkinPalette();
        float safeWidthDp = safe.w / std::max(ui.pixelsPerDp, 0.1f);
        float barH = ui.dp(20.0f);
        MuiRect bar = { safe.x, safe.bottom() - barH, safe.w, barH };
        ui.mark(elementWidgetId(HudElementId::GamepadHints), bar);
        gElementRects[static_cast<int>(HudElementId::GamepadHints)] = bar;

        muiFillRect(bar, pal.crtBg.withAlpha(220));
        muiFillRect({ bar.x, bar.y, bar.w, ui.dp(1.0f) }, pal.divider.withAlpha(190));

        struct HintEntry {
            GamepadHintButton btn;
            std::u32string label;
            bool highlight = false;
        };

        auto undoMoveShortLabel = []() -> std::u32string {
            std::string raw = text({ 1591, "Undo Move (+%d AP)" });
            size_t parenPos = raw.find(" (");
            if (parenPos != std::string::npos) {
                raw.resize(parenPos);
            }
            return muiDecodeGameText(raw.c_str());
        };

        std::vector<HintEntry> entries;
        int mouseMode = gameMouseGetMode();
        bool skillOrItemTargeting = (targetingSkill() != SKILL_INVALID || mouseMode == GAME_MOUSE_MODE_USE_CROSSHAIR);
        if (muiRadialIsOpen()) {
            entries.push_back({ GamepadHintButton::LeftStick, muiDecodeGameText(text({ 1308, "Target" })) });
            entries.push_back({ GamepadHintButton::A, muiDecodeGameText(text({ 1327, "Confirm" })) });
            entries.push_back({ GamepadHintButton::B, muiDecodeGameText(text({ 1309, "Cancel" })) });
        } else if (skillOrItemTargeting) {
            entries.push_back({ GamepadHintButton::LeftStick, muiDecodeGameText(text({ 1301, "Cursor" })) });
            entries.push_back({ GamepadHintButton::DPad, muiDecodeGameText(text({ 1366, "Switch Target" })) });
            entries.push_back({ GamepadHintButton::A, muiDecodeGameText(text({ 1313, "Use" })) });
            entries.push_back({ GamepadHintButton::B, muiDecodeGameText(text({ 1309, "Cancel" })) });
        } else if (isInCombat()) {
            if (combatTacticsCanUndoMove()) {
                entries.push_back({ GamepadHintButton::B, undoMoveShortLabel(), true });
            } else {
                entries.push_back({ GamepadHintButton::LeftStick, muiDecodeGameText(text({ 1300, "Move" })) });
            }
            entries.push_back({ GamepadHintButton::A, muiDecodeGameText(text({ 1316, "Attack" })) });
            entries.push_back({ GamepadHintButton::X, muiDecodeGameText(text({ 1367, "Attack Mode" })) });
            entries.push_back({ GamepadHintButton::RB, muiDecodeGameText(text({ 1366, "Switch Target" })) });
            entries.push_back({ GamepadHintButton::LB, muiDecodeGameText(text({ 1322, "Hold LB+RB End Turn" })) });
        } else {
            entries.push_back({ GamepadHintButton::A, muiDecodeGameText(text({ 1302, "Interact" })) });
            entries.push_back({ GamepadHintButton::X, muiDecodeGameText(text({ 1303, "Action Menu" })) });
            entries.push_back({ GamepadHintButton::Y, muiDecodeGameText(text({ 1304, "Nearby / Highlight" })) });
            entries.push_back({ GamepadHintButton::LB, muiDecodeGameText(text({ 1305, "System Wheel" })) });
            entries.push_back({ GamepadHintButton::RB, muiDecodeGameText(text({ 1306, "Tactics Wheel" })) });
        }
        size_t maxHints = safeWidthDp < 500.0f ? 4u : 5u;
        if (entries.size() > maxHints) {
            entries.resize(maxHints);
        }

        float textSize = ui.dp(10.5f);
        float keySize = ui.dp(9.5f);
        float itemGap = ui.dp(safeWidthDp < 500.0f ? 6.0f : 10.0f);
        float keyPad = ui.dp(safeWidthDp < 500.0f ? 3.0f : 4.0f);
        float keyGap = ui.dp(3.0f);

        std::vector<std::u32string> keyLabels;
        std::vector<float> itemWidths;
        float totalW = 0.0f;
        for (size_t i = 0; i < entries.size(); i++) {
            std::u32string k = gamepadHintLabel(entries[i].btn);
            float kw = muiTextWidth(k, keySize) + keyPad * 2.0f;
            float lw = muiTextWidth(entries[i].label, textSize);
            float w = kw + keyGap + lw;
            keyLabels.push_back(std::move(k));
            itemWidths.push_back(w);
            if (i > 0) {
                totalW += itemGap;
            }
            totalW += w;
        }

        float maxBarW = bar.w - ui.dp(16.0f);
        float minTextSize = safeWidthDp < 500.0f ? ui.dp(10.5f) : ui.dp(8.2f);
        if (totalW > maxBarW) {
            float scaleDown = std::max(maxBarW / totalW, 0.78f);
            textSize = std::max(minTextSize, textSize * scaleDown);
            keySize = std::max(ui.dp(9.0f), keySize * scaleDown);
            itemGap *= scaleDown;
        }

        totalW = 0.0f;
        for (size_t i = 0; i < entries.size(); i++) {
            float kw = muiTextWidth(keyLabels[i], keySize) + keyPad * 2.0f;
            float lw = muiTextWidth(entries[i].label, textSize);
            itemWidths[i] = kw + keyGap + lw;
            if (i > 0) {
                totalW += itemGap;
            }
            totalW += itemWidths[i];
        }

        float x = bar.x + std::max((bar.w - totalW) * 0.5f, ui.dp(8.0f));
        float pillH = bar.h - ui.dp(5.0f);
        float pillY = bar.y + ui.dp(3.0f);
        muiPushClip(bar);
        for (size_t i = 0; i < entries.size(); i++) {
            if (x + itemWidths[i] > bar.right() - ui.dp(4.0f)) {
                break;
            }
            float kw = muiTextWidth(keyLabels[i], keySize) + keyPad * 2.0f;
            MuiRect keyCap = { x, pillY, kw, pillH };
            float lw = muiTextWidth(entries[i].label, textSize);
            if (entries[i].highlight) {
                MuiRect hiPill = { x - ui.dp(3.0f), pillY - ui.dp(1.0f), itemWidths[i] + ui.dp(6.0f), pillH + ui.dp(2.0f) };
                muiFillRoundRect(hiPill, ui.dp(3.0f), pal.selectedFill.withAlpha(235));
                muiStrokeRoundRect(hiPill, ui.dp(3.0f), ui.dp(1.0f), pal.focusBracket);
            }
            muiFillRoundRect(keyCap, ui.dp(2.5f), entries[i].highlight ? pal.selectedFill : pal.panelBg);
            muiStrokeRoundRect(keyCap, ui.dp(2.5f), ui.dp(0.9f), entries[i].highlight ? pal.focusBracket : pal.divider);
            muiDrawTextAligned(keyLabels[i], keyCap, keySize, entries[i].highlight ? pal.focusBracket : pal.warningAccent, MuiAlign::Center, MuiAlign::Center);

            float lx = keyCap.right() + keyGap;
            muiDrawTextAligned(entries[i].label, { lx, bar.y + ui.dp(0.5f), lw, bar.h }, textSize, entries[i].highlight ? pal.warningAccent : pal.textPrimary, MuiAlign::Start, MuiAlign::Center);
            x += itemWidths[i] + itemGap;
        }
        muiPopClip();
    }

    // On the map: closes radial wheel, action menu, log, targeting mode, then opens game's menu (Esc).
    void HudScreen::back()
    {
        if (muiRadialIsOpen()) {
            muiRadialClose();
            return;
        }

        if (touchControlsIsRadialMenuOpen()) {
            touchControlsCloseRadialMenu();
            return;
        }

        if (gCombatOverflowOpen) {
            gCombatOverflowOpen = false;
            gCombatOverflowToggleMs = SDL_GetTicks();
            return;
        }

        if (gUtilityDrawerOpen) {
            gUtilityDrawerOpen = false;
            gUtilityDrawerToggleMs = SDL_GetTicks();
            return;
        }

        if (gVitalsTooltipOpen) {
            gVitalsTooltipOpen = false;
            return;
        }

        if (gLogOpen) {
            gLogOpen = false;
            return;
        }

        if (touchControlsIsTargetingMode(gameMouseGetMode())) {
            gameCommandPost(GameCommandType::Hud, kEventCancelTarget);
            return;
        }

        if (gEnabled) {
            gameCommandPost(GameCommandType::Menu);
        }
    }

    bool HudScreen::isActive()
    {
        // Leaving the game (Exit confirmed, death): the HUD doesn't come back
        // for the frames before the main menu.
        if (!hudVisible() || _game_user_wants_to_quit != GAME_QUIT_REQUEST_NONE) {
            if (muiRadialIsOpen()) {
                muiRadialClose();
            }
            gElementRects.clear();
            gExtraHudAvoidRects.clear();
            gModeChips.clear();
            return false;
        }
        return true;
    }

    bool VanillaModalBackScreen::isActive()
    {
        return gInitialized
            && !gamepadIsActive()
            && windowIsModalShown()
            && !muiHasModal()
            && !muiCoversScreen()
            && !mapIsLoading()
            && _moviePlaying() == 0
            && _game_user_wants_to_quit == GAME_QUIT_REQUEST_NONE;
    }

    void VanillaModalBackScreen::back()
    {
        enqueueInputEvent(KEY_ESCAPE);
    }

    void VanillaModalBackScreen::build(MuiContext& ui)
    {
        MuiRect safe = ui.safeRect();
        std::u32string label = muiDecodeGameText(text({ 1326, "Back" }));
        float btnH = ui.dp(44.0f);
        float textSize = ui.dp(14.0f);
        float iconSize = ui.dp(15.0f);
        float btnW = std::min(safe.w - ui.dp(16.0f), std::max(ui.dp(100.0f), muiTextWidth(label, textSize) + iconSize + ui.dp(34.0f)));
        float margin = ui.dp(10.0f);
        MuiRect rect = { safe.right() - margin - btnW, safe.y + margin, btnW, btnH };

        bool pressed = false;
        bool tapped = ui.touchable("hud.vanilla_modal_back", rect, &pressed);
        drawIconLabelButton(ui, rect, MuiIcon::Back, label, MuiButtonStyle::Primary, pressed);

        if (tapped) {
            _gsound_med_butt_press(-1, 0);
            enqueueInputEvent(KEY_ESCAPE);
        }
    }

    void drawRetroVitalsTooltipIfOpen(MuiContext& ui, const MuiRect& anchor)
    {
        if (!gVitalsTooltipOpen || gDude == nullptr) {
            return;
        }
        int hp = std::max(critterGetHitPoints(gDude), 0);
        int maxHp = std::max(critterGetStat(gDude, STAT_MAXIMUM_HIT_POINTS), 1);
        int ac = std::max(critterGetStat(gDude, STAT_ARMOR_CLASS), 0);
        int poison = critterGetPoison(gDude);
        int rad = critterGetRadiation(gDude);

        std::u32string title = muiDecodeGameText(text({ 1963, "Vitals & Status" }));
        std::vector<std::u32string> lines;
        lines.push_back(U"HP " + numberText(hp) + U"/" + numberText(maxHp) + U"   AC " + numberText(ac) + U"   AP " + numberText(std::max(gActionPoints, 0)) + U"/" + numberText(gMaxActionPoints));
        if (dudeHasState(DUDE_STATE_SNEAKING)) {
            lines.push_back(muiDecodeGameText(text({ 109, "Sneak" })) + U": ON");
        }
        if (poison > 0) {
            lines.push_back(muiDecodeGameText(text({ 1359, "Poisoned" })) + U": " + numberText(poison));
        }
        if (rad >= RADATION_INDICATOR_THRESHOLD) {
            lines.push_back(muiDecodeGameText(text({ 1360, "Radiated" })) + U": " + numberText(rad));
        }
        muiDisclosureDrawTooltip(ui, anchor, title, lines);
    }

    // Popover tray above a `[⋮]` combat overflow latch (shared across Handheld, Phone, and Tablet Retro HUDs).
    void drawRetroCombatOverflowTray(MuiContext& ui, float anchorRight, float anchorBottom, HudElementId primaryId, bool endCombat, bool tacticalView)
    {
        float ovSlide = muiDisclosureSlideProgress(gCombatOverflowOpen, gCombatOverflowToggleMs, ui.now, muiReduceMotion());
        if (ovSlide <= 0.01f) {
            return;
        }

        std::vector<HudElementId> extras;
        extras.push_back(HudElementId::AutoCombat);
        if (tacticalView && !gamepadIsActive()) {
            extras.push_back(HudElementId::TacticalView);
        }
        if (endCombat && primaryId != HudElementId::EndCombat) {
            extras.push_back(HudElementId::EndCombat);
        }

        float trayW = ui.dp(122.0f);
        float itemH = ui.dp(36.0f);
        float itemGap = ui.dp(5.0f);
        float pad = ui.dp(10.0f);
        float trayH = pad * 2.0f + extras.size() * itemH + (extras.size() > 1 ? (extras.size() - 1) * itemGap : 0.0f);
        float targetY = anchorBottom - ui.dp(6.0f) - trayH;
        float startY = anchorBottom - trayH * 0.45f;
        MuiRect tray = {
            std::max(ui.safeRect().x + ui.dp(6.0f), anchorRight - trayW),
            startY + (targetY - startY) * ovSlide,
            trayW,
            trayH,
        };
        gExtraHudAvoidRects.push_back(tray);
        // Capture touches on tray frame/padding so gaps do not fall through to map.
        ui.region(tray);

        float prevA = muiLayerAlpha();
        muiSetLayerAlpha(prevA * ovSlide);
        muiFillRoundRect({ tray.x + ui.dp(2.0f), tray.y + ui.dp(3.0f), tray.w, tray.h }, ui.dp(4.0f), muiRgb(0x000000, 175));
        muiSkinDrawMetalPanel(tray, ui.pixelsPerDp, false, false);

        float iy = tray.y + pad;
        for (HudElementId eid : extras) {
            MuiRect er = { tray.x + pad, iy, tray.w - pad * 2.0f, itemH };
            gElementRects[static_cast<int>(eid)] = er;
            if (eid == HudElementId::TacticalView) {
                bool tp = false;
                if (ui.touchable(elementWidgetId(eid), er, &tp)) {
                    muiSkinPlayButtonSound(false);
                    sendCommand({ GameCommandType::Hud, kEventTacticalView });
                    gCombatOverflowOpen = false;
                }
                muiSkinDrawIndustrialButton(er, ui.pixelsPerDp, muiDecodeGameText(text({ 373, "Tactical" })), ui.dp(11.5f), MuiButtonStyle::Normal, tp, false);
            } else {
                buildButton(ui, eid, er, false);
            }
            iy += itemH + itemGap;
        }
        muiSetLayerAlpha(prevA);
    }

    // Compact riveted combat overflow popover (`[⋮]` latch) hiding Auto-Combat,
    // Tactical View, and End Combat until needed.
    void drawRetroCombatBar(MuiContext& ui, float anchorRight, float anchorBottom, bool endTurn, bool endCombat, bool tacticalView)
    {
        if (!gCombatButtonsVisible) {
            gCombatOverflowOpen = false;
            return;
        }

        const MuiThemePalette& pal = muiSkinPalette();
        float gap = ui.dp(5.0f);
        float btnH = ui.dp(38.0f);
        float overflowW = ui.dp(34.0f);
        float primaryW = ui.dp(98.0f);

        MuiRect overflowRect = { anchorRight - overflowW, anchorBottom - btnH, overflowW, btnH };
        MuiRect primaryRect = { overflowRect.x - gap - primaryW, anchorBottom - btnH, primaryW, btnH };

        // Primary ruby-red Bakelite action button (End Turn, or End Combat if turn ends round).
        HudElementId primaryId = (endTurn || !endCombat) ? HudElementId::EndTurn : HudElementId::EndCombat;
        gElementRects[static_cast<int>(primaryId)] = primaryRect;
        buildButton(ui, primaryId, primaryRect, false);

        // Always surface a direct 1-tap Auto-Combat toggle next to End Turn during combat.
        {
            float autoW = ui.dp(82.0f);
            MuiRect autoRect = { primaryRect.x - gap - autoW, anchorBottom - btnH, autoW, btnH };
            gElementRects[static_cast<int>(HudElementId::AutoCombat)] = autoRect;
            buildButton(ui, HudElementId::AutoCombat, autoRect, false);
        }

        // `[⋮]` brass overflow latch for secondary combat actions (3 crisp vector dots).
        bool ovPressed = false;
        bool ovTapped = ui.touchable("hud.combat_overflow", overflowRect, &ovPressed);
        muiSkinDrawIndustrialButton(overflowRect, ui.pixelsPerDp, U"", 0.0f,
            gCombatOverflowOpen ? MuiButtonStyle::Primary : MuiButtonStyle::Normal, ovPressed, false);
        {
            MuiColor dotCol = gCombatOverflowOpen ? kSkinFocusGold : kSkinBronze;
            float dotR = ui.dp(2.0f);
            float dotGap = ui.dp(6.0f);
            for (int d = -1; d <= 1; d++) {
                muiFillCircle(overflowRect.centerX(), overflowRect.centerY() + d * dotGap, dotR, dotCol);
            }
        }
        if (settings.handheld.combat_auto) {
            muiFillCircle(overflowRect.right() - ui.dp(5.0f), overflowRect.y + ui.dp(5.0f), ui.dp(2.5f), pal.phosphorBright);
        }
        if (ovTapped) {
            muiSkinPlayButtonSound(false);
            gCombatOverflowOpen = !gCombatOverflowOpen;
            gCombatOverflowToggleMs = ui.now;
        }

        drawRetroCombatOverflowTray(ui, anchorRight, overflowRect.y, primaryId, endCombat, tacticalView);
    }

    // Draws top-right folded Radar Latch (when minimap collapsed), optional quick Settings Gear,
    // and optional 1-tap Sense / Sonar Scan latch (3s progressive quest pulse + item highlight).
    void drawRetroTopRightLatches(MuiContext& ui, const MuiRect& safe, bool includeMenuGear, bool includeSenseLatch = false)
    {
        float margin = ui.dp(8.0f);
        float curRight = safe.right() - margin;
        float topY = safe.y + margin;

        // Query the EXACT live minimap bounding box so the Settings gear NEVER overlaps the circular radar bezel!
        MuiRect miniBox{};
        if (explorationUxGetHudMinimapRect(ui, &miniBox)) {
            curRight = miniBox.x - ui.dp(10.0f);
            topY = miniBox.y + ui.dp(4.0f);
        }

        if (includeMenuGear) {
            float gearS = ui.dp(36.0f);
            MuiRect gearRect = { curRight - gearS, topY, gearS, gearS };
            gElementRects[static_cast<int>(HudElementId::Menu)] = gearRect;
            buildButton(ui, HudElementId::Menu, gearRect, false);
            curRight = gearRect.x - ui.dp(6.0f);
        }

        if (!settings.handheld.hud_minimap) {
            float latchW = ui.dp(56.0f);
            float latchH = ui.dp(30.0f);
            MuiRect latchRect = { curRight - latchW, topY + ui.dp(3.0f), latchW, latchH };
            gExtraHudAvoidRects.push_back(latchRect);
            if (muiDisclosureFoldLatch(ui, "hud.radar_latch", latchRect, muiDecodeGameText(text({ 106, "Map" })), false, true)) {
                settings.handheld.hud_minimap = true;
            }
            curRight = latchRect.x - ui.dp(6.0f);
        }

        if (includeSenseLatch) {
            std::u32string senseLbl = muiDecodeGameText(text({ 1562, "Sonar Scan" }));
            float senseH = ui.dp(30.0f);
            float senseW = std::clamp(muiTextWidth(senseLbl, ui.dp(11.0f)) + ui.dp(32.0f), ui.dp(74.0f), ui.dp(104.0f));
            MuiRect senseRect = { curRight - senseW, topY + ui.dp(3.0f), senseW, senseH };
            gExtraHudAvoidRects.push_back(senseRect);
            bool senseLit = questGuidanceIsSensePulseActive() || gHighlightActive;
            bool sp = false;
            bool slp = false;
            bool stapped = ui.touchable("hud.sense_latch", senseRect, &sp, &slp);
            muiSkinDrawFoldLatch(senseRect, ui.pixelsPerDp, questGuidanceIsSensePulseActive(), senseLit, sp);
            MuiRect lblR = { senseRect.x + ui.dp(20.0f), senseRect.y, std::max(ui.dp(24.0f), senseRect.w - ui.dp(26.0f)), senseRect.h };
            muiDrawTextAligned(senseLbl, lblR, muiFitTextSize(senseLbl, lblR.w, ui.dp(11.0f), ui.dp(8.5f)),
                senseLit ? muiSkinPalette().phosphorBright : kSkinAmber, MuiAlign::Center, MuiAlign::Center);
            if (slp && gEnabled) {
                muiSkinPlayButtonSound(false);
                sendCommand({ GameCommandType::Hud, kEventHighlight });
            } else if (stapped && gEnabled) {
                sendCommand({ GameCommandType::Hud, kEventSearchPulse });
            }
        }
    }

    // Draws a compact utility drawer button row and triggers its action (auto-collapsing the drawer).
    void drawRetroDrawerAction(MuiContext& ui, const MuiRect& rect, HudElementId id, bool closeOnTap)
    {
        const ElementInfo& info = kElementInfos[static_cast<int>(id)];
        ButtonLook look = buttonLook(id);
        std::string widget = elementWidgetId(id);
        bool pressed = false;
        bool longPressed = false;
        bool tapped = ui.touchable(widget, rect, &pressed, &longPressed);
        gElementRects[static_cast<int>(id)] = rect;

        bool isAutoCombat = (id == HudElementId::AutoCombat);
        bool autoOn = isAutoCombat && settings.handheld.combat_auto;
        std::u32string label = isAutoCombat
            ? (muiDecodeGameText(text({ 1345, "Auto Combat" })) + (autoOn ? U" ON" : U" OFF"))
            : muiDecodeGameText(text(info.name));
        updateTooltip(ui, widget, rect, pressed, longPressed, label);

        const MuiThemePalette& pal = muiSkinPalette();
        bool hasActiveLed = (autoOn || look == ButtonLook::Active);
        bool hasLed = hasActiveLed || isAutoCombat;
        MuiButtonStyle style = hasActiveLed ? MuiButtonStyle::AccentBorder : MuiButtonStyle::Normal;
        muiSkinDrawIndustrialButton(rect, ui.pixelsPerDp, U"", 0.0f, style, pressed && look != ButtonLook::Disabled, false);

        float sink = (pressed && look != ButtonLook::Disabled) ? ui.dp(1.1f) : 0.0f;
        float leftPad = ui.dp(11.0f);
        float rightPad = hasLed ? ui.dp(22.0f) : ui.dp(11.0f);
        MuiRect textRect = { rect.x + leftPad, rect.y + sink, std::max(ui.dp(20.0f), rect.w - leftPad - rightPad), rect.h };
        float textSz = muiFitTextSize(label, textRect.w, ui.dp(12.0f), ui.dp(9.0f));
        MuiColor textColor = hasActiveLed ? kSkinCrtGreenBright : (pressed ? kSkinAmber : pal.textPrimary);
        muiPushClip(textRect);
        muiDrawTextAligned(label, { textRect.x + ui.dp(0.7f), textRect.y + ui.dp(0.9f), textRect.w, textRect.h }, textSz, muiRgb(0x0E0B07, 230), MuiAlign::Center, MuiAlign::Center);
        muiDrawTextAligned(label, textRect, textSz, textColor, MuiAlign::Center, MuiAlign::Center);
        muiPopClip();

        if (hasLed) {
            // Keep LED bead strictly inside the inner flat metal face (never touching beveled edge).
            float cx = rect.right() - ui.dp(13.0f);
            float cy = rect.centerY() + sink;
            float r = ui.dp(2.8f);
            muiFillCircle(cx, cy, r + ui.dp(1.2f), muiRgb(0x10140E, 235));
            muiFillCircle(cx, cy, r, hasActiveLed ? pal.phosphorBright : pal.ledOff);
            if (hasActiveLed) {
                muiFillCircle(cx - r * 0.28f, cy - r * 0.28f, r * 0.35f, muiRgb(0xEAFFEA, 220));
            }
        }
        if (look == ButtonLook::Disabled) {
            muiFillRect(rect, muiRgb(0x000000, 120));
        }

        if (!tapped || !gEnabled || look == ButtonLook::Disabled) {
            return;
        }
        muiSkinPlayButtonSound(false);
        if (isAutoCombat) {
            settings.handheld.combat_auto = !settings.handheld.combat_auto;
            std::u32string notice = muiDecodeGameText(text({ 1345, "Auto Combat" })) + (settings.handheld.combat_auto ? U": ON" : U": OFF");
            muiNotify(muiEncodeGameText(notice).c_str(), MuiNoticeKind::Log);
            return;
        }
        if (id == HudElementId::Log) {
            gLogOpen = !gLogOpen;
            gLogScrollToEnd = true;
        } else if (id == HudElementId::PartyOrders) {
            openPartyOrders(rect);
        } else if (id == HudElementId::Skills && targetingSkill() != SKILL_INVALID) {
            sendCommand({ GameCommandType::Hud, kEventCancelTarget });
        } else {
            sendCommand(info.command);
        }
        if (closeOnTap && id != HudElementId::PartyOrders) {
            gUtilityDrawerOpen = false;
            gUtilityDrawerToggleMs = ui.now;
        }
    }

    // Renders the active hand inside a curved CRT well with optional swap corner pill.
    void drawRetroSingleWeaponBay(MuiContext& ui, const MuiRect& rect, bool allowSwapBadge)
    {
        Hand activeHand = interfaceGetCurrentHand();
        gElementRects[static_cast<int>(activeHand == HAND_LEFT ? HudElementId::HandLeft : HudElementId::HandRight)] = rect;
        buildHand(ui, rect, activeHand);

        if (allowSwapBadge) {
            float swapW = ui.dp(24.0f);
            float swapH = ui.dp(20.0f);
            MuiRect swapRect = { rect.x + ui.dp(5.0f), rect.y + ui.dp(5.0f), swapW, swapH };
            bool sp = false;
            if (ui.touchable("hud.swap_hand_mini", swapRect, &sp) && gEnabled) {
                muiSkinPlayButtonSound(false);
                sendCommand({ GameCommandType::SwapHands });
            }
            muiSkinDrawSlot(swapRect, ui.pixelsPerDp, sp, sp);
            muiDrawTextAligned(U"\u21C4", swapRect, ui.dp(11.0f), kSkinAmber, MuiAlign::Center, MuiAlign::Center);
        }
    }

    // Circular bronze Vault Boy Mechanical Wheel trigger (thumb-friendly on Phone & available across all 3 devices).
    void drawRetroWheelMedallion(MuiContext& ui, const MuiRect& bounds)
    {
        bool pressed = false;
        bool longPressed = false;
        bool tapped = ui.touchable("hud.wheel_trigger", bounds, &pressed, &longPressed);
        gElementRects[static_cast<int>(HudElementId::RadialSystem)] = bounds;

        float sink = pressed ? ui.dp(1.2f) : 0.0f;
        float size = std::min(bounds.w, bounds.h);
        MuiRect medRect = { bounds.centerX() - size * 0.5f, bounds.y + sink, size, size };
        muiSkinDrawRoundCastShadow(medRect.centerX(), medRect.centerY(), size * 0.45f, ui.pixelsPerDp, pressed ? 0.35f : 1.15f);

        MuiColor tint = pressed ? MuiColor { 225, 215, 195, 255 } : MuiColor { 255, 255, 255, 255 };
        if (!muiRetroDrawUiIcon(RetroUiIconId::HudWheelBtn, medRect, tint)) {
            muiSkinDrawRedButton(medRect, ui.pixelsPerDp, U"", 0.0f, pressed, false, false);
        }

        // Compact riveted brass nameplate at the bottom rim for instant discoverability.
        std::u32string wheelLbl = muiDecodeGameText(text({ 1974, "Wheel" }));
        float pillW = std::clamp(size * 0.86f, ui.dp(36.0f), ui.dp(54.0f));
        float pillH = ui.dp(16.0f);
        MuiRect pill = { medRect.centerX() - pillW * 0.5f, medRect.bottom() - pillH * 0.62f, pillW, pillH };
        muiSkinDrawTooltipFrame(pill, ui.pixelsPerDp);
        float sz = muiFitTextSize(wheelLbl, pill.w - ui.dp(6.0f), ui.dp(10.5f), ui.dp(8.5f));
        muiDrawTextAligned(wheelLbl, pill, sz, pressed ? kSkinFocusGold : kSkinAmber, MuiAlign::Center, MuiAlign::Center);

        if (longPressed && gEnabled) {
            muiSkinPlayButtonSound(false);
            touchHudOpenTacticalRadial();
        } else if (tapped && gEnabled) {
            muiSkinPlayButtonSound(false);
            touchHudOpenSystemRadial();
        }
    }

    // Cycles the active weapon's attack mode (or starts combat when out of combat).
    void cycleRetroWeaponModeOrCombat()
    {
        if (!gEnabled) {
            return;
        }
        if (isInCombat()) {
            InterfaceItemAction actions[INTERFACE_ITEM_ACTION_COUNT];
            int n = interfaceGetAvailableItemActions(actions, INTERFACE_ITEM_ACTION_COUNT);
            if (n > 1) {
                InterfaceItemAction cur = interfaceGetCurrentItemAction();
                int curIdx = 0;
                for (int i = 0; i < n; i++) {
                    if (actions[i] == cur) {
                        curIdx = i;
                        break;
                    }
                }
                sendCommand({ GameCommandType::Hud, kEventModeBase + ((curIdx + 1) % n) });
            }
        } else {
            sendCommand({ GameCommandType::StartCombat });
        }
    }

    // Renders the tactile heavy-rust Phone/Drawer Weapon & Action Pod with physical
    // Swap Lever, full-width large 10-bulb AP strip, enlarged curved CRT well, Toggle Mode switch & Ruby Dome.
    void drawRetroWeaponPod(MuiContext& ui, const MuiRect& pod, bool endTurn, bool endCombat, bool tacticalView)
    {
        gExtraHudAvoidRects.push_back(pod);
        muiSkinDrawMetalPanel(pod, ui.pixelsPerDp, true, false);
        // Riveted ChassisPanel border is ~17.4dp thick; 20x19dp inset guarantees every
        // control (including 3D drop shadows) sits 100% strictly inside the inner steel cavity!
        MuiRect pIn = pod.inset(ui.dp(20.0f), ui.dp(18.0f));

        // 1) Left vertical mechanical Swap-Hand Lever (`换手`).
        float leverColW = ui.dp(34.0f);
        MuiRect leverRect = { pIn.x, pIn.y, leverColW, pIn.h };
        bool swapPressed = false;
        if (ui.touchable("hud.swap_hand_lever", leverRect, &swapPressed) && gEnabled) {
            muiSkinPlayButtonSound(false);
            sendCommand({ GameCommandType::SwapHands });
        }
        float leverArtH = std::max(leverRect.h - ui.dp(14.0f), ui.dp(34.0f));
        muiSkinDrawSwapLever({ leverRect.x, leverRect.y, leverRect.w, leverArtH }, ui.pixelsPerDp, swapPressed);
        std::u32string swapLbl = muiDecodeGameText(text({ 1975, "Swap" }));
        muiDrawTextAligned(swapLbl, { leverRect.x - ui.dp(2.0f), leverRect.bottom() - ui.dp(13.0f), leverRect.w + ui.dp(4.0f), ui.dp(13.0f) },
            muiFitTextSize(swapLbl, leverRect.w + ui.dp(2.0f), ui.dp(10.0f), ui.dp(8.0f)),
            swapPressed ? kSkinFocusGold : kSkinBronze, MuiAlign::Center, MuiAlign::Center);

        // 2) Full-width generous AP bulb strip spanning across Weapon Well + Action Column so AP bulbs are large & crystal clear!
        float midGap = ui.dp(6.0f);
        float crtX = leverRect.right() + midGap;
        float mainW = std::max(pIn.right() - crtX, ui.dp(160.0f));
        float apH = ui.dp(24.0f);
        MuiRect apRect = { crtX, pIn.y, mainW, apH };
        gElementRects[static_cast<int>(HudElementId::Status)] = apRect;
        buildStatus(ui, apRect);

        // 3) Lower row: Roomy Weapon CRT Well (left) + Mode Toggle & Ruby-Red Combat Action (right).
        float bodyY = apRect.bottom() + ui.dp(5.0f);
        float bodyH = std::max(pIn.bottom() - bodyY, ui.dp(44.0f));
        float rightColW = std::clamp(mainW * 0.46f, ui.dp(108.0f), ui.dp(146.0f));
        float crtW = std::max(mainW - rightColW - midGap, ui.dp(88.0f));
        MuiRect weaponWell = { crtX, bodyY, crtW, bodyH };
        drawRetroSingleWeaponBay(ui, weaponWell, false);

        // Attack Modes strip floats cleanly above the pod during combat.
        MuiRect modesRect = { pod.x, pod.y - ui.dp(38.0f), pod.w, ui.dp(34.0f) };
        gElementRects[static_cast<int>(HudElementId::Modes)] = modesRect;
        if (isInCombat()) {
            buildModes(ui, modesRect);
        }

        float rx = weaponWell.right() + midGap;
        float rw = std::max(pIn.right() - rx, ui.dp(24.0f));
        float actY = bodyY;
        float actH = std::max(bodyH - ui.dp(1.0f), ui.dp(36.0f));
        float rightBound = pIn.right() - ui.dp(1.0f);

        if (gCombatButtonsVisible) {
            float ovW = ui.dp(28.0f);
            MuiRect ovRect = { rightBound - ovW, actY, ovW, actH };
            MuiRect redRect = { rx, actY, std::max(ovRect.x - ui.dp(4.0f) - rx, ui.dp(44.0f)), actH };
            HudElementId primaryId = (endTurn || !endCombat) ? HudElementId::EndTurn : HudElementId::EndCombat;
            gElementRects[static_cast<int>(primaryId)] = redRect;
            buildButton(ui, primaryId, redRect, false);

            bool ovP = false;
            if (ui.touchable("hud.combat_overflow", ovRect, &ovP)) {
                muiSkinPlayButtonSound(false);
                gCombatOverflowOpen = !gCombatOverflowOpen;
                gCombatOverflowToggleMs = ui.now;
            }
            muiSkinDrawIndustrialButton(ovRect, ui.pixelsPerDp, U"", 0.0f,
                gCombatOverflowOpen ? MuiButtonStyle::Primary : MuiButtonStyle::Normal, ovP, false);
            {
                MuiColor dotCol = gCombatOverflowOpen ? kSkinFocusGold : kSkinBronze;
                float dotR = ui.dp(2.0f);
                float dotGap = ui.dp(5.5f);
                for (int d = -1; d <= 1; d++) {
                    muiFillCircle(ovRect.centerX(), ovRect.centerY() + d * dotGap, dotR, dotCol);
                }
            }

            if (settings.handheld.combat_auto) {
                muiFillCircle(ovRect.right() - ui.dp(7.5f), ovRect.y + ui.dp(7.5f), ui.dp(2.4f), muiSkinPalette().phosphorBright);
            }

            drawRetroCombatOverflowTray(ui, pod.right(), modesRect.y, primaryId, endCombat, tacticalView);
            if (!gCombatOverflowOpen) {
                float autoW = ui.dp(82.0f);
                MuiRect autoRect = { pod.right() - autoW, modesRect.y - ui.dp(40.0f), autoW, ui.dp(36.0f) };
                gElementRects[static_cast<int>(HudElementId::AutoCombat)] = autoRect;
                buildButton(ui, HudElementId::AutoCombat, autoRect, false);
            }
        } else {
            // Left: bolted toggle switch for Mode/Reload; Right: chunky glossy Ruby-Red Combat action bar!
            float togW = std::min(ui.dp(40.0f), rw * 0.34f);
            MuiRect togRect = { rx, actY, togW, actH };
            bool togP = false;
            if (ui.touchable("hud.pod_mode_toggle", togRect, &togP) && gEnabled) {
                muiSkinPlayButtonSound(false);
                cycleRetroWeaponModeOrCombat();
            }
            float plateSz = std::min(togRect.w, std::max(togRect.h - ui.dp(14.0f), ui.dp(26.0f)));
            muiSkinDrawTogglePlate({ togRect.centerX() - plateSz * 0.5f, togRect.y + ui.dp(2.0f), plateSz, plateSz }, ui.pixelsPerDp, togP);
            std::u32string modeLbl = muiDecodeGameText(text({ 1976, "Mode" }));
            muiDrawTextAligned(modeLbl, { togRect.x - ui.dp(2.0f), togRect.bottom() - ui.dp(12.0f), togRect.w + ui.dp(4.0f), ui.dp(12.0f) },
                muiFitTextSize(modeLbl, togRect.w + ui.dp(2.0f), ui.dp(9.5f), ui.dp(8.0f)),
                togP ? kSkinFocusGold : kSkinBronze, MuiAlign::Center, MuiAlign::Center);

            float actX = togRect.right() + ui.dp(5.0f);
            MuiRect actRect = { actX, actY, std::max(rightBound - actX, ui.dp(44.0f)), actH };
            bool sp = false;
            if (ui.touchable("hud.phone_start_combat", actRect, &sp) && gEnabled) {
                muiSkinPlayButtonSound(true);
                sendCommand({ GameCommandType::StartCombat });
            }
            muiSkinDrawRedButton(actRect, ui.pixelsPerDp, muiDecodeGameText(text(kTextStartCombat)), ui.dp(kUiFontHudDp), sp, true, false);
        }
    }

    // Complete Three-Device Progressive Disclosure Heavy-Rust Pip-Boy HUD.
    // Supports user-selectable Quick Menu Style (`hud_menu_style`) across all 3 devices:
    //   0 = Mechanical Wheel (default on all devices)
    //   1 = Slide-Out Utility Drawer (upgraded wide 2-column touch grid)
    //   2 = 1998 Classic Centered Bottom Steel Dock
    void buildRetroHud(MuiContext& ui)
    {
        const UiFormFactor form = muiCurrentFormFactor();
        const int menuStyle = std::clamp(settings.handheld.hud_menu_style, 0, 2);
        const bool gamepadActive = gamepadIsActive();
        const bool baseInteractive = ui.isInteractive;
        const bool partyOrders = partyOrdersAvailable();
        const bool tacticalView = settings.enhancements.tactical_view;

        if (gCombatButtonsEnabled) {
            CombatEndOutlook outlook = combatEndOutlook();
            if (outlook != gCombatEndOutlook) {
                gCombatEndOutlook = outlook;
                gEndTurnConfirm.reset();
                gEndTurnConfirmButton = HudElementId::Count;
            }
        }
        const bool bySituation = settings.enhancements.combat_end_buttons_by_situation;
        const bool endTurn = !bySituation || gCombatEndOutlook != CombatEndOutlook::EndsThisRound;
        const bool endCombat = !bySituation || gCombatEndOutlook != CombatEndOutlook::Refused;

        if (!partyOrders && muiIsActionListOpen("hud.orders")) {
            muiCloseActionList();
        }

        const MuiRect screen = ui.screenRect();
        const MuiRect safe = ui.safeRect();
        const float margin = ui.dp(6.0f);
        const float hintReserve = gamepadActive ? ui.dp(22.0f) : 0.0f;

        ui.isInteractive = baseInteractive && !muiRadialIsOpen();
        muiSetLayerAlpha(1.0f);

        MuiRect vitalsRect{};
        MuiRect logBounds{};
        MuiRect toastBounds{};
        float cancelLeft = safe.x + ui.dp(32.0f);
        float cancelRight = safe.right() - ui.dp(240.0f);

        // Determine active layout mode from form factor + user's Quick Menu Style preference.
        const bool useClassicDock = (menuStyle == 2) || (form == UiFormFactor::Tablet && menuStyle == 0);
        const bool useSlideDrawer = (menuStyle == 1);

        if (!useClassicDock && !useSlideDrawer && form == UiFormFactor::Handheld) {
            // =====================================================================
            // 1. HANDHELD WHEEL MODE: >90% open viewport + compact Pip-Boy console
            // =====================================================================
            vitalsRect = { safe.x + margin, safe.y + margin, ui.dp(196.0f), ui.dp(40.0f) };
            buildStatusCapsule(ui, vitalsRect);
            if (ui.touchable("hud.vitals_toggle", vitalsRect)) {
                muiSkinPlayButtonSound(false);
                gVitalsTooltipOpen = !gVitalsTooltipOpen;
            }

            drawRetroTopRightLatches(ui, safe, false, !gamepadActive);

            // Optional compact bottom-left Vault Boy Wheel medallion when playing handheld by touch.
            if (!gamepadActive) {
                float wheelSz = ui.dp(50.0f);
                drawRetroWheelMedallion(ui, { safe.x + margin + ui.dp(4.0f), safe.bottom() - hintReserve - margin - wheelSz - ui.dp(6.0f), wheelSz, wheelSz });
            }

            // Bottom-Right: compact heavy-rust Pip-Boy Weapon Console with [Y]/[X] hardware caps.
            float wW = std::min(ui.dp(250.0f), safe.w * 0.46f);
            float wH = ui.dp(108.0f);
            MuiRect weaponConsole = { safe.right() - margin - wW, safe.bottom() - hintReserve - margin - wH, wW, wH };
            gExtraHudAvoidRects.push_back(weaponConsole);
            muiSkinDrawMetalPanel(weaponConsole, ui.pixelsPerDp, true, false);

            MuiRect wIn = weaponConsole.inset(ui.dp(19.0f), ui.dp(19.0f));
            MuiRect apRect = { wIn.x, wIn.y, wIn.w, ui.dp(18.0f) };
            gElementRects[static_cast<int>(HudElementId::Status)] = apRect;
            buildStatus(ui, apRect);

            float capColW = ui.dp(28.0f);
            MuiRect crtBay = { wIn.x, apRect.bottom() + ui.dp(4.0f), std::max(wIn.w - capColW - ui.dp(5.0f), ui.dp(74.0f)), std::max(wIn.bottom() - apRect.bottom() - ui.dp(4.0f), ui.dp(38.0f)) };
            drawRetroSingleWeaponBay(ui, crtBay, false);

            float capSz = std::min(capColW, (crtBay.h - ui.dp(4.0f)) * 0.5f);
            MuiRect yCap = { crtBay.right() + ui.dp(5.0f), crtBay.y, capSz, capSz };
            bool yp = false;
            if (ui.touchable("hud.hw_swap", yCap, &yp) && gEnabled) {
                muiSkinPlayButtonSound(false);
                sendCommand({ GameCommandType::SwapHands });
            }
            muiSkinDrawRedButton(yCap, ui.pixelsPerDp, U"Y", ui.dp(10.5f), yp, false, false);

            MuiRect xCap = { yCap.x, yCap.bottom() + ui.dp(4.0f), capSz, capSz };
            bool xp = false;
            if (ui.touchable("hud.hw_mode", xCap, &xp) && gEnabled) {
                muiSkinPlayButtonSound(false);
                cycleRetroWeaponModeOrCombat();
            }
            muiSkinDrawRedButton(xCap, ui.pixelsPerDp, U"X", ui.dp(10.5f), xp, false, false);

            if (gCombatButtonsVisible) {
                drawRetroCombatBar(ui, weaponConsole.right(), weaponConsole.y - ui.dp(5.0f), endTurn, endCombat, tacticalView);
            }

            float leftEdge = gamepadActive ? (safe.x + margin) : (safe.x + margin + ui.dp(62.0f));
            logBounds = { leftEdge, vitalsRect.bottom() + ui.dp(22.0f), std::min(weaponConsole.x - leftEdge - ui.dp(12.0f), safe.w * 0.46f), std::max(safe.bottom() - hintReserve - vitalsRect.bottom() - ui.dp(30.0f), ui.dp(80.0f)) };
            float toastH = ui.dp(92.0f);
            toastBounds = { leftEdge, safe.bottom() - hintReserve - margin - toastH, std::min(weaponConsole.x - leftEdge - ui.dp(12.0f), screen.w * 0.40f), toastH };
            cancelLeft = leftEdge;
            cancelRight = weaponConsole.x - ui.dp(8.0f);
        } else if (!useClassicDock) {
            // =====================================================================
            // 2. PHONE / TOUCH WHEEL OR SLIDE-DRAWER MODE + RICH WEAPON POD
            // =====================================================================
            float podW = std::clamp(safe.w * 0.54f, ui.dp(324.0f), ui.dp(396.0f));
            float podH = ui.dp(136.0f);
            MuiRect pod = { safe.right() - margin - podW, safe.bottom() - hintReserve - margin - podH, podW, podH };

            float leftSafe = safe.x + margin;
            if (useSlideDrawer) {
                // Optional Slide-Out Utility Drawer: clean single-column stacked buttons strictly inside the riveted frame!
                float handleW = ui.dp(24.0f);
                float handleH = std::clamp(safe.h * 0.30f, ui.dp(78.0f), ui.dp(122.0f));
                float drawerW = std::clamp(safe.w * 0.24f, ui.dp(154.0f), ui.dp(188.0f));
                float slide = muiDisclosureSlideProgress(gUtilityDrawerOpen, gUtilityDrawerToggleMs, ui.now, muiReduceMotion());

                float vitalsX = safe.x + margin + (slide > 0.05f ? (drawerW * slide + ui.dp(6.0f)) : (handleW + ui.dp(6.0f)));
                vitalsRect = { vitalsX, safe.y + margin, std::min(ui.dp(194.0f), safe.w * 0.42f), ui.dp(40.0f) };
                buildStatusCapsule(ui, vitalsRect);
                if (ui.touchable("hud.vitals_toggle", vitalsRect)) {
                    muiSkinPlayButtonSound(false);
                    gVitalsTooltipOpen = !gVitalsTooltipOpen;
                }

                drawRetroTopRightLatches(ui, safe, true, true);
                drawRetroWeaponPod(ui, pod, endTurn, endCombat, tacticalView);

                if (slide > 0.01f) {
                    float drawerH = safe.h - margin * 2.0f;
                    float dx = safe.x - drawerW * (1.0f - slide);
                    MuiRect drawer = { dx, safe.y + margin, drawerW, drawerH };
                    gExtraHudAvoidRects.push_back(drawer);
                    ui.region(drawer);

                    float prevA = muiLayerAlpha();
                    muiSetLayerAlpha(prevA * std::clamp(slide * 1.15f, 0.0f, 1.0f));
                    muiSkinDrawMetalPanel(drawer, ui.pixelsPerDp, true, false);

                    // Generous 19dp inset keeps title, close stud, and all buttons 100% clear of the riveted border!
                    MuiRect dIn = drawer.inset(ui.dp(19.0f), ui.dp(18.0f));
                    float headH = ui.dp(26.0f);
                    MuiRect closeStud = { dIn.right() - ui.dp(24.0f), dIn.y + ui.dp(1.0f), ui.dp(24.0f), ui.dp(24.0f) };
                    bool cp = false;
                    if (ui.touchable("hud.drawer_close", closeStud, &cp)) {
                        muiSkinPlayButtonSound(false);
                        gUtilityDrawerOpen = false;
                        gUtilityDrawerToggleMs = ui.now;
                    }
                    muiSkinDrawRedButton(closeStud, ui.pixelsPerDp, U"\u00D7", ui.dp(12.0f), cp, false, false);
                    MuiRect titleR = { dIn.x + ui.dp(2.0f), dIn.y, std::max(closeStud.x - dIn.x - ui.dp(6.0f), ui.dp(40.0f)), headH };
                    muiPushClip(titleR);
                    muiDrawTextAligned(muiDecodeGameText(text({ 1961, "Tools" })), titleR, ui.dp(12.5f), kSkinAmber, MuiAlign::Start, MuiAlign::Center);
                    muiPopClip();

                    std::vector<HudElementId> drawerItems = {
                        HudElementId::Inventory,
                        HudElementId::Character,
                        HudElementId::Pipboy,
                        HudElementId::Map,
                        HudElementId::AutoCombat,
                        HudElementId::Sneak,
                        HudElementId::Highlight,
                        HudElementId::Skills,
                        HudElementId::QuickSave,
                        HudElementId::QuickLoad,
                        HudElementId::Log,
                    };
                    if (partyOrders) {
                        drawerItems.push_back(HudElementId::PartyOrders);
                    }

                    MuiRect listRect = { dIn.x, dIn.y + headH + ui.dp(8.0f), dIn.w, std::max(dIn.bottom() - (dIn.y + headH + ui.dp(8.0f)), ui.dp(60.0f)) };
                    float itemGap = ui.dp(6.0f);
                    float itemH = ui.dp(38.0f);
                    float contentH = drawerItems.size() * itemH + std::max<int>(static_cast<int>(drawerItems.size()) - 1, 0) * itemGap;
                    float scroll = ui.scroll("hud.utility_drawer.list", listRect, contentH, false);
                    muiPushClip(listRect);
                    float iy = listRect.y - scroll;
                    for (HudElementId eid : drawerItems) {
                        MuiRect ir = { listRect.x, iy, listRect.w, itemH };
                        if (ir.bottom() >= listRect.y && ir.y <= listRect.bottom()) {
                            drawRetroDrawerAction(ui, ir, eid, true);
                        }
                        iy += itemH + itemGap;
                    }
                    muiPopClip();
                    muiSetLayerAlpha(prevA);
                }

                float handleX = safe.x + drawerW * slide;
                MuiRect handleRect = { handleX, safe.centerY() - handleH * 0.5f, handleW, handleH };
                gExtraHudAvoidRects.push_back(handleRect);
                if (muiDisclosureDrawerHandle(ui, "hud.drawer_handle", handleRect, gUtilityDrawerOpen)) {
                    gUtilityDrawerOpen = !gUtilityDrawerOpen;
                    gUtilityDrawerToggleMs = ui.now;
                }
                leftSafe = safe.x + handleW + ui.dp(10.0f);
            } else {
                // Default Phone Mechanical Wheel Mode: ZERO tiny edge handle; large bottom-left thumb Wheel Medallion!
                vitalsRect = { safe.x + margin, safe.y + margin, std::min(ui.dp(194.0f), safe.w * 0.42f), ui.dp(40.0f) };
                buildStatusCapsule(ui, vitalsRect);
                if (ui.touchable("hud.vitals_toggle", vitalsRect)) {
                    muiSkinPlayButtonSound(false);
                    gVitalsTooltipOpen = !gVitalsTooltipOpen;
                }

                drawRetroTopRightLatches(ui, safe, true, true);
                drawRetroWeaponPod(ui, pod, endTurn, endCombat, tacticalView);

                // Large thumb-friendly circular bronze Vault Boy Mechanical Wheel Medallion in bottom-left arc!
                float wheelSz = ui.dp(58.0f);
                MuiRect wheelRect = { safe.x + margin + ui.dp(6.0f), safe.bottom() - hintReserve - margin - wheelSz - ui.dp(8.0f), wheelSz, wheelSz };
                drawRetroWheelMedallion(ui, wheelRect);
                leftSafe = wheelRect.right() + ui.dp(10.0f);
            }

            logBounds = { leftSafe, vitalsRect.bottom() + ui.dp(22.0f), std::max(pod.x - leftSafe - ui.dp(8.0f), ui.dp(140.0f)), std::max(safe.bottom() - hintReserve - vitalsRect.bottom() - ui.dp(28.0f), ui.dp(80.0f)) };
            float toastH = ui.dp(86.0f);
            toastBounds = { leftSafe, safe.bottom() - hintReserve - margin - toastH, std::max(pod.x - leftSafe - ui.dp(8.0f), ui.dp(120.0f)), toastH };
            cancelLeft = leftSafe;
            cancelRight = pod.x - ui.dp(8.0f);
        } else {
            // =====================================================================
            // 3. TABLET / CLASSIC 1998 CENTERED BOTTOM STEEL DECK (v3 Complete)
            // =====================================================================
            drawRetroTopRightLatches(ui, safe, true, false);

            float consoleLo = std::min(ui.dp(580.0f), safe.w);
            float consoleHi = std::max(consoleLo, std::min(ui.dp(menuStyle == 2 ? 872.0f : 804.0f), std::max(ui.dp(1.0f), safe.w - margin * 2.0f)));
            float consoleW = std::clamp(safe.w * (menuStyle == 2 ? 0.90f : 0.86f), consoleLo, consoleHi);
            consoleW = std::min(consoleW, std::max(ui.dp(1.0f), safe.w));
            float consoleH = ui.dp(124.0f);
            MuiRect console = {
                std::clamp(safe.centerX() - consoleW * 0.5f, safe.x, std::max(safe.x, safe.right() - consoleW)),
                safe.bottom() - hintReserve - margin - consoleH,
                consoleW,
                consoleH,
            };

            gExtraHudAvoidRects.push_back(console);
            muiSkinDrawMetalPanel(console, ui.pixelsPerDp, true, false);

            MuiRect cIn = console.inset(ui.dp(19.0f), ui.dp(18.0f));
            float bayGap = ui.dp(7.0f);
            float auxW = ui.dp(38.0f);
            float usableW = std::max(ui.dp(1.0f), cIn.w - auxW - bayGap * 4.0f);
            float logBayW = usableW * (menuStyle == 2 ? 0.23f : 0.27f);
            float wepBayW = usableW * (menuStyle == 2 ? 0.40f : 0.34f);
            float ledBayW = usableW * (menuStyle == 2 ? 0.14f : 0.16f);
            float btnBayW = usableW * (menuStyle == 2 ? 0.23f : 0.23f);

            // --- Bay 1: Wrapped Recessed CRT Micro-Log Ticker + Raised `▲ 日志` & `声呐扫描` Latches ---
            MuiRect logBay = { cIn.x, cIn.y, logBayW, cIn.h };
            muiSkinDrawCrtPanel(logBay, ui.pixelsPerDp, true);
            {
                // Generous inset keeps wrapped CRT text strictly inside the dark curved glass (zero bezel overflow).
                MuiRect textIn = logBay.inset(ui.dp(14.0f), ui.dp(11.0f));
                if (textIn.w > ui.dp(24.0f) && textIn.h > ui.dp(14.0f)) {
                    muiPushClip(textIn);
                    float msgSz = ui.dp(10.5f);
                    float lineH = muiLineHeight(msgSz);
                    std::vector<std::u32string> wrappedLines;
                    int scanStart = std::max(0, static_cast<int>(gMessages.size()) - 4);
                    for (int i = scanStart; i < static_cast<int>(gMessages.size()); i++) {
                        std::u32string raw = muiDecodeGameText(gMessages[static_cast<size_t>(i)].c_str());
                        std::vector<std::u32string> parts = muiWrapText(raw, textIn.w, msgSz);
                        wrappedLines.insert(wrappedLines.end(), parts.begin(), parts.end());
                    }
                    int maxVisible = std::max(1, static_cast<int>(std::floor((textIn.h + ui.dp(1.0f)) / (lineH + ui.dp(1.5f)))));
                    int startIdx = std::max(0, static_cast<int>(wrappedLines.size()) - maxVisible);
                    float ly = textIn.y;
                    for (int i = startIdx; i < static_cast<int>(wrappedLines.size()); i++) {
                        muiDrawText(wrappedLines[static_cast<size_t>(i)], textIn.x, ly, msgSz, kSkinCrtGreenBright);
                        ly += lineH + ui.dp(1.5f);
                    }
                    muiPopClip();
                }
            }

            float logLatchW = ui.dp(70.0f);
            float logLatchH = ui.dp(23.0f);
            MuiRect logLatch = { console.x + ui.dp(16.0f), console.y - logLatchH + ui.dp(2.0f), logLatchW, logLatchH };
            gElementRects[static_cast<int>(HudElementId::Log)] = logLatch;
            std::u32string logLbl = (gLogOpen ? U"\u25BC " : U"\u25B2 ") + muiDecodeGameText(text({ 1957, "Log" }));
            if (muiDisclosureFoldLatch(ui, "hud.10", logLatch, logLbl, gLogOpen, !gMessages.empty())) {
                gLogOpen = !gLogOpen;
                gLogScrollToEnd = true;
            }

            // 1-tap Progressive Quest Sense Pulse & Item Highlight quick latch right next to `▲ 日志`!
            {
                std::u32string senseLbl = muiDecodeGameText(text({ 1562, "Sonar Scan" }));
                float senseW = std::clamp(muiTextWidth(senseLbl, ui.dp(10.5f)) + ui.dp(30.0f), ui.dp(76.0f), ui.dp(104.0f));
                MuiRect senseLatch = { logLatch.right() + ui.dp(6.0f), console.y - logLatchH + ui.dp(2.0f), senseW, logLatchH };
                gExtraHudAvoidRects.push_back(senseLatch);
                bool senseLit = questGuidanceIsSensePulseActive() || gHighlightActive;
                bool sp = false;
                bool slp = false;
                bool stapped = ui.touchable("hud.sense_latch", senseLatch, &sp, &slp);
                muiSkinDrawFoldLatch(senseLatch, ui.pixelsPerDp, questGuidanceIsSensePulseActive(), senseLit, sp);
                MuiRect lblR = { senseLatch.x + ui.dp(18.0f), senseLatch.y, std::max(ui.dp(24.0f), senseLatch.w - ui.dp(24.0f)), senseLatch.h };
                muiDrawTextAligned(senseLbl, lblR, muiFitTextSize(senseLbl, lblR.w, ui.dp(10.5f), ui.dp(8.5f)),
                    senseLit ? muiSkinPalette().phosphorBright : kSkinAmber, MuiAlign::Center, MuiAlign::Center);
                if (slp && gEnabled) {
                    muiSkinPlayButtonSound(false);
                    sendCommand({ GameCommandType::Hud, kEventHighlight });
                } else if (stapped && gEnabled) {
                    sendCommand({ GameCommandType::Hud, kEventSearchPulse });
                }
            }

            // --- Bay 2: Aspect-True AP Bulb Strip + Swap Lever + Weapon CRT + (Classic Dock: Mode & Combat Action!) ---
            MuiRect wepCol = { logBay.right() + bayGap, cIn.y, wepBayW, cIn.h };
            MuiRect apRect = { wepCol.x, wepCol.y, wepCol.w, ui.dp(22.0f) };
            gElementRects[static_cast<int>(HudElementId::Status)] = apRect;
            buildStatus(ui, apRect);

            float wepRowY = apRect.bottom() + ui.dp(4.0f);
            float wepRowH = std::max(wepCol.bottom() - wepRowY, ui.dp(42.0f));
            float swapW = ui.dp(28.0f);
            MuiRect swapRect = { wepCol.x, wepRowY, swapW, wepRowH };
            bool swapP = false;
            if (ui.touchable("hud.swap_hand_mini", swapRect, &swapP) && gEnabled) {
                muiSkinPlayButtonSound(false);
                sendCommand({ GameCommandType::SwapHands });
            }
            muiSkinDrawSwapLever(swapRect, ui.pixelsPerDp, swapP);

            if (menuStyle == 2) {
                // Classic 1998 Dock: Always expose dedicated Mode toggle + chunky Ruby-Red Attack/Combat/End-Turn controls right beside Weapon Bay!
                float combatActW = std::clamp(wepCol.w * 0.36f, ui.dp(92.0f), ui.dp(122.0f));
                float wepWellX = swapRect.right() + ui.dp(4.0f);
                float wepWellW = std::max(wepCol.right() - combatActW - ui.dp(5.0f) - wepWellX, ui.dp(84.0f));
                MuiRect wepWell = { wepWellX, wepRowY, wepWellW, wepRowH };
                drawRetroSingleWeaponBay(ui, wepWell, false);

                float actX = wepWell.right() + ui.dp(5.0f);
                float actW = std::max(wepCol.right() - actX, ui.dp(60.0f));
                if (gCombatButtonsVisible) {
                    float ovW = ui.dp(26.0f);
                    MuiRect ovRect = { wepCol.right() - ovW, wepRowY, ovW, wepRowH };
                    MuiRect redRect = { actX, wepRowY, std::max(ovRect.x - ui.dp(4.0f) - actX, ui.dp(44.0f)), wepRowH };
                    HudElementId primaryId = (endTurn || !endCombat) ? HudElementId::EndTurn : HudElementId::EndCombat;
                    gElementRects[static_cast<int>(primaryId)] = redRect;
                    buildButton(ui, primaryId, redRect, false);

                    bool ovP = false;
                    if (ui.touchable("hud.combat_overflow", ovRect, &ovP)) {
                        muiSkinPlayButtonSound(false);
                        gCombatOverflowOpen = !gCombatOverflowOpen;
                        gCombatOverflowToggleMs = ui.now;
                    }
                    muiSkinDrawIndustrialButton(ovRect, ui.pixelsPerDp, U"", 0.0f,
                        gCombatOverflowOpen ? MuiButtonStyle::Primary : MuiButtonStyle::Normal, ovP, false);
                    {
                        MuiColor dotCol = gCombatOverflowOpen ? kSkinFocusGold : kSkinBronze;
                        float dotR = ui.dp(2.0f);
                        float dotGap = ui.dp(5.5f);
                        for (int d = -1; d <= 1; d++) {
                            muiFillCircle(ovRect.centerX(), ovRect.centerY() + d * dotGap, dotR, dotCol);
                        }
                    }
                    if (settings.handheld.combat_auto) {
                        muiFillCircle(ovRect.right() - ui.dp(7.5f), ovRect.y + ui.dp(7.5f), ui.dp(2.4f), muiSkinPalette().phosphorBright);
                    }

                    float combatRight = gUtilityDrawerOpen ? (console.right() - ui.dp(228.0f)) : wepCol.right();
                    // Anchor above modesRect (top = console.y - 38dp) just like Phone branch so
                    // overflow tray / AutoCombat never overlap weapon mode buttons.
                    drawRetroCombatOverflowTray(ui, combatRight, console.y - ui.dp(38.0f), primaryId, endCombat, tacticalView);
                    if (!gCombatOverflowOpen) {
                        float autoW = ui.dp(82.0f);
                        MuiRect autoRect = { combatRight - autoW, console.y - ui.dp(80.0f), autoW, ui.dp(36.0f) };
                        gElementRects[static_cast<int>(HudElementId::AutoCombat)] = autoRect;
                        buildButton(ui, HudElementId::AutoCombat, autoRect, false);
                    }
                } else {
                    gCombatOverflowOpen = false;
                    float togW = std::min(ui.dp(34.0f), actW * 0.34f);
                    MuiRect togRect = { actX, wepRowY, togW, wepRowH };
                    bool togP = false;
                    if (ui.touchable("hud.dock_mode_toggle", togRect, &togP) && gEnabled) {
                        muiSkinPlayButtonSound(false);
                        cycleRetroWeaponModeOrCombat();
                    }
                    float plateSz = std::min(togRect.w, std::max(togRect.h - ui.dp(14.0f), ui.dp(24.0f)));
                    muiSkinDrawTogglePlate({ togRect.centerX() - plateSz * 0.5f, togRect.y + ui.dp(2.0f), plateSz, plateSz }, ui.pixelsPerDp, togP);
                    std::u32string modeLbl = muiDecodeGameText(text({ 1976, "Mode" }));
                    muiDrawTextAligned(modeLbl, { togRect.x - ui.dp(2.0f), togRect.bottom() - ui.dp(12.0f), togRect.w + ui.dp(4.0f), ui.dp(12.0f) },
                        muiFitTextSize(modeLbl, togRect.w + ui.dp(2.0f), ui.dp(9.5f), ui.dp(8.0f)),
                        togP ? kSkinFocusGold : kSkinBronze, MuiAlign::Center, MuiAlign::Center);

                    float atkX = togRect.right() + ui.dp(4.0f);
                    MuiRect atkRect = { atkX, wepRowY, std::max(wepCol.right() - atkX, ui.dp(44.0f)), wepRowH };
                    bool sp = false;
                    if (ui.touchable("hud.tablet_start_combat", atkRect, &sp) && gEnabled) {
                        muiSkinPlayButtonSound(true);
                        sendCommand({ GameCommandType::StartCombat });
                    }
                    muiSkinDrawRedButton(atkRect, ui.pixelsPerDp, muiDecodeGameText(text(kTextStartCombat)), ui.dp(kUiFontHudDp), sp, true, false);
                }
            } else {
                MuiRect wepWell = { swapRect.right() + ui.dp(4.0f), wepRowY, std::max(wepCol.right() - swapRect.right() - ui.dp(4.0f), ui.dp(74.0f)), wepRowH };
                drawRetroSingleWeaponBay(ui, wepWell, false);
            }

            MuiRect modesRect = { wepCol.x - ui.dp(10.0f), console.y - ui.dp(38.0f), wepCol.w + ui.dp(20.0f), ui.dp(34.0f) };
            gElementRects[static_cast<int>(HudElementId::Modes)] = modesRect;
            if (isInCombat()) {
                buildModes(ui, modesRect);
            }

            // --- Bay 3: Vertically Stacked Smoked-Glass HP (top) over AC (bottom) Fixed-Aspect 7-Seg LEDs ---
            MuiRect ledCol = { wepCol.right() + bayGap, cIn.y, ledBayW, cIn.h };
            vitalsRect = ledCol;
            gElementRects[static_cast<int>(HudElementId::StatusCapsule)] = ledCol;
            if (gDude != nullptr) {
                int hp = std::max(critterGetHitPoints(gDude), 0);
                int maxHp = std::max(critterGetStat(gDude, STAT_MAXIMUM_HIT_POINTS), 1);
                int ac = std::max(critterGetStat(gDude, STAT_ARMOR_CLASS), 0);
                bool lowHp = hp < static_cast<int>(maxHp * 0.25f);
                float rowGap = ui.dp(5.0f);
                float rowH = (ledCol.h - rowGap) * 0.5f;
                float tagW = ui.dp(22.0f);

                MuiRect hpRow = { ledCol.x, ledCol.y, ledCol.w, rowH };
                muiDrawTextAligned(U"HP", { hpRow.x, hpRow.y, tagW, hpRow.h }, ui.dp(11.0f), kSkinBronze, MuiAlign::Start, MuiAlign::Center);
                muiSkinDrawLedNumber({ hpRow.x + tagW + ui.dp(2.0f), hpRow.y, std::max(hpRow.w - tagW - ui.dp(2.0f), ui.dp(32.0f)), hpRow.h }, ui.pixelsPerDp, std::to_string(hp), lowHp);

                MuiRect acRow = { ledCol.x, hpRow.bottom() + rowGap, ledCol.w, rowH };
                muiDrawTextAligned(U"AC", { acRow.x, acRow.y, tagW, acRow.h }, ui.dp(11.0f), kSkinBronze, MuiAlign::Start, MuiAlign::Center);
                muiSkinDrawLedNumber({ acRow.x + tagW + ui.dp(2.0f), acRow.y, std::max(acRow.w - tagW - ui.dp(2.0f), ui.dp(32.0f)), acRow.h }, ui.pixelsPerDp, std::to_string(ac), false);

                if (ui.touchable("hud.vitals_toggle", ledCol)) {
                    muiSkinPlayButtonSound(false);
                    gVitalsTooltipOpen = !gVitalsTooltipOpen;
                }
            }

            // --- Bay 4: Balanced Heavy-Rust Action Deck (Wheel + Combat/End Turn, OR 2x2 Plates in Classic Dock) ---
            MuiRect btnCol = { ledCol.right() + bayGap, cIn.y, btnBayW, cIn.h };
            if (menuStyle == 2) {
                // Classic 1998 Dock override: clean 2x2 symmetrical riveted plates (INV / CHA / PIP / MAP).
                const struct {
                    HudElementId id;
                    int textId;
                    const char* fallback;
                } kDockPlates[4] = {
                    { HudElementId::Inventory, 103, "INV" },
                    { HudElementId::Character, 104, "CHA" },
                    { HudElementId::Pipboy, 105, "PIP" },
                    { HudElementId::Map, 106, "MAP" },
                };
                float cellW = (btnCol.w - ui.dp(5.0f)) * 0.5f;
                float cellH = (btnCol.h - ui.dp(5.0f)) * 0.5f;
                for (int i = 0; i < 4; i++) {
                    int col = i % 2;
                    int row = i / 2;
                    MuiRect cell = { btnCol.x + col * (cellW + ui.dp(5.0f)), btnCol.y + row * (cellH + ui.dp(5.0f)), cellW, cellH };
                    gElementRects[static_cast<int>(kDockPlates[i].id)] = cell;
                    bool bp = false;
                    bool blp = false;
                    bool tapped = ui.touchable(elementWidgetId(kDockPlates[i].id), cell, &bp, &blp);
                    std::u32string lbl = muiDecodeGameText(text({ kDockPlates[i].textId, kDockPlates[i].fallback }));
                    updateTooltip(ui, elementWidgetId(kDockPlates[i].id), cell, bp, blp, lbl);
                    muiSkinDrawIndustrialButton(cell, ui.pixelsPerDp, lbl, ui.dp(12.0f), MuiButtonStyle::Normal, bp, false);
                    if (tapped && gEnabled) {
                        muiSkinPlayButtonSound(false);
                        sendCommand(kElementInfos[static_cast<int>(kDockPlates[i].id)].command);
                    }
                }
            } else {
                // Default Tablet Wheel Deck: Two balanced heavy-rust bars — Top: Vault Boy Mechanical Wheel, Bottom: Ruby-Red Action!
                float barGap = ui.dp(6.0f);
                float barH = (btnCol.h - barGap) * 0.5f;
                MuiRect wheelBar = { btnCol.x, btnCol.y, btnCol.w, barH };
                bool wp = false;
                bool wlp = false;
                bool wtapped = ui.touchable("hud.tablet_wheel_btn", wheelBar, &wp, &wlp);
                gElementRects[static_cast<int>(HudElementId::RadialSystem)] = wheelBar;
                std::u32string wLbl = muiDecodeGameText(text({ 1974, "Wheel" }));
                muiSkinDrawIndustrialButton(wheelBar, ui.pixelsPerDp, wLbl, ui.dp(kUiFontSubBtnDp), MuiButtonStyle::Normal, wp, false);
                float medSz = std::min(wheelBar.h * 0.72f, ui.dp(24.0f));
                muiRetroDrawUiIcon(RetroUiIconId::HudWheelBtn, { wheelBar.x + ui.dp(7.0f), wheelBar.centerY() - medSz * 0.5f, medSz, medSz });
                if (wlp && gEnabled) {
                    muiSkinPlayButtonSound(false);
                    touchHudOpenTacticalRadial();
                } else if (wtapped && gEnabled) {
                    muiSkinPlayButtonSound(false);
                    touchHudOpenSystemRadial();
                }

                MuiRect actBar = { btnCol.x, wheelBar.bottom() + barGap, btnCol.w, barH };
                if (gCombatButtonsVisible) {
                    float ovW = ui.dp(26.0f);
                    MuiRect ovRect = { actBar.right() - ovW, actBar.y, ovW, actBar.h };
                    MuiRect redRect = { actBar.x, actBar.y, std::max(ovRect.x - ui.dp(4.0f) - actBar.x, ui.dp(44.0f)), actBar.h };
                    HudElementId primaryId = (endTurn || !endCombat) ? HudElementId::EndTurn : HudElementId::EndCombat;
                    gElementRects[static_cast<int>(primaryId)] = redRect;
                    buildButton(ui, primaryId, redRect, false);

                    bool ovP = false;
                    if (ui.touchable("hud.combat_overflow", ovRect, &ovP)) {
                        muiSkinPlayButtonSound(false);
                        gCombatOverflowOpen = !gCombatOverflowOpen;
                        gCombatOverflowToggleMs = ui.now;
                    }
                    muiSkinDrawIndustrialButton(ovRect, ui.pixelsPerDp, U"", 0.0f,
                        gCombatOverflowOpen ? MuiButtonStyle::Primary : MuiButtonStyle::Normal, ovP, false);
                    {
                        MuiColor dotCol = gCombatOverflowOpen ? kSkinFocusGold : kSkinBronze;
                        float dotR = ui.dp(2.0f);
                        float dotGap = ui.dp(5.5f);
                        for (int d = -1; d <= 1; d++) {
                            muiFillCircle(ovRect.centerX(), ovRect.centerY() + d * dotGap, dotR, dotCol);
                        }
                    }
                    if (settings.handheld.combat_auto) {
                        muiFillCircle(ovRect.right() - ui.dp(7.5f), ovRect.y + ui.dp(7.5f), ui.dp(2.4f), muiSkinPalette().phosphorBright);
                    }

                    float combatRight = gUtilityDrawerOpen ? (console.right() - ui.dp(152.0f)) : actBar.right();
                    drawRetroCombatOverflowTray(ui, combatRight, console.y, primaryId, endCombat, tacticalView);
                    if (!gCombatOverflowOpen) {
                        float autoW = ui.dp(82.0f);
                        MuiRect autoRect = { combatRight - autoW, console.y - ui.dp(42.0f), autoW, ui.dp(36.0f) };
                        gElementRects[static_cast<int>(HudElementId::AutoCombat)] = autoRect;
                        buildButton(ui, HudElementId::AutoCombat, autoRect, false);
                    }
                } else {
                    gCombatOverflowOpen = false;
                    bool cp = false;
                    if (ui.touchable("hud.tablet_start_combat", actBar, &cp) && gEnabled) {
                        muiSkinPlayButtonSound(true);
                        sendCommand({ GameCommandType::StartCombat });
                    }
                    muiSkinDrawRedButton(actBar, ui.pixelsPerDp, muiDecodeGameText(text(kTextStartCombat)), ui.dp(kUiFontHudDp), cp, true, false);
                }
            }

            // --- Bay 5: Far-Right Hinged `▲ 辅助` Side-Drawer Toggle ---
            MuiRect auxRect = { btnCol.right() + bayGap, cIn.y, auxW, cIn.h };
            bool ap = false;
            if (ui.touchable("hud.aux_drawer", auxRect, &ap)) {
                muiSkinPlayButtonSound(false);
                gUtilityDrawerOpen = !gUtilityDrawerOpen;
                gUtilityDrawerToggleMs = ui.now;
            }
            muiSkinDrawCastShadow(auxRect, ui.pixelsPerDp, ap ? 0.3f : 0.85f, 3.0f);
            muiSkinDrawSlot(auxRect, ui.pixelsPerDp, gUtilityDrawerOpen || ap, ap);
            muiDrawTextAligned(gUtilityDrawerOpen ? U"\u25BC" : U"\u25B2", { auxRect.x, auxRect.y + ui.dp(8.0f), auxRect.w, ui.dp(18.0f) }, ui.dp(12.5f), kSkinFocusGold, MuiAlign::Center, MuiAlign::Center);
            std::u32string auxLbl = muiDecodeGameText(text({ 1958, "Aux" }));
            muiDrawTextAligned(auxLbl, { auxRect.x, auxRect.centerY() - ui.dp(2.0f), auxRect.w, ui.dp(28.0f) }, muiFitTextSize(auxLbl, auxRect.w - ui.dp(4.0f), ui.dp(11.5f), ui.dp(8.5f)), kSkinBronze, MuiAlign::Center, MuiAlign::Center);

            // Auxiliary Sidecar Drawer sliding upward from Bay 5 on demand.
            // In Wheel mode (menuStyle != 2), the Mechanical Wheel already exposes INV/CHA/PIP/MAP/Skills/QuickSave/Settings,
            // so keep Aux strictly deduplicated to quick tactical switches (Auto-Combat, Sneak, Highlight, QuickLoad, Party Orders).
            float auxSlide = muiDisclosureSlideProgress(gUtilityDrawerOpen, gUtilityDrawerToggleMs, ui.now, muiReduceMotion());
            if (auxSlide > 0.01f) {
                std::vector<HudElementId> auxItems;
                if (menuStyle == 2) {
                    auxItems = {
                        HudElementId::AutoCombat,
                        HudElementId::QuickSave,
                        HudElementId::QuickLoad,
                        HudElementId::Sneak,
                        HudElementId::Highlight,
                        HudElementId::Skills,
                        HudElementId::Menu,
                    };
                } else {
                    auxItems = {
                        HudElementId::AutoCombat,
                        HudElementId::Sneak,
                        HudElementId::Highlight,
                        HudElementId::QuickLoad,
                    };
                }
                if (partyOrders) {
                    auxItems.push_back(HudElementId::PartyOrders);
                }
                bool twoCol = auxItems.size() > 6;
                float trayW = ui.dp(twoCol ? 220.0f : 148.0f);
                float itemH = ui.dp(36.0f);
                float itemGap = ui.dp(5.0f);
                float pad = ui.dp(16.0f);
                int rows = twoCol ? ((static_cast<int>(auxItems.size()) + 1) / 2) : static_cast<int>(auxItems.size());
                float trayH = pad * 2.0f + rows * itemH + std::max(rows - 1, 0) * itemGap;
                float targetY = console.y - ui.dp(6.0f) - trayH;
                float startY = console.y - trayH * 0.35f;
                MuiRect tray = {
                    std::min(safe.right() - margin - trayW, console.right() - trayW),
                    startY + (targetY - startY) * auxSlide,
                    trayW,
                    trayH,
                };
                gExtraHudAvoidRects.push_back(tray);
                ui.region(tray);
                float prevA = muiLayerAlpha();
                muiSetLayerAlpha(prevA * auxSlide);
                muiSkinDrawMetalPanel(tray, ui.pixelsPerDp, true, false);
                if (twoCol) {
                    float colW = (tray.w - pad * 2.0f - itemGap) * 0.5f;
                    for (size_t i = 0; i < auxItems.size(); i++) {
                        int c = static_cast<int>(i % 2);
                        int r = static_cast<int>(i / 2);
                        drawRetroDrawerAction(ui, { tray.x + pad + c * (colW + itemGap), tray.y + pad + r * (itemH + itemGap), colW, itemH }, auxItems[i], true);
                    }
                } else {
                    float iy = tray.y + pad;
                    for (HudElementId eid : auxItems) {
                        drawRetroDrawerAction(ui, { tray.x + pad, iy, tray.w - pad * 2.0f, itemH }, eid, true);
                        iy += itemH + itemGap;
                    }
                }
                muiSetLayerAlpha(prevA);
            }

            // Classic Dock combat buttons are already integrated directly inside Bay 2 (no duplicate floating bar).

            logBounds = { console.x, std::max(safe.y + margin, console.y - ui.dp(228.0f)), std::max(logBayW + ui.dp(60.0f), ui.dp(260.0f)), ui.dp(198.0f) };
            toastBounds = { console.x, console.y - ui.dp(116.0f), std::min(consoleW * 0.45f, ui.dp(300.0f)), ui.dp(88.0f) };
            cancelLeft = console.x;
            cancelRight = console.right();
        }

        // Expandable full CRT message log drawer or non-intrusive toast area.
        bool cancelTargeting = !gamepadActive && !muiRadialIsOpen() && touchControlsIsTargetingMode(gameMouseGetMode());
        if (gLogOpen) {
            buildLog(ui, logBounds);
            muiNotifyHudArea({}, true);
        } else {
            muiNotifyHudArea(toastBounds, false);
        }

        if (gamepadActive) {
            buildGamepadHints(ui, safe);
        }

        if (muiRadialIsOpen()) {
            if (!gEnabled || gameUiIsDisabled()) {
                muiRadialClose();
            } else {
                ui.isInteractive = baseInteractive && gEnabled && !gameUiIsDisabled();
                muiRadialRender(ui);
            }
        }
        if (!muiRadialIsOpen()) {
            ui.isInteractive = baseInteractive;
            combatTacticsDrawHudInteractive(ui);
            if (!gLogOpen) {
                explorationUxDrawHudInteractive(ui);
            }
            ui.isInteractive = baseInteractive;
            buildTargetHint(ui);
            if (cancelTargeting) {
                buildCancelTargetingButton(ui, cancelLeft, cancelRight);
            }
            drawRetroVitalsTooltipIfOpen(ui, vitalsRect);
            buildTooltip(ui);
        }
        ui.isInteractive = baseInteractive;
    }

    void HudScreen::build(MuiContext& ui)
    {
        gElementRects.clear();
        gExtraHudAvoidRects.clear();
        gTooltipVisible = false;
        gOutputWidth = ui.screenRect().w;

        if (muiSkinIsRetroTheme()) {
            buildRetroHud(ui);
            return;
        }

        // Smooth touch chrome fade between gamepad and touch modes, scaled by user HUD opacity.
        bool gamepadActive = gamepadIsActive();
        float hudOpacity = std::clamp(settings.handheld.touch_hud_opacity, 30, 100) / 100.0f;
        float targetAlpha = gamepadActive ? 0.0f : hudOpacity;
        if (muiReduceMotion() || gTouchAlphaLastMs == 0) {
            gTouchButtonsAlpha = targetAlpha;
        } else {
            unsigned int dt = ui.now - gTouchAlphaLastMs;
            float step = static_cast<float>(std::min(dt, 100u)) / 160.0f;
            if (gTouchButtonsAlpha < targetAlpha) {
                gTouchButtonsAlpha = std::min(gTouchButtonsAlpha + step, targetAlpha);
            } else if (gTouchButtonsAlpha > targetAlpha) {
                gTouchButtonsAlpha = std::max(gTouchButtonsAlpha - step, targetAlpha);
            }
        }
        gTouchAlphaLastMs = ui.now;
        bool showTouchChrome = gTouchButtonsAlpha > 0.02f;

        // Layout in output pixels, safe area from the mobile UI.
        MuiRect screen = ui.screenRect();
        MuiRect safe = ui.safeRect();
        float hintReserve = gamepadActive ? ui.dp(22.0f) : 0.0f;
        HudMetrics metrics;
        metrics.screenWidth = static_cast<int>(screen.w);
        metrics.screenHeight = static_cast<int>(screen.h);
        metrics.pixelsPerDp = ui.pixelsPerDp;
        metrics.insetLeft = static_cast<int>(safe.x);
        metrics.insetTop = static_cast<int>(safe.y);
        metrics.insetRight = static_cast<int>(screen.w - safe.right());
        metrics.insetBottom = static_cast<int>(screen.h - safe.bottom() + hintReserve);

        bool partyOrders = partyOrdersAvailable();
        bool tacticalView = settings.enhancements.tactical_view;
        if (gCombatButtonsEnabled) {
            CombatEndOutlook outlook = combatEndOutlook();
            if (outlook != gCombatEndOutlook) {
                gCombatEndOutlook = outlook;
                gEndTurnConfirm.reset();
                gEndTurnConfirmButton = HudElementId::Count;
            }
        }
        bool bySituation = settings.enhancements.combat_end_buttons_by_situation;
        bool endTurn = !bySituation || gCombatEndOutlook != CombatEndOutlook::EndsThisRound;
        bool endCombat = !bySituation || gCombatEndOutlook != CombatEndOutlook::Refused;

        float safeWidthDp = safe.w / std::max(ui.pixelsPerDp, 0.1f);
        float safeHeightDp = safe.h / std::max(ui.pixelsPerDp, 0.1f);
        bool compactHud = showTouchChrome && (safeWidthDp < 520.0f || safeHeightDp < 370.0f);
        bool compactTop = compactHud || (showTouchChrome && safeWidthDp < 540.0f);

        HudLayout layout = hudLayoutLandscape();
        if (compactHud) {
            layout.margin = 4.0f;
            layout.gap = 3.0f;
        }
        for (HudGroupSpec& group : layout.groups) {
            if (group.id == HudGroupId::StatusCapsule) {
                group.anchor = (showTouchChrome && !compactTop) ? HudAnchor::Top : HudAnchor::TopLeft;
                group.avoidOthers = showTouchChrome && !compactTop;
            }

            if (group.id == HudGroupId::Indicators || group.id == HudGroupId::GamepadHints) {
                group.lines.clear();
                continue;
            }

            if (!showTouchChrome && (group.id == HudGroupId::System || group.id == HudGroupId::Screens || group.id == HudGroupId::Tools || group.id == HudGroupId::Log)) {
                group.lines.clear();
                continue;
            }

            for (auto& line : group.lines) {
                line.erase(std::remove_if(line.begin(), line.end(), [&](const HudElementSpec& element) {
                    return (element.id == HudElementId::PartyOrders && !partyOrders)
                        || (element.id == HudElementId::TacticalView && (!tacticalView || gamepadActive))
                        || (element.id == HudElementId::EndTurn && !endTurn)
                        || (element.id == HudElementId::EndCombat && !endCombat)
                        || (element.id == HudElementId::Modes && gamepadActive);
                }),
                    line.end());
            }

            if (compactHud) {
                if (group.id == HudGroupId::System || group.id == HudGroupId::Screens || group.id == HudGroupId::Log) {
                    for (auto& line : group.lines) {
                        for (HudElementSpec& el : line) {
                            el.width = 36.0f;
                            el.height = 36.0f;
                        }
                    }
                } else if (group.id == HudGroupId::Tools) {
                    std::vector<HudElementSpec> flatTools;
                    for (const auto& line : group.lines) {
                        for (HudElementSpec el : line) {
                            el.width = 36.0f;
                            el.height = 36.0f;
                            flatTools.push_back(el);
                        }
                    }
                    group.lines.clear();
                    if (!flatTools.empty()) {
                        float availToolsH = safeHeightDp - (4.0f + 36.0f + 4.0f) - (4.0f + 36.0f + 4.0f);
                        float singleColH = static_cast<float>(flatTools.size()) * 36.0f
                            + static_cast<float>(flatTools.size() > 1 ? flatTools.size() - 1 : 0) * 3.0f;
                        group.flow = HudFlow::Columns;
                        if (flatTools.size() > 2 && singleColH > availToolsH) {
                            // Split into 2 columns (2x2 max) so Tools stays strictly between System and Log.
                            std::vector<HudElementSpec> col0, col1;
                            for (size_t idx = 0; idx < flatTools.size(); idx++) {
                                if (idx < (flatTools.size() + 1) / 2) {
                                    col0.push_back(flatTools[idx]);
                                } else {
                                    col1.push_back(flatTools[idx]);
                                }
                            }
                            group.lines.push_back(std::move(col0));
                            if (!col1.empty()) {
                                group.lines.push_back(std::move(col1));
                            }
                        } else {
                            group.lines.push_back(std::move(flatTools));
                        }
                    }
                } else if (group.id == HudGroupId::StatusCapsule) {
                    for (auto& line : group.lines) {
                        for (HudElementSpec& el : line) {
                            if (el.id == HudElementId::StatusCapsule) {
                                el.width = 144.0f;
                                el.height = 28.0f;
                            }
                        }
                    }
                } else if (group.id == HudGroupId::Weapon) {
                    float handW = safeWidthDp < 460.0f ? 74.0f : 78.0f;
                    float handH = safeWidthDp < 460.0f ? 42.0f : 44.0f;
                    group.padding = 4.0f;
                    for (auto& line : group.lines) {
                        for (HudElementSpec& el : line) {
                            if (el.id == HudElementId::Modes) {
                                el.height = 34.0f;
                            } else if (el.id == HudElementId::Status) {
                                el.height = 16.0f;
                            } else if (el.id == HudElementId::HandLeft || el.id == HudElementId::HandRight) {
                                el.width = handW;
                                el.height = handH;
                            }
                        }
                    }
                }
            }
        }
        if (!partyOrders && muiIsActionListOpen("hud.orders")) {
            muiCloseActionList();
        }

        std::vector<HudPlacedGroup> groups = hudLayoutPlace(layout, metrics);

        MuiRect logButton = { safe.x + ui.dp(6.0f), safe.bottom() - hintReserve - ui.dp(48.0f), ui.dp(42.0f), ui.dp(42.0f) };
        MuiRect weaponGroup = { safe.right() - ui.dp(220.0f), safe.bottom() - hintReserve - ui.dp(90.0f), ui.dp(210.0f), ui.dp(86.0f) };
        MuiRect weaponPanelRect = weaponGroup;
        MuiRect systemGroup = { safe.x + ui.dp(6.0f), safe.y + ui.dp(6.0f), ui.dp(132.0f), ui.dp(42.0f) };
        MuiRect toolsGroup{};
        MuiRect statusCapsuleRect{};
        MuiRect combatRect{};

        for (const HudPlacedGroup& group : groups) {
            MuiRect r = {
                static_cast<float>(group.rect.x),
                static_cast<float>(group.rect.y),
                static_cast<float>(group.rect.width),
                static_cast<float>(group.rect.height),
            };
            if (group.id == HudGroupId::Weapon) {
                weaponGroup = r;
                weaponPanelRect = {
                    weaponGroup.x + group.panel.x,
                    weaponGroup.y + group.panel.y,
                    static_cast<float>(group.panel.width),
                    static_cast<float>(group.panel.height),
                };
            } else if (group.id == HudGroupId::System) {
                systemGroup = r;
            } else if (group.id == HudGroupId::Tools && !group.elements.empty()) {
                toolsGroup = r;
            } else if (group.id == HudGroupId::Log && !group.elements.empty()) {
                logButton = r;
            }
        }

        const bool baseInteractive = ui.isInteractive;
        for (HudPlacedGroup& group : groups) {
            if (group.elements.empty()) {
                continue;
            }

            MuiRect groupRect = {
                static_cast<float>(group.rect.x),
                static_cast<float>(group.rect.y),
                static_cast<float>(group.rect.width),
                static_cast<float>(group.rect.height),
            };

            if (group.id == HudGroupId::Tools && compactHud) {
                float minToolsY = systemGroup.bottom() + ui.dp(4.0f);
                float maxToolsY = std::max(minToolsY, logButton.y - ui.dp(4.0f) - groupRect.h);
                groupRect.y = std::clamp(groupRect.y, minToolsY, maxToolsY);
                toolsGroup = groupRect;
            }

            if (group.id == HudGroupId::StatusCapsule) {
                if (compactTop) {
                    groupRect.y = systemGroup.bottom() + ui.dp(4.0f);
                    float leftX = safe.x + ui.dp(compactHud ? 4.0f : 6.0f);
                    if (toolsGroup.w > 0.0f && groupRect.y < toolsGroup.bottom() && (groupRect.y + groupRect.h) > toolsGroup.y) {
                        leftX = std::max(leftX, toolsGroup.right() + ui.dp(5.0f));
                    }
                    groupRect.x = std::min(leftX, std::max(safe.x + ui.dp(4.0f), safe.right() - groupRect.w - ui.dp(4.0f)));
                }
                statusCapsuleRect = groupRect;
            }

            if (group.id == HudGroupId::Combat) {
                if (!gCombatButtonsVisible) {
                    continue;
                }
                float leftBound = (showTouchChrome && toolsGroup.w > 0.0f) ? (toolsGroup.right() + ui.dp(6.0f)) : (safe.x + ui.dp(6.0f));
                float rightEdge = (safeHeightDp < 380.0f) ? (weaponGroup.x - ui.dp(6.0f)) : weaponPanelRect.right();
                bool needsCompactWrap = (safeHeightDp < 380.0f) || (rightEdge - groupRect.w < leftBound);
                if (!needsCompactWrap) {
                    // Float combat buttons cleanly right above the Weapon Console
                    // (or above the Modes strip if shown in touch mode).
                    float anchorTop = (!gamepadActive && weaponPanelRect.y > weaponGroup.y) ? weaponGroup.y : weaponPanelRect.y;
                    groupRect.x = weaponPanelRect.right() - groupRect.w;
                    groupRect.y = anchorTop - ui.dp(5.0f) - groupRect.h;
                } else {
                    float anchorRight = (safeHeightDp < 380.0f) ? (weaponGroup.x - ui.dp(6.0f)) : weaponPanelRect.right();
                    float bottomAnchor = (safeHeightDp < 380.0f)
                        ? (showTouchChrome ? (logButton.y - ui.dp(6.0f)) : weaponPanelRect.bottom())
                        : (((!gamepadActive && weaponPanelRect.y > weaponGroup.y) ? weaponGroup.y : weaponPanelRect.y) - ui.dp(5.0f));
                    if (anchorRight - leftBound >= groupRect.w) {
                        groupRect.x = anchorRight - groupRect.w;
                        groupRect.y = bottomAnchor - groupRect.h;
                    } else {
                        // Compact multi-row Combat dock preserving >= 36dp targets with 0px overlap.
                        int padPx = static_cast<int>(std::lround(ui.dp(4.0f)));
                        int gapPx = static_cast<int>(std::lround(ui.dp(4.0f)));
                        int btnH = static_cast<int>(std::lround(ui.dp(36.0f)));
                        int autoBtnW = static_cast<int>(std::lround(ui.dp(68.0f)));
                        int textBtnW = static_cast<int>(std::lround(ui.dp(86.0f)));
                        bool hasTactical = false;
                        bool hasAuto = false;
                        bool hasEndTurn = false;
                        bool hasEndCombat = false;
                        for (const HudPlacedElement& el : group.elements) {
                            if (el.id == HudElementId::TacticalView) hasTactical = true;
                            if (el.id == HudElementId::AutoCombat) hasAuto = true;
                            if (el.id == HudElementId::EndTurn) hasEndTurn = true;
                            if (el.id == HudElementId::EndCombat) hasEndCombat = true;
                        }
                        int row1W = (hasTactical ? btnH : 0) + ((hasTactical && hasAuto) ? gapPx : 0) + (hasAuto ? autoBtnW : 0);
                        int availW = static_cast<int>(std::floor(std::max(0.0f, anchorRight - leftBound)));
                        bool endButtonsSideBySide = hasEndTurn && hasEndCombat && (textBtnW * 2 + gapPx + padPx * 2 <= availW);
                        int row2W = endButtonsSideBySide
                            ? (textBtnW * 2 + gapPx)
                            : ((hasEndTurn || hasEndCombat) ? textBtnW : 0);
                        int row3W = (!endButtonsSideBySide && hasEndTurn && hasEndCombat) ? textBtnW : 0;
                        int maxRowW = std::max({ row1W, row2W, row3W, btnH });
                        int numRows = (row1W > 0 ? 1 : 0) + (row2W > 0 ? 1 : 0) + (row3W > 0 ? 1 : 0);
                        if (numRows < 1) numRows = 1;
                        int panelW = padPx * 2 + maxRowW;
                        int panelH = padPx * 2 + numRows * btnH + (numRows - 1) * gapPx;

                        int curY = padPx;
                        int row1Y = row1W > 0 ? curY : -1;
                        if (row1W > 0) curY += btnH + gapPx;
                        int row2Y = row2W > 0 ? curY : -1;
                        if (row2W > 0) curY += btnH + gapPx;
                        int row3Y = row3W > 0 ? curY : -1;

                        for (HudPlacedElement& el : group.elements) {
                            if (el.id == HudElementId::TacticalView) {
                                int rx = padPx + maxRowW - row1W;
                                el.rect = { rx, row1Y, btnH, btnH };
                            } else if (el.id == HudElementId::AutoCombat) {
                                el.rect = { padPx + maxRowW - autoBtnW, row1Y, autoBtnW, btnH };
                            } else if (el.id == HudElementId::EndTurn) {
                                int rx = endButtonsSideBySide ? (padPx + maxRowW - row2W) : (padPx + maxRowW - textBtnW);
                                el.rect = { rx, row2Y, textBtnW, btnH };
                            } else if (el.id == HudElementId::EndCombat) {
                                int ry = (!endButtonsSideBySide && hasEndTurn) ? row3Y : row2Y;
                                el.rect = { padPx + maxRowW - textBtnW, ry, textBtnW, btnH };
                            }
                        }
                        group.panel = { 0, 0, panelW, panelH };
                        groupRect.w = static_cast<float>(panelW);
                        groupRect.h = static_cast<float>(panelH);
                        groupRect.x = std::max(safe.x + ui.dp(4.0f), anchorRight - groupRect.w);
                        groupRect.y = bottomAnchor - groupRect.h;
                    }
                }
                combatRect = groupRect;
            }

            bool isTouchChromeGroup = (group.id == HudGroupId::System || group.id == HudGroupId::Screens || group.id == HudGroupId::Tools || group.id == HudGroupId::Log);
            if (isTouchChromeGroup) {
                muiSetLayerAlpha(gTouchButtonsAlpha);
                ui.isInteractive = baseInteractive && !gamepadActive && !muiRadialIsOpen();
            } else {
                muiSetLayerAlpha(1.0f);
                ui.isInteractive = baseInteractive && !muiRadialIsOpen();
            }

            if (group.framed) {
                MuiRect panel = {
                    groupRect.x + group.panel.x,
                    groupRect.y + group.panel.y,
                    static_cast<float>(group.panel.width),
                    static_cast<float>(group.panel.height),
                };
                muiSkinDrawSurfacePanel(panel, ui.pixelsPerDp, MuiSurfaceVariant::Card, false);
            }

            for (const HudPlacedElement& element : group.elements) {
                MuiRect rect = {
                    groupRect.x + element.rect.x,
                    groupRect.y + element.rect.y,
                    static_cast<float>(element.rect.width),
                    static_cast<float>(element.rect.height),
                };
                gElementRects[static_cast<int>(element.id)] = rect;

                switch (element.id) {
                case HudElementId::StatusCapsule:
                    buildStatusCapsule(ui, rect);
                    break;
                case HudElementId::Status:
                    buildStatus(ui, rect);
                    break;
                case HudElementId::Modes:
                    buildModes(ui, rect);
                    break;
                case HudElementId::HandLeft:
                    buildHand(ui, rect, HAND_LEFT);
                    break;
                case HudElementId::HandRight:
                    buildHand(ui, rect, HAND_RIGHT);
                    break;
                case HudElementId::Indicators:
                    buildIndicators(ui, rect);
                    break;
                default:
                    buildButton(ui, element.id, rect, group.framed);
                    break;
                }
            }
        }

        muiSetLayerAlpha(1.0f);
        ui.isInteractive = baseInteractive && !muiRadialIsOpen();

        bool cancelTargeting = !gamepadActive && !muiRadialIsOpen() && touchControlsIsTargetingMode(gameMouseGetMode());

        // Notifications of the log (mui_notify.h) and the log sit cleanly
        // above the bottom hint bar between left side and weapon console.
        float gap = ui.dp(6.0f);
        bool compactBottom = showTouchChrome && safeWidthDp < 500.0f;
        float left = showTouchChrome
            ? (compactBottom ? std::max(safe.x + gap, toolsGroup.w > 0.0f ? (toolsGroup.right() + gap) : safe.x + gap) : (logButton.right() + gap))
            : (safe.x + ui.dp(8.0f));
        float right = std::min(weaponGroup.x - gap, left + screen.w * 0.55f);
        float bottom = compactBottom ? (logButton.y - gap) : (safe.bottom() - hintReserve - ui.dp(6.0f));
        if (compactBottom && combatRect.w > 0.0f && combatRect.x < right) {
            bottom = std::min(bottom, combatRect.y - gap);
        }

        if (gLogOpen) {
            float top = std::max(systemGroup.bottom() + gap, statusCapsuleRect.h > 0.0f ? (statusCapsuleRect.bottom() + gap) : 0.0f);
            float logBottom = cancelTargeting ? std::min(bottom, safe.bottom() - ui.dp(56.0f)) : bottom;
            buildLog(ui, { left, top, std::max(right - left, ui.dp(120.0f)), std::max(logBottom - top, ui.dp(80.0f)) });
            muiNotifyHudArea({}, true);
        } else {
            float toastHeight = ui.dp(4.0f * 26.0f);
            float toastBottom = cancelTargeting ? std::min(bottom, safe.bottom() - ui.dp(56.0f)) : bottom;
            float toastW = std::max(std::min(right - left, screen.w * 0.45f), ui.dp(120.0f));
            muiNotifyHudArea({ left, toastBottom - toastHeight, toastW, toastHeight }, false);
        }

        if (gamepadActive) {
            buildGamepadHints(ui, safe);
        }

        if (muiRadialIsOpen()) {
            if (!gEnabled || gameUiIsDisabled()) {
                muiRadialClose();
            } else {
                ui.isInteractive = baseInteractive && gEnabled && !gameUiIsDisabled();
                muiRadialRender(ui);
            }
        }
        if (!muiRadialIsOpen()) {
            ui.isInteractive = baseInteractive;
            combatTacticsDrawHudInteractive(ui);
            if (!gLogOpen) {
                explorationUxDrawHudInteractive(ui);
            }
            ui.isInteractive = baseInteractive;
            buildTargetHint(ui);
            if (cancelTargeting) {
                buildCancelTargetingButton(ui, logButton.right() + gap, weaponGroup.x - gap);
            }
            buildTooltip(ui);
        }
        ui.isInteractive = baseInteractive;
    }

    bool elementCenter(const MuiRect& rect, int* x, int* y)
    {
        if (rect.w <= 0.0f) {
            return false;
        }

        // Output pixels to screen (logical) pixels.
        float scale = screenGetWidth() / gOutputWidth;
        *x = static_cast<int>(rect.centerX() * scale);
        *y = static_cast<int>(rect.centerY() * scale);
        return true;
    }

} // namespace

#if !FALLOUT_TOUCH_ONLY
bool touchHudIsEnabled()
{
    return settings.touch.hud;
}
#endif

bool touchHudHighlightOwns(Object* object)
{
    auto it = gHighlighted.find(object);
    return it != gHighlighted.end() && object->outline == it->second;
}

bool touchHudIsHighlightActive()
{
    return gHighlightActive;
}

void touchHudInit()
{
    if (!touchHudIsEnabled() || gInitialized) {
        return;
    }

    if (messageListInit(&gMessageList)) {
        gMessageListLoaded = messageListLoadInLanguage(&gMessageList, "game\\ce.msg", gameCharsetUiLanguage());
    }

    loadPartyOrders();

    gInitialized = true;

    // Bottom of the mobile UI stack, other screens go above.
    muiPush(&gHudScreen);
    muiPush(&gVanillaModalBackScreen);

    if (!gTickerAdded) {
        tickersAdd(ticker);
        gTickerAdded = true;
    }
}

void touchHudFree()
{
    if (!gInitialized) {
        return;
    }

    if (gTickerAdded) {
        tickersRemove(ticker);
        gTickerAdded = false;
    }

    muiRemove(&gVanillaModalBackScreen);
    muiRemove(&gHudScreen);

    messageListFree(&gMessageList);
    gMessageListLoaded = false;

    gMessages.clear();
    gLogOpen = false;
    gVisible = false;
    gInitialized = false;
}

void touchHudShow()
{
    gVisible = true;
}

void touchHudHide()
{
    gVisible = false;
}

void touchHudSetEnabled(bool enabled)
{
    gEnabled = enabled;
    if (!enabled && muiRadialIsOpen()) {
        muiRadialClose();
    }
}

void touchHudSetActionPoints(int actionPoints, int bonusActionPoints, int maxActionPoints)
{
    gActionPoints = actionPoints;
    gBonusActionPoints = std::max(bonusActionPoints, 0);
    gMaxActionPoints = maxActionPoints;
}

void touchHudSetCombatButtons(bool visible, bool enabled)
{
    gCombatButtonsVisible = visible;
    gCombatButtonsEnabled = visible && enabled;
    if (!visible) {
        gCombatEndOutlook = CombatEndOutlook::Refused;
    }
    if (!visible || !enabled) {
        gEndTurnConfirm.reset();
        gEndTurnConfirmButton = HudElementId::Count;
    }
}

void touchHudAddMessage(const char* message)
{
    if (!touchHudIsEnabled() || message == nullptr) {
        return;
    }

    gMessages.push_back(message);
    while (gMessages.size() > kMessagesCapacity) {
        gMessages.pop_front();
    }

    if (gLogOpen) {
        gLogScrollToEnd = true;
    }
}

void touchHudClearMessages()
{
    gMessages.clear();
}

bool touchHudHandleEvent(int eventCode)
{
    if (!gInitialized) {
        return false;
    }

    switch (eventCode) {
    case kEventQuickLoad:
        // Game's quick load (F7), a tap is easier to hit by mistake than a
        // key, so ask first.
        if (interfaceBarEnabled()) {
            if (showDialogBox(text(kTextQuickLoadConfirm), nullptr, 0, 169, 117, COLOR_AMBER, nullptr, COLOR_AMBER, DIALOG_BOX_YES_NO) != 0) {
                gameCommandPost(GameCommandType::QuickLoad);
            }
        }
        return true;
    case kEventHighlight:
        if (interfaceBarEnabled()) {
            setHighlight(!gHighlightActive);
        }
        return true;
    case kEventCancelTarget:
        gameMouseSetMode(GAME_MOUSE_MODE_MOVE);
        return true;
    case kEventTacticalView:
        tacticalViewToggle();
        return true;
    case kEventControlCenter:
        if (interfaceBarEnabled()) {
            doPreferences(false);
        }
        return true;
    case kEventQuickMeds:
        if (interfaceBarEnabled() && gDude != nullptr) {
            combatTacticsOpenQuickMeds();
        }
        return true;
    case kEventAreaInfo:
        explorationUxToggleAreaInfo();
        return true;
    case kEventOpenSystemRadial:
        touchHudOpenSystemRadial();
        return true;
    case kEventOpenTacticalRadial:
        touchHudOpenTacticalRadial();
        return true;
    case kEventSearchPulse:
        if (interfaceBarEnabled()) {
            explorationUxTriggerSearchPulse();
        }
        return true;
    case kEventSwitchLoadout:
        if (interfaceBarEnabled()) {
            explorationUxApplyLoadoutNow(-1);
        }
        return true;
    case kEventQuestLog:
        if (interfaceBarEnabled()) {
            PipboyUnavailable reason = pipboyUnavailableReason();
            if (reason != PipboyUnavailable::None) {
                pipboyShowUnavailable(reason);
            } else {
                soundPlayFile("ib1p1xx1");
                pipboyOpen(PIPBOY_OPEN_INTENT_QUESTS);
            }
        }
        return true;
    }

    if (eventCode >= kEventPinnedWheelBase && eventCode < kEventPinnedWheelBase + 8) {
        if (interfaceBarEnabled()) {
            int slotIdx = eventCode - kEventPinnedWheelBase;
            std::vector<int> pinned = explorationUxGetPinnedWheelPids();
            if (slotIdx >= 0 && slotIdx < static_cast<int>(pinned.size())) {
                explorationUxExecutePinnedWheelPid(pinned[slotIdx]);
            }
        }
        return true;
    }

    if (eventCode >= kEventModeBase && eventCode < kEventModeBase + static_cast<int>(gModeChips.size())) {
        int index = eventCode - kEventModeBase;
        if (interfaceBarEnabled()) {
            interfaceSetCurrentItemAction(gModeChips[index].action);
        }
        return true;
    }

    return false;
}

void touchHudOpenSystemRadial(float centerX, float centerY)
{
    if (!gInitialized || !hudVisible() || !gEnabled || gameUiIsDisabled() || muiHasModal() || windowIsModalShown()) {
        return;
    }

    std::u32string invCost;
    bool invBlocked = false;
    muiInventoryCost(&invCost, &invBlocked);
    bool pipboyOk = pipboyUnavailableReason() == PipboyUnavailable::None;

    std::vector<MuiRadialItem> items = {
        { kRadialSysInventory, MuiIcon::Inventory, muiDecodeGameText(text({ 103, "Inventory" })), invCost, !invBlocked, false },
        { kRadialSysCharacter, MuiIcon::Character, muiDecodeGameText(text({ 104, "Character" })), U"", true, false },
        { kRadialSysQuestLog, MuiIcon::Review, muiDecodeGameText(text({ 1633, "Quest Log" })), U"", pipboyOk && !isInCombat(), false },
        { kRadialSysPipboy, MuiIcon::Pipboy, muiDecodeGameText(text({ 105, "Pip-Boy" })), U"", pipboyOk, false },
        { kRadialSysMap, MuiIcon::Map, muiDecodeGameText(text({ 106, "Map" })), U"", true, false },
        { kRadialSysSkills, MuiIcon::Skills, muiDecodeGameText(text({ 107, "Skills" })), U"", true, targetingSkill() != SKILL_INVALID },
        { kRadialSysQuickSave, MuiIcon::QuickSave, muiDecodeGameText(text({ 101, "Quick save" })), U"", true, false },
        { kRadialSysControlCenter, MuiIcon::Menu, muiDecodeGameText(text({ 217, "Settings" })), U"", true, false },
    };

    muiRadialOpen(text({ 1305, "System Wheel" }), centerX, centerY, items, [](int id) {
        switch (id) {
        case kRadialSysInventory:
            gameCommandPost(GameCommandType::Inventory);
            break;
        case kRadialSysCharacter:
            gameCommandPost(GameCommandType::Character);
            break;
        case kRadialSysQuestLog:
            gameCommandPost(GameCommandType::Hud, kEventQuestLog);
            break;
        case kRadialSysPipboy:
            gameCommandPost(GameCommandType::Pipboy);
            break;
        case kRadialSysMap:
            gameCommandPost(GameCommandType::Automap);
            break;
        case kRadialSysSkills:
            gameCommandPost(GameCommandType::Skilldex);
            break;
        case kRadialSysQuickSave:
            gameCommandPost(GameCommandType::QuickSave);
            break;
        case kRadialSysControlCenter:
            gameCommandPost(GameCommandType::Hud, kEventControlCenter);
            break;
        }
    });
}

void touchHudOpenTacticalRadial(float centerX, float centerY)
{
    if (!gInitialized || !hudVisible() || !gEnabled || gameUiIsDisabled() || muiHasModal() || windowIsModalShown()) {
        return;
    }

    auto onOff = [](bool v) -> std::u32string {
        return v ? U"ON" : U"OFF";
    };

    int medCount = 0;
    if (gDude != nullptr) {
        medCount += objectGetCarriedQuantityByProtoId(gDude, ProtoId(ItemProtoTypeId::Stimpak));
        medCount += objectGetCarriedQuantityByProtoId(gDude, ProtoId(ItemProtoTypeId::SuperStimpak));
        medCount += objectGetCarriedQuantityByProtoId(gDude, ProtoId(ItemProtoTypeId::HealingPowder));
    }

    static const HudText kLoadoutNames[3] = {
        { 1596, "Combat" },
        { 1597, "Speech" },
        { 1598, "Tech" },
    };
    int curLoadout = std::clamp(settings.handheld.active_loadout, 0, 2);

    // 4..8 sectors (never > 8, never paginate).
    std::vector<MuiRadialItem> items = {
        { kRadialTacQuickMeds, MuiIcon::Stimpak, muiDecodeGameText(text({ 1329, "Quick Meds" })), numberText(medCount), medCount > 0, medCount > 0 },
        { kRadialTacSwitchLoadout, MuiIcon::FilterArmor, muiDecodeGameText(text({ 1603, "Switch Loadout" })), muiDecodeGameText(text(kLoadoutNames[curLoadout])), settings.handheld.loadout_presets_enabled && gDude != nullptr, false },
        { kRadialTacSearchPulse, MuiIcon::Highlight, muiDecodeGameText(text({ 1562, "Sonar Scan" })), U"", settings.handheld.active_search_pulse, touchHudIsHighlightActive() },
        { kRadialTacAutoCombat, MuiIcon::Burst, muiDecodeGameText(text({ 1345, "Auto Combat" })), onOff(settings.handheld.combat_auto), true, settings.handheld.combat_auto },
    };

    if (settings.handheld.custom_wheel_slots && gDude != nullptr) {
        std::vector<int> pinned = explorationUxGetPinnedWheelPids();
        for (size_t i = 0; i < pinned.size() && i < 4 && items.size() < 8; i++) {
            Object* item = objectGetCarriedObjectByProtoId(gDude, ProtoId(pinned[i]));
            int qty = objectGetCarriedQuantityByProtoId(gDude, ProtoId(pinned[i]));
            if (item != nullptr && qty > 0) {
                ItemType it = itemGetType(item);
                MuiIcon icon = (it == ITEM_TYPE_DRUG) ? MuiIcon::Stimpak : (it == ITEM_TYPE_WEAPON ? MuiIcon::FilterWeapons : MuiIcon::Use);
                items.push_back({ kRadialTacPinnedBase + static_cast<int>(i), icon, muiDecodeGameText(objectGetName(item)), U"x" + numberText(qty), true, false });
            }
        }
    }

    muiRadialOpen(text({ 1306, "Tactics Wheel" }), centerX, centerY, items, [](int id) {
        auto notifySetting = [](const HudText& label, const std::u32string& value) {
            std::u32string msg = muiDecodeGameText(text(label)) + U": " + value;
            muiNotify(muiEncodeGameText(msg).c_str(), MuiNoticeKind::Log);
        };

        switch (id) {
        case kRadialTacAutoCombat:
            settings.handheld.combat_auto = !settings.handheld.combat_auto;
            notifySetting({ 1345, "Auto Combat" }, settings.handheld.combat_auto ? U"ON" : U"OFF");
            break;
        case kRadialTacSearchPulse:
            gameCommandPost(GameCommandType::Hud, kEventSearchPulse);
            break;
        case kRadialTacSwitchLoadout:
            gameCommandPost(GameCommandType::Hud, kEventSwitchLoadout);
            break;
        case kRadialTacQuickMeds:
            gameCommandPost(GameCommandType::Hud, kEventQuickMeds);
            break;
        default:
            if (id >= kRadialTacPinnedBase && id < kRadialTacPinnedBase + 8) {
                gameCommandPost(GameCommandType::Hud, kEventPinnedWheelBase + (id - kRadialTacPinnedBase));
            }
            break;
        }
    });
}

void touchHudToggleHighlight()
{
    gameCommandPost(GameCommandType::Hud, kEventHighlight);
}

void touchHudSetHighlight(bool active)
{
    if (!gInitialized) {
        return;
    }
    if (gHighlightActive != active) {
        setHighlight(active);
    }
}

bool touchHudInvokePartyOrder(const char* iniKey)
{
    if (iniKey == nullptr || gPartyOrders.empty()) {
        return false;
    }
    for (const AvailableOrder& avail : gPartyOrders) {
        if (avail.order != nullptr && avail.order->iniKey != nullptr && strcmp(avail.order->iniKey, iniKey) == 0) {
            sfall_kb_press_hotkey(avail.keys.data(), static_cast<int>(avail.keys.size()));
            return true;
        }
    }
    return false;
}

void touchHudToggleLog()
{
    gLogOpen = !gLogOpen;
    if (gLogOpen) {
        gLogScrollToEnd = true;
    }
}

void touchHudSetIndicators(const InterfaceIndicator* indicators, int count)
{
    gIndicators.assign(indicators, indicators + count);
}

bool touchHudGetElementRect(HudElementId id, MuiRect* rect)
{
    auto it = gElementRects.find(static_cast<int>(id));
    if (!gInitialized || it == gElementRects.end()) {
        return false;
    }

    *rect = it->second;
    return true;
}

void touchHudCollectVisibleRects(std::vector<MuiRect>* outRects)
{
    if (!gInitialized || outRects == nullptr) {
        return;
    }
    for (const auto& kv : gElementRects) {
        const MuiRect& r = kv.second;
        if (r.w > 0.0f && r.h > 0.0f) {
            outRects->push_back(r);
        }
    }
    for (const MuiRect& r : gExtraHudAvoidRects) {
        if (r.w > 0.0f && r.h > 0.0f) {
            outRects->push_back(r);
        }
    }
}

bool touchHudGetElementScreenCenter(HudElementId id, int* x, int* y)
{
    auto it = gElementRects.find(static_cast<int>(id));
    if (!gInitialized || it == gElementRects.end()) {
        return false;
    }

    return elementCenter(it->second, x, y);
}

bool touchHudGetModeScreenCenter(int index, int* x, int* y)
{
    if (!gInitialized || index < 0 || index >= static_cast<int>(gModeChips.size())) {
        return false;
    }

    return elementCenter(gModeChips[index].rect, x, y);
}

} // namespace fallout
