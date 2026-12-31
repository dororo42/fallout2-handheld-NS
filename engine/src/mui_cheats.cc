#include "mui_cheats.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <tuple>
#include <vector>

#include "character_editor.h"
#include "cheat_controller.h"
#include "combat.h"
#include "critter.h"
#include "dev_autotest.h"
#include "fps_limiter.h"
#include "game.h"
#include "game_vars.h"
#include "gamepad_input.h"
#include "input.h"
#include "item.h"
#include "kb.h"
#include "mui.h"
#include "mui_draw.h"
#include "mui_focus.h"
#include "mui_notify.h"
#include "mui_screens.h"
#include "mui_skin.h"
#include "object.h"
#include "perk.h"
#include "proto.h"
#include "proto_types.h"
#include "settings.h"
#include "skill.h"
#include "stat.h"
#include "stat_defs.h"
#include "trait.h"
#include "worldmap.h"

namespace fallout {

namespace {

    enum class CheatCategory : int {
        Status = 0,
        Stats = 1,
        Skills = 2,
        Perks = 3,
        RepSupply = 4,
        Sustain = 5,
        Count,
    };

    struct CategoryDef {
        CheatCategory cat;
        int msgId;
        const char* fallback;
    };

    constexpr CategoryDef kCategories[static_cast<int>(CheatCategory::Count)] = {
        { CheatCategory::Status, 1775, "Status" },
        { CheatCategory::Stats, 1776, "Stats" },
        { CheatCategory::Skills, 1777, "Skills" },
        { CheatCategory::Perks, 1778, "Perks" },
        { CheatCategory::RepSupply, 1779, "Rep/Gear" },
        { CheatCategory::Sustain, 1780, "Runtime" },
    };

    class CheatsScreen : public MuiScreen {
    public:
        CheatsScreen()
        {
            modal = true;
        }

        void build(MuiContext& ui) override;
        void back() override { finished = true; }
        void key(int keyCode) override;

    private:
        CheatCategory category = CheatCategory::Status;
        int perksFilter = 1; // 0 = Owned, 1 = Standard, 2 = Special/Implant, 3 = Traits
        bool resetScroll = true;

        void switchCategory(CheatCategory next);
        void buildStatusTab(MuiContext& ui, const MuiRect& rect, bool compact);
        void buildStatsTab(MuiContext& ui, const MuiRect& rect, bool compact);
        void buildSkillsTab(MuiContext& ui, const MuiRect& rect, bool compact);
        void buildPerksTab(MuiContext& ui, const MuiRect& rect, bool compact);
        void buildRepSupplyTab(MuiContext& ui, const MuiRect& rect, bool compact);
        void buildSustainTab(MuiContext& ui, const MuiRect& rect, bool compact);

        void drawDisabledPill(MuiContext& ui, const MuiRect& rect, const std::u32string& label);
        bool drawActionRow(
            MuiContext& ui,
            const std::string& id,
            const MuiRect& rowRect,
            const std::u32string& title,
            const std::u32string& note,
            const std::u32string& verb,
            MuiButtonStyle style,
            bool enabled);
        void drawSectionHeader(MuiContext& ui, const MuiRect& rect, const std::u32string& title);
    };

    void CheatsScreen::key(int keyCode)
    {
        if (keyCode == KEY_ESCAPE) {
            back();
        }
    }

    void CheatsScreen::switchCategory(CheatCategory next)
    {
        if (next != category) {
            muiSkinPlayButtonSound(false);
            category = next;
            resetScroll = true;
        }
    }

    void CheatsScreen::drawDisabledPill(MuiContext& ui, const MuiRect& rect, const std::u32string& label)
    {
        const MuiThemePalette& pal = muiSkinPalette();
        float cjkMin = muiMinCjkTextPx(ui, 11.0f);
        if (muiSkinIsRetroTheme()) {
            muiSkinDrawSlot(rect, ui.pixelsPerDp, false, false);
            muiFillRect(rect.inset(ui.dp(3.0f)), muiRgb(0x000000, 95));
        } else {
            muiFillRoundRect(rect, ui.dp(4.0f), pal.crtBg);
            muiStrokeRoundRect(rect, ui.dp(4.0f), ui.dp(1.0f), pal.divider);
        }
        float padX = ui.dp(muiSkinIsRetroTheme() ? 8.0f : 6.0f);
        MuiRect textR = { rect.x + padX, rect.y, std::max(ui.dp(12.0f), rect.w - padX * 2.0f), rect.h };
        float sz = std::max(cjkMin, muiFitTextSize(label, textR.w, ui.dp(13.0f), cjkMin));
        muiPushClip(textR);
        muiDrawTextAligned(label, textR, sz, pal.textMuted.withAlpha(175), MuiAlign::Center, MuiAlign::Center);
        muiPopClip();
    }

    void CheatsScreen::drawSectionHeader(MuiContext& ui, const MuiRect& rect, const std::u32string& title)
    {
        const MuiThemePalette& pal = muiSkinPalette();
        float cjkMin = muiMinCjkTextPx(ui, 11.5f);
        muiFillRect({ rect.x + ui.dp(6.0f), rect.bottom() - ui.dp(1.2f), std::max(ui.dp(20.0f), rect.w - ui.dp(12.0f)), ui.dp(1.2f) }, pal.warningAccent.withAlpha(200));
        MuiRect textR = { rect.x + ui.dp(10.0f), rect.y, std::max(ui.dp(20.0f), rect.w - ui.dp(20.0f)), rect.h };
        float sz = std::max(cjkMin, muiFitTextSize(title, textR.w, ui.dp(13.5f), cjkMin));
        muiPushClip(textR);
        muiDrawTextAligned(title, textR, sz, pal.warningAccent, MuiAlign::Start, MuiAlign::Center);
        muiPopClip();
    }

    bool CheatsScreen::drawActionRow(
        MuiContext& ui,
        const std::string& id,
        const MuiRect& rowRect,
        const std::u32string& title,
        const std::u32string& note,
        const std::u32string& verb,
        MuiButtonStyle style,
        bool enabled)
    {
        const MuiThemePalette& pal = muiSkinPalette();
        float touchMin = muiMinTouchPx(ui, 36.0f);
        float cjkMin = muiMinCjkTextPx(ui, 11.0f);
        float sidePad = ui.dp(10.0f);

        muiFillRect({ rowRect.x + ui.dp(6.0f), rowRect.bottom() - ui.dp(1.0f), std::max(ui.dp(20.0f), rowRect.w - ui.dp(12.0f)), ui.dp(1.0f) }, pal.divider.withAlpha(190));

        float btnW = std::clamp(rowRect.w * 0.30f, ui.dp(92.0f), ui.dp(168.0f));
        float btnH = std::min(std::max(touchMin, rowRect.h - ui.dp(12.0f)), rowRect.h - ui.dp(8.0f));
        MuiRect btnRect = { rowRect.right() - sidePad - btnW, rowRect.centerY() - btnH * 0.5f, btnW, btnH };

        float textX = rowRect.x + sidePad;
        float textW = std::max(ui.dp(60.0f), btnRect.x - textX - ui.dp(12.0f));

        float titleSz = std::max(cjkMin, muiFitTextSize(title, textW, ui.dp(14.5f), cjkMin));
        if (note.empty()) {
            MuiRect r = { textX, rowRect.y, textW, rowRect.h };
            muiPushClip(r);
            muiDrawTextAligned(title, r, titleSz, enabled ? pal.textPrimary : pal.textMuted, MuiAlign::Start, MuiAlign::Center);
            muiPopClip();
        } else {
            float noteMin = muiMinCjkTextPx(ui, 10.5f);
            float noteSz = std::max(noteMin, muiFitTextSize(note, textW, ui.dp(11.5f), noteMin));
            MuiRect titleRect = { textX, rowRect.y + ui.dp(5.0f), textW, rowRect.h * 0.46f };
            MuiRect noteRect = { textX, titleRect.bottom() + ui.dp(1.0f), textW, std::max(ui.dp(15.0f), rowRect.bottom() - titleRect.bottom() - ui.dp(6.0f)) };
            muiPushClip(titleRect);
            muiDrawTextAligned(title, titleRect, titleSz, enabled ? pal.textPrimary : pal.textMuted, MuiAlign::Start, MuiAlign::Center);
            muiPopClip();
            muiPushClip(noteRect);
            muiDrawTextAligned(note, noteRect, noteSz, pal.textMuted, MuiAlign::Start, MuiAlign::Center);
            muiPopClip();
        }

        if (!enabled) {
            drawDisabledPill(ui, btnRect, verb);
            return false;
        }
        return ui.button(id, btnRect, verb, style);
    }

    void CheatsScreen::buildStatusTab(MuiContext& ui, const MuiRect& rect, bool compact)
    {
        const MuiThemePalette& pal = muiSkinPalette();
        float touchMin = muiMinTouchPx(ui, 36.0f);
        float cjkMin = muiMinCjkTextPx(ui, 11.0f);
        float sidePad = ui.dp(10.0f);
        bool worldOk = !cheatControllerIsBlockedByModalOrMode();
        float infoH = ui.dp(compact ? 30.0f : 34.0f);
        float rowH = std::max(touchMin + ui.dp(14.0f), ui.dp(compact ? 52.0f : 56.0f));
        float totalH = infoH + ui.dp(4.0f) + rowH * 9.0f + ui.dp(8.0f);

        if (resetScroll) {
            ui.setScroll("cheats.rows", 0.0f);
            resetScroll = false;
        }
        float offset = ui.scroll("cheats.rows", rect, totalH);
        muiPushClip(rect);

        float y = rect.y - offset;
        if (gDude != nullptr) {
            int lvl = pcGetStat(PC_STAT_LEVEL);
            int xp = pcGetStat(PC_STAT_EXPERIENCE);
            int hp = critterGetHitPoints(gDude);
            int maxHp = critterGetStat(gDude, STAT_MAXIMUM_HIT_POINTS);
            int rad = critterGetRadiation(gDude);
            int psn = critterGetPoison(gDude);
            bool addicted = itemDudeHasAnyAddiction();
            char statusBuf[192];
            std::snprintf(statusBuf, sizeof(statusBuf), "LV %d  XP %d  HP %d/%d  RAD %d  PSN %d  [%s]",
                lvl, xp, hp, maxHp, rad, psn, addicted ? muiText(1786, "Addicted") : muiText(1787, "Clean"));
            MuiRect banner = { rect.x + ui.dp(6.0f), y + ui.dp(2.0f), std::max(ui.dp(40.0f), rect.w - ui.dp(12.0f)), infoH - ui.dp(4.0f) };
            muiFillRoundRect(banner, ui.dp(3.0f), pal.crtShadow.withAlpha(210));
            muiStrokeRoundRect(banner, ui.dp(3.0f), ui.dp(1.0f), pal.divider);
            MuiRect bText = banner.inset(ui.dp(10.0f), ui.dp(2.0f));
            std::u32string statusStr = muiDecodeGameText(statusBuf);
            muiDrawTextAligned(statusStr, bText,
                std::max(cjkMin, muiFitTextSize(statusStr, bText.w, ui.dp(13.0f), cjkMin)),
                addicted ? pal.warningAccent : pal.phosphorBright, MuiAlign::Start, MuiAlign::Center);
        }
        y += infoH + ui.dp(4.0f);

        auto visible = [&](float rowY, float h) { return rowY + h >= rect.y && rowY <= rect.bottom(); };

        // 1. Heal & Uncripple
        if (visible(y, rowH) && drawActionRow(ui, "cheats.rows.status.heal", { rect.x, y, rect.w, rowH },
                muiDecodeGameText(muiText(1719, "Full Heal & Uncripple")),
                muiDecodeGameText(muiText(1720, "Restore HP to max and heal crippled limbs")),
                muiDecodeGameText(muiText(1719, "Full Heal")),
                MuiButtonStyle::Primary, worldOk)) {
            muiSkinPlayButtonSound(true);
            cheatControllerEnqueue({ CheatCommandType::FullHealUncripple, 0, 0 });
        }
        y += rowH;

        // 2. Cure Poison & Rad
        if (visible(y, rowH) && drawActionRow(ui, "cheats.rows.status.cure_rad", { rect.x, y, rect.w, rowH },
                muiDecodeGameText(muiText(1721, "Cure Poison & Radiation")),
                muiDecodeGameText(muiText(1722, "Clear poison, radiation, and radiation debuffs")),
                muiDecodeGameText(muiText(1721, "Cure")),
                MuiButtonStyle::Normal, worldOk)) {
            muiSkinPlayButtonSound(false);
            cheatControllerEnqueue({ CheatCommandType::CurePoisonRad, 0, 0 });
        }
        y += rowH;

        // 3. Cure All Addictions
        if (visible(y, rowH) && drawActionRow(ui, "cheats.rows.status.cure_addict", { rect.x, y, rect.w, rowH },
                muiDecodeGameText(muiText(1783, "Cure All Addictions")),
                muiDecodeGameText(muiText(1784, "Clear chem withdrawal perks, GVARs & timers")),
                muiDecodeGameText(muiText(1785, "Cure All")),
                itemDudeHasAnyAddiction() ? MuiButtonStyle::Danger : MuiButtonStyle::Normal, worldOk)) {
            muiSkinPlayButtonSound(false);
            cheatControllerEnqueue({ CheatCommandType::CureAllAddictions, 0, 0 });
        }
        y += rowH;

        // Helper for rows with 2..3 compact action buttons on the right
        auto drawMultiBtnRow = [&](const MuiRect& row, const std::u32string& label, const std::vector<std::tuple<std::string, std::u32string, CheatCommand, bool>>& btns) {
            muiFillRect({ row.x + ui.dp(6.0f), row.bottom() - ui.dp(1.0f), std::max(ui.dp(20.0f), row.w - ui.dp(12.0f)), ui.dp(1.0f) }, pal.divider.withAlpha(190));
            float btnGap = ui.dp(6.0f);
            float btnW = std::clamp(row.w * (btns.size() >= 3 ? 0.145f : 0.175f), ui.dp(48.0f), ui.dp(80.0f));
            float btnH = std::min(std::max(touchMin, row.h - ui.dp(14.0f)), row.h - ui.dp(10.0f));
            float totalBtnsW = btns.size() * btnW + (btns.size() - 1) * btnGap;
            float lblX = row.x + sidePad;
            float lblW = std::max(ui.dp(60.0f), row.right() - sidePad - totalBtnsW - lblX - ui.dp(12.0f));
            float lblSz = std::max(cjkMin, muiFitTextSize(label, lblW, ui.dp(14.0f), cjkMin));
            muiDrawTextAligned(label, { lblX, row.y, lblW, row.h }, lblSz, pal.textPrimary, MuiAlign::Start, MuiAlign::Center);
            float bx = row.right() - sidePad - totalBtnsW;
            float by = row.centerY() - btnH * 0.5f;
            for (const auto& b : btns) {
                MuiRect br = { bx, by, btnW, btnH };
                if (worldOk && std::get<3>(b)) {
                    if (ui.button(std::get<0>(b), br, std::get<1>(b), MuiButtonStyle::Normal)) {
                        muiSkinPlayButtonSound(false);
                        cheatControllerEnqueue(std::get<2>(b));
                    }
                } else {
                    drawDisabledPill(ui, br, std::get<1>(b));
                }
                bx += btnW + btnGap;
            }
        };

        // 4. Experience
        if (visible(y, rowH)) {
            int xp = pcGetStat(PC_STAT_EXPERIENCE);
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%s: %d", muiText(1834, "XP"), xp);
            drawMultiBtnRow({ rect.x, y, rect.w, rowH }, muiDecodeGameText(buf), {
                { "cheats.rows.status.xp1k", U"+1K", { CheatCommandType::AddExperience, 1000, 0 }, true },
                { "cheats.rows.status.xp5k", U"+5K", { CheatCommandType::AddExperience, 5000, 0 }, true },
                { "cheats.rows.status.xp25k", U"+25K", { CheatCommandType::AddExperience, 25000, 0 }, true },
            });
        }
        y += rowH;

        // 5. Unspent Skill Points
        if (visible(y, rowH)) {
            int sp = pcGetStat(PC_STAT_UNSPENT_SKILL_POINTS);
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%s: %d", muiText(1835, "Skill Pts"), sp);
            drawMultiBtnRow({ rect.x, y, rect.w, rowH }, muiDecodeGameText(buf), {
                { "cheats.rows.status.sp_m10", U"-10", { CheatCommandType::AddSkillPoints, -10, 0 }, sp > 0 },
                { "cheats.rows.status.sp_p10", U"+10", { CheatCommandType::AddSkillPoints, 10, 0 }, sp < kCheatSkillPointMax },
                { "cheats.rows.status.sp_p50", U"+50", { CheatCommandType::AddSkillPoints, 50, 0 }, sp < kCheatSkillPointMax },
            });
        }
        y += rowH;

        // 6. Unspent Perk Picks
        if (visible(y, rowH)) {
            int owed = characterEditorGetPerkOwed();
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%s: %d", muiText(1836, "Perk Picks"), owed);
            drawMultiBtnRow({ rect.x, y, rect.w, rowH }, muiDecodeGameText(buf), {
                { "cheats.rows.status.perk_m1", U"-1", { CheatCommandType::AdjustPerkOwed, -1, 0 }, owed > 0 },
                { "cheats.rows.status.perk_p1", U"+1", { CheatCommandType::AdjustPerkOwed, 1, 0 }, owed < kCheatPerkOwedMax },
            });
        }
        y += rowH;

        // 7. Age
        if (visible(y, rowH)) {
            int age = gDude != nullptr ? critterGetStat(gDude, STAT_AGE) : 20;
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%s: %d", muiText(1837, "Age"), age);
            drawMultiBtnRow({ rect.x, y, rect.w, rowH }, muiDecodeGameText(buf), {
                { "cheats.rows.status.age_m1", U"-1", { CheatCommandType::AdjustAge, -1, 0 }, age > kCheatAgeMin },
                { "cheats.rows.status.age_p1", U"+1", { CheatCommandType::AdjustAge, 1, 0 }, age < kCheatAgeMax },
                { "cheats.rows.status.age_p5", U"+5", { CheatCommandType::AdjustAge, 5, 0 }, age < kCheatAgeMax },
            });
        }
        y += rowH;

        // 8. Gender
        if (visible(y, rowH)) {
            bool isFemale = gDude != nullptr && critterGetStat(gDude, STAT_GENDER) == GENDER_FEMALE;
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%s: %s", muiText(1838, "Gender"), isFemale ? muiText(1840, "Female") : muiText(1839, "Male"));
            if (drawActionRow(ui, "cheats.rows.status.gender", { rect.x, y, rect.w, rowH },
                    muiDecodeGameText(buf),
                    isInCombat() ? muiDecodeGameText(muiText(1833, "Exit combat before switching gender")) : U"",
                    muiDecodeGameText(muiText(1841, "Switch")),
                    MuiButtonStyle::Normal, worldOk && !isInCombat())) {
                muiSkinPlayButtonSound(false);
                cheatControllerEnqueue({ CheatCommandType::ToggleGender, 0, 0 });
            }
        }
        y += rowH;

        // 9. Highwayman Car Fuel
        if (visible(y, rowH)) {
            bool hasCar = gGameLoaded && gameGetGlobalVar(GVAR_PLAYER_GOT_CAR) != 0;
            int fuelPct = hasCar ? std::clamp((wmCarGasAmount() * 100) / CAR_FUEL_MAX, 0, 100) : 0;
            char buf[80];
            if (hasCar) {
                std::snprintf(buf, sizeof(buf), "%s: %d%%", muiText(1842, "Car Fuel"), fuelPct);
            } else {
                std::snprintf(buf, sizeof(buf), "%s", muiText(1790, "Acquire the Highwayman first"));
            }
            if (drawActionRow(ui, "cheats.rows.status.car_fuel", { rect.x, y, rect.w, rowH },
                    muiDecodeGameText(buf), U"",
                    muiDecodeGameText(muiText(1843, "Refill 100%")),
                    hasCar ? MuiButtonStyle::Primary : MuiButtonStyle::Normal, worldOk && hasCar)) {
                muiSkinPlayButtonSound(true);
                cheatControllerEnqueue({ CheatCommandType::RechargeCarFuel, 0, 0 });
            }
        }

        muiPopClip();
    }

    void CheatsScreen::buildStatsTab(MuiContext& ui, const MuiRect& rect, bool compact)
    {
        const MuiThemePalette& pal = muiSkinPalette();
        float touchMin = muiMinTouchPx(ui, 36.0f);
        float cjkMin = muiMinCjkTextPx(ui, 10.5f);
        bool worldOk = !cheatControllerIsBlockedByModalOrMode();

        size_t derivedCount = 0;
        const CheatDerivedStatSpec* derivedSpecs = cheatGetEditableDerivedStats(&derivedCount);
        float hdrH = ui.dp(24.0f);
        float rowH = std::max(touchMin + ui.dp(6.0f), ui.dp(compact ? 42.0f : 44.0f));
        float totalH = hdrH + rowH * (1.0f + PRIMARY_STAT_COUNT) + hdrH + rowH * (static_cast<float>(derivedCount) + 1.0f) + ui.dp(10.0f);

        if (resetScroll) {
            ui.setScroll("cheats.rows", 0.0f);
            resetScroll = false;
        }
        float offset = ui.scroll("cheats.rows", rect, totalH);
        muiPushClip(rect);

        float y = rect.y - offset;
        auto visible = [&](float rowY, float h) { return rowY + h >= rect.y && rowY <= rect.bottom(); };

        if (visible(y, hdrH)) {
            drawSectionHeader(ui, { rect.x, y, rect.w, hdrH }, muiDecodeGameText(muiText(1844, "SPECIAL Base Stats (1-10)")));
        }
        y += hdrH;

        if (visible(y, rowH) && drawActionRow(ui, "cheats.rows.stats.max_special", { rect.x, y, rect.w, rowH },
                muiDecodeGameText(muiText(1845, "Max All SPECIAL to 10")),
                U"",
                muiDecodeGameText(muiText(1846, "Set All 10")),
                MuiButtonStyle::Primary, worldOk)) {
            muiSkinPlayButtonSound(true);
            cheatControllerEnqueue({ CheatCommandType::MaxAllSpecial, 0, 0 });
        }
        y += rowH;

        static const char* const kSpecialNames[PRIMARY_STAT_COUNT] = {
            "STR", "PER", "END", "CHA", "INT", "AGI", "LCK",
        };
        for (int i = 0; i < PRIMARY_STAT_COUNT; i++) {
            MuiRect row = { rect.x, y, rect.w, rowH };
            y += rowH;
            if (!visible(row.y, row.h)) {
                continue;
            }
            muiFillRect({ row.x, row.bottom() - ui.dp(1.0f), row.w, ui.dp(1.0f) }, pal.divider);

            Stat st = static_cast<Stat>(i);
            const char* rawName = statGetName(st);
            std::u32string label = (rawName != nullptr && rawName[0] != '\0')
                ? muiDecodeGameText(rawName)
                : muiDecodeUtf8(kSpecialNames[i]);

            int baseVal = gDude != nullptr ? critterGetBaseStatWithTraitModifier(gDude, st) : 5;
            int effVal = gDude != nullptr ? critterGetStat(gDude, st) : baseVal;

            float sidePad = ui.dp(10.0f);
            float stepW = std::max(touchMin, ui.dp(42.0f));
            float valW = ui.dp(56.0f);
            float cy = row.centerY() - touchMin * 0.5f;
            MuiRect plusRect = { row.right() - sidePad - stepW, cy, stepW, touchMin };
            MuiRect valRect = { plusRect.x - valW - ui.dp(6.0f), cy, valW, touchMin };
            MuiRect minusRect = { valRect.x - stepW - ui.dp(6.0f), cy, stepW, touchMin };

            float lblW = std::max(ui.dp(60.0f), minusRect.x - (row.x + sidePad) - ui.dp(10.0f));
            float lblSz = std::max(cjkMin, muiFitTextSize(label, lblW, ui.dp(14.0f), cjkMin));
            muiDrawTextAligned(label, { row.x + sidePad, row.y, lblW, row.h }, lblSz, pal.textPrimary, MuiAlign::Start, MuiAlign::Center);

            char valBuf[24];
            if (effVal != baseVal) {
                std::snprintf(valBuf, sizeof(valBuf), "%d(%d)", baseVal, effVal);
            } else {
                std::snprintf(valBuf, sizeof(valBuf), "%d", baseVal);
            }
            muiDrawTextAligned(muiDecodeUtf8(valBuf), valRect, std::max(cjkMin, ui.dp(13.5f)), pal.phosphorBright, MuiAlign::Center, MuiAlign::Center);

            std::string minusId = "cheats.rows.stat." + std::to_string(i) + ".minus";
            std::string plusId = "cheats.rows.stat." + std::to_string(i) + ".plus";
            if (worldOk && baseVal > kCheatPrimaryStatMin) {
                if (ui.button(minusId, minusRect, U"-", MuiButtonStyle::Normal)) {
                    muiSkinPlayButtonSound(false);
                    cheatControllerEnqueue({ CheatCommandType::AdjustSpecial, i, -1 });
                }
            } else {
                drawDisabledPill(ui, minusRect, U"-");
            }
            if (worldOk && baseVal < kCheatPrimaryStatMax) {
                if (ui.button(plusId, plusRect, U"+", MuiButtonStyle::Normal)) {
                    muiSkinPlayButtonSound(false);
                    cheatControllerEnqueue({ CheatCommandType::AdjustSpecial, i, 1 });
                }
            } else {
                drawDisabledPill(ui, plusRect, U"+");
            }
        }

        if (visible(y, hdrH)) {
            drawSectionHeader(ui, { rect.x, y, rect.w, hdrH }, muiDecodeGameText(muiText(1847, "Permanent Derived Bonuses (F2SE)")));
        }
        y += hdrH;

        for (size_t i = 0; i < derivedCount; i++) {
            MuiRect row = { rect.x, y, rect.w, rowH };
            y += rowH;
            if (!visible(row.y, row.h)) {
                continue;
            }
            const CheatDerivedStatSpec& spec = derivedSpecs[i];
            muiFillRect({ row.x, row.bottom() - ui.dp(1.0f), row.w, ui.dp(1.0f) }, pal.divider);

            Stat st = static_cast<Stat>(spec.statId);
            int eff = gDude != nullptr ? critterGetStat(gDude, st) : 0;
            int bonus = gDude != nullptr ? critterGetBonusStat(gDude, st) : 0;

            float sidePad = ui.dp(10.0f);
            float btnW = std::clamp(row.w * 0.12f, ui.dp(42.0f), ui.dp(58.0f));
            float btnGap = ui.dp(4.0f);
            float cy = row.centerY() - touchMin * 0.5f;
            MuiRect largeRect = { row.right() - sidePad - btnW, cy, btnW, touchMin };
            MuiRect plusRect = { largeRect.x - btnGap - btnW, cy, btnW, touchMin };
            MuiRect minusRect = { plusRect.x - btnGap - btnW, cy, btnW, touchMin };

            char valBuf[48];
            std::snprintf(valBuf, sizeof(valBuf), "%d (%+d)", eff, bonus);
            float valW = ui.dp(compact ? 68.0f : 80.0f);
            MuiRect valRect = { minusRect.x - valW - ui.dp(8.0f), row.y, valW, row.h };
            float lblW = std::max(ui.dp(48.0f), valRect.x - (row.x + sidePad) - ui.dp(8.0f));
            std::u32string label = muiDecodeGameText(muiText(spec.labelMsgId, spec.fallbackLabel));
            float lblSz = std::max(cjkMin, muiFitTextSize(label, lblW, ui.dp(13.5f), cjkMin));
            muiDrawTextAligned(label, { row.x + sidePad, row.y, lblW, row.h }, lblSz, pal.textPrimary, MuiAlign::Start, MuiAlign::Center);
            muiDrawTextAligned(muiDecodeUtf8(valBuf), valRect, std::max(cjkMin, muiFitTextSize(muiDecodeUtf8(valBuf), valW, ui.dp(12.5f), cjkMin)),
                bonus != 0 ? pal.warningAccent : pal.phosphorBright, MuiAlign::End, MuiAlign::Center);

            char mLbl[16], pLbl[16], lLbl[16];
            std::snprintf(mLbl, sizeof(mLbl), "-%d", spec.stepSmall);
            std::snprintf(pLbl, sizeof(pLbl), "+%d", spec.stepSmall);
            std::snprintf(lLbl, sizeof(lLbl), "+%d", spec.stepLarge);

            std::string idBase = "cheats.rows.bonus." + std::to_string(i);
            if (worldOk && eff > spec.minEffective) {
                if (ui.button(idBase + ".minus", minusRect, muiDecodeUtf8(mLbl), MuiButtonStyle::Normal)) {
                    muiSkinPlayButtonSound(false);
                    cheatControllerEnqueue({ CheatCommandType::AdjustDerivedBonus, spec.statId, -spec.stepSmall });
                }
            } else {
                drawDisabledPill(ui, minusRect, muiDecodeUtf8(mLbl));
            }
            if (worldOk && eff < spec.maxEffective) {
                if (ui.button(idBase + ".plus", plusRect, muiDecodeUtf8(pLbl), MuiButtonStyle::Normal)) {
                    muiSkinPlayButtonSound(false);
                    cheatControllerEnqueue({ CheatCommandType::AdjustDerivedBonus, spec.statId, spec.stepSmall });
                }
                if (ui.button(idBase + ".large", largeRect, muiDecodeUtf8(lLbl), MuiButtonStyle::Normal)) {
                    muiSkinPlayButtonSound(false);
                    cheatControllerEnqueue({ CheatCommandType::AdjustDerivedBonus, spec.statId, spec.stepLarge });
                }
            } else {
                drawDisabledPill(ui, plusRect, muiDecodeUtf8(pLbl));
                drawDisabledPill(ui, largeRect, muiDecodeUtf8(lLbl));
            }
        }

        y += ui.dp(4.0f);
        if (visible(y, rowH)) {
            MuiRect resetBtn = { rect.x + ui.dp(10.0f), y + ui.dp(2.0f), std::max(ui.dp(60.0f), rect.w - ui.dp(20.0f)), std::max(touchMin, rowH - ui.dp(4.0f)) };
            if (worldOk) {
                if (ui.button("cheats.rows.bonus.reset", resetBtn, muiDecodeGameText(muiText(1802, "Reset Bonuses to Perk Baseline")), MuiButtonStyle::Danger)) {
                    muiSkinPlayButtonSound(true);
                    cheatControllerEnqueue({ CheatCommandType::ResetDerivedBonuses, 0, 0 });
                }
            } else {
                drawDisabledPill(ui, resetBtn, muiDecodeGameText(muiText(1802, "Reset Bonuses to Perk Baseline")));
            }
        }

        muiPopClip();
    }

    void CheatsScreen::buildSkillsTab(MuiContext& ui, const MuiRect& rect, bool compact)
    {
        const MuiThemePalette& pal = muiSkinPalette();
        float touchMin = muiMinTouchPx(ui, 36.0f);
        float cjkMin = muiMinCjkTextPx(ui, 10.5f);
        bool worldOk = !cheatControllerIsBlockedByModalOrMode();

        int maxTagSlots = (gDude != nullptr && perkGetRank(gDude, PERK_TAG) > 0) ? NUM_TAGGED_SKILLS : DEFAULT_TAGGED_SKILLS;
        int curTagCount = 0;
        Skill tagged[NUM_TAGGED_SKILLS] = {};
        if (gDude != nullptr) {
            skillsGetTagged(tagged, NUM_TAGGED_SKILLS);
            for (int i = 0; i < maxTagSlots; i++) {
                if (skillIsValid(tagged[i])) {
                    curTagCount++;
                }
            }
        }

        // Fixed preset bar at top of Skills tab.
        float sidePad = ui.dp(10.0f);
        float presetH = std::max(touchMin, ui.dp(compact ? 36.0f : 38.0f));
        float pGap = ui.dp(6.0f);
        float countW = ui.dp(compact ? 58.0f : 72.0f);
        float presetW = (rect.w - sidePad * 2.0f - countW - pGap * 3.0f) / 3.0f;
        const struct {
            int msgId;
            const char* fb;
        } kPresets[3] = {
            { 1806, "Combat 150%" },
            { 1807, "Utility 150%" },
            { 1808, "All 200%" },
        };
        for (int p = 0; p < 3; p++) {
            MuiRect pr = { rect.x + sidePad + p * (presetW + pGap), rect.y + ui.dp(2.0f), presetW, presetH };
            std::u32string plbl = muiDecodeGameText(muiText(kPresets[p].msgId, kPresets[p].fb));
            if (worldOk) {
                if (ui.button("cheats.skills.preset." + std::to_string(p), pr, plbl, MuiButtonStyle::Normal)) {
                    muiSkinPlayButtonSound(true);
                    cheatControllerEnqueue({ CheatCommandType::ApplySkillPreset, p, 0 });
                }
            } else {
                drawDisabledPill(ui, pr, plbl);
            }
        }
        char tagBuf[24];
        std::snprintf(tagBuf, sizeof(tagBuf), "TAG %d/%d", curTagCount, maxTagSlots);
        muiDrawTextAligned(muiDecodeUtf8(tagBuf), { rect.right() - sidePad - countW, rect.y + ui.dp(2.0f), countW, presetH },
            std::max(cjkMin, ui.dp(12.5f)), pal.warningAccent, MuiAlign::End, MuiAlign::Center);

        MuiRect listRect = { rect.x, rect.y + presetH + ui.dp(6.0f), rect.w, std::max(ui.dp(40.0f), rect.h - presetH - ui.dp(6.0f)) };
        float rowH = std::max(touchMin + ui.dp(6.0f), ui.dp(compact ? 42.0f : 44.0f));
        float totalH = rowH * static_cast<float>(SKILL_COUNT);

        if (resetScroll) {
            ui.setScroll("cheats.rows", 0.0f);
            resetScroll = false;
        }
        float offset = ui.scroll("cheats.rows", listRect, totalH);
        muiPushClip(listRect);

        float y = listRect.y - offset;
        for (int s = 0; s < SKILL_COUNT; s++) {
            MuiRect row = { listRect.x, y, listRect.w, rowH };
            y += rowH;
            if (row.bottom() < listRect.y || row.y > listRect.bottom()) {
                continue;
            }
            muiFillRect({ row.x, row.bottom() - ui.dp(1.0f), row.w, ui.dp(1.0f) }, pal.divider);

            Skill sk = static_cast<Skill>(s);
            bool isTagged = gDude != nullptr && skillIsTagged(sk);
            int val = gDude != nullptr ? skillGetValue(gDude, sk) : 0;

            float sidePad = ui.dp(10.0f);
            float cy = row.centerY() - touchMin * 0.5f;
            float tagW = touchMin;
            MuiRect tagRect = { row.x + sidePad, cy, tagW, touchMin };
            if (worldOk) {
                if (ui.button("cheats.rows.skill." + std::to_string(s) + ".tag", tagRect, isTagged ? U"★" : U"☆",
                        isTagged ? MuiButtonStyle::Primary : MuiButtonStyle::Normal)) {
                    muiSkinPlayButtonSound(false);
                    cheatControllerEnqueue({ CheatCommandType::ToggleTagSkill, s, 0 });
                }
            } else {
                drawDisabledPill(ui, tagRect, isTagged ? U"★" : U"☆");
            }

            float stepGap = ui.dp(3.5f);
            float btnW = std::clamp(row.w * 0.095f, touchMin, ui.dp(48.0f));
            MuiRect p10Rect = { row.right() - sidePad - btnW, cy, btnW, touchMin };
            MuiRect p1Rect = { p10Rect.x - stepGap - btnW, cy, btnW, touchMin };
            MuiRect m1Rect = { p1Rect.x - stepGap - btnW, cy, btnW, touchMin };
            MuiRect m10Rect = { m1Rect.x - stepGap - btnW, cy, btnW, touchMin };

            float valW = ui.dp(compact ? 42.0f : 50.0f);
            MuiRect valRect = { m10Rect.x - valW - ui.dp(6.0f), row.y, valW, row.h };
            float lblX = tagRect.right() + ui.dp(8.0f);
            float lblW = std::max(ui.dp(40.0f), valRect.x - lblX - ui.dp(6.0f));

            const char* rawName = skillGetName(sk);
            std::u32string label = (rawName != nullptr && rawName[0] != '\0') ? muiDecodeGameText(rawName) : muiDecodeUtf8("Skill");
            float lblSz = std::max(cjkMin, muiFitTextSize(label, lblW, ui.dp(13.5f), cjkMin));
            muiDrawTextAligned(label, { lblX, row.y, lblW, row.h }, lblSz, isTagged ? pal.warningAccent : pal.textPrimary, MuiAlign::Start, MuiAlign::Center);

            char valBuf[16];
            std::snprintf(valBuf, sizeof(valBuf), "%d%%", val);
            muiDrawTextAligned(muiDecodeUtf8(valBuf), valRect, std::max(cjkMin, ui.dp(13.0f)), pal.phosphorBright, MuiAlign::End, MuiAlign::Center);

            auto stepBtn = [&](const std::string& id, const MuiRect& r, const char32_t* lbl, int delta, bool allowed) {
                if (worldOk && allowed) {
                    if (ui.button(id, r, lbl, MuiButtonStyle::Normal)) {
                        muiSkinPlayButtonSound(false);
                        cheatControllerEnqueue({ CheatCommandType::AdjustSkillValue, s, delta });
                    }
                } else {
                    drawDisabledPill(ui, r, lbl);
                }
            };
            std::string baseId = "cheats.rows.skill." + std::to_string(s);
            stepBtn(baseId + ".m10", m10Rect, U"-10", -10, val > kCheatSkillMin);
            stepBtn(baseId + ".m1", m1Rect, U"-1", -1, val > kCheatSkillMin);
            stepBtn(baseId + ".p1", p1Rect, U"+1", 1, val < kCheatSkillMax);
            stepBtn(baseId + ".p10", p10Rect, U"+10", 10, val < kCheatSkillMax);
        }

        muiPopClip();
    }

    void CheatsScreen::buildPerksTab(MuiContext& ui, const MuiRect& rect, bool compact)
    {
        const MuiThemePalette& pal = muiSkinPalette();
        float touchMin = muiMinTouchPx(ui, 36.0f);
        float cjkMin = muiMinCjkTextPx(ui, 10.5f);
        bool worldOk = !cheatControllerIsBlockedByModalOrMode();

        // LT / RT cycle sub-filter pills.
        if (ui.interactive()) {
            if (muiFocusPollUiButton(MuiFocusAction::LT)) {
                perksFilter = (perksFilter + 3) % 4;
                resetScroll = true;
            } else if (muiFocusPollUiButton(MuiFocusAction::RT)) {
                perksFilter = (perksFilter + 1) % 4;
                resetScroll = true;
            }
        }

        // Gather owned count & trait count.
        int ownedCount = 0;
        std::vector<int> perkIds;
        if (gDude != nullptr) {
            for (int p = PERK_FIRST; p < PERK_COUNT; p++) {
                int maxRank = cheatGetEffectiveMaxPerkRank(p, perkGetMaxRank(static_cast<Perk>(p)), perkGetMinLevel(static_cast<Perk>(p)));
                if (maxRank <= 0) {
                    continue;
                }
                int r = perkGetRank(gDude, static_cast<Perk>(p));
                if (r > 0) {
                    ownedCount++;
                }
                if ((perksFilter == 0 && r > 0)
                    || (perksFilter == 1 && cheatIsEditableStandardPerk(p, perkGetMaxRank(static_cast<Perk>(p)), perkGetMinLevel(static_cast<Perk>(p))))
                    || (perksFilter == 2 && cheatIsCuratedSpecialPerk(p))) {
                    perkIds.push_back(p);
                }
            }
        }
        Trait t0 = TRAIT_INVALID, t1 = TRAIT_INVALID;
        traitsGetSelected(&t0, &t1);
        int traitCount = (traitIsValid(t0) ? 1 : 0) + (traitIsValid(t1) ? 1 : 0);

        // 4 sub-filter chips
        float sidePad = ui.dp(10.0f);
        float chipH = std::max(touchMin, ui.dp(compact ? 36.0f : 38.0f));
        float chipGap = ui.dp(6.0f);
        float chipW = (rect.w - sidePad * 2.0f - chipGap * 3.0f) * 0.25f;
        const int filterIds[4] = { 1809, 1810, 1812, 1813 };
        const char* filterFb[4] = { "Owned", "Standard", "Implants", "Traits" };
        for (int f = 0; f < 4; f++) {
            MuiRect cr = { rect.x + sidePad + f * (chipW + chipGap), rect.y + ui.dp(2.0f), chipW, chipH };
            std::u32string fl = muiDecodeGameText(muiText(filterIds[f], filterFb[f]));
            if (f == 0) {
                std::string suffix = "(" + std::to_string(ownedCount) + ")";
                fl += muiDecodeUtf8(suffix.c_str());
            } else if (f == 3) {
                std::string suffix = "(" + std::to_string(traitCount) + "/2)";
                fl += muiDecodeUtf8(suffix.c_str());
            }
            bool active = (perksFilter == f);
            if (ui.button("cheats.perks.filter." + std::to_string(f), cr, fl, active ? MuiButtonStyle::Primary : MuiButtonStyle::Normal)) {
                if (!active) {
                    muiSkinPlayButtonSound(false);
                    perksFilter = f;
                    resetScroll = true;
                }
            }
        }

        MuiRect listRect = { rect.x, rect.y + chipH + ui.dp(6.0f), rect.w, std::max(ui.dp(40.0f), rect.h - chipH - ui.dp(6.0f)) };
        float rowH = std::max(touchMin + ui.dp(12.0f), ui.dp(compact ? 48.0f : 52.0f));
        float totalH = (perksFilter == 3)
            ? (rowH * static_cast<float>(TRAIT_COUNT))
            : (perkIds.empty() ? rowH : rowH * static_cast<float>(perkIds.size()));

        if (resetScroll) {
            ui.setScroll("cheats.rows", 0.0f);
            resetScroll = false;
        }
        float offset = ui.scroll("cheats.rows", listRect, totalH);
        muiPushClip(listRect);

        float y = listRect.y - offset;
        if (perksFilter == 3) {
            for (int t = TRAIT_FIRST; t < TRAIT_COUNT; t++) {
                MuiRect row = { listRect.x, y, listRect.w, rowH };
                y += rowH;
                if (row.bottom() < listRect.y || row.y > listRect.bottom()) {
                    continue;
                }
                muiFillRect({ row.x, row.bottom() - ui.dp(1.0f), row.w, ui.dp(1.0f) }, pal.divider);
                Trait trait = static_cast<Trait>(t);
                bool selected = (t0 == trait || t1 == trait);
                const char* rawName = traitGetName(trait);
                const char* rawDesc = traitGetDescription(trait);
                std::u32string title = (rawName != nullptr && rawName[0] != '\0') ? muiDecodeGameText(rawName) : muiDecodeUtf8("Trait");
                std::u32string desc = (rawDesc != nullptr && rawDesc[0] != '\0') ? muiDecodeGameText(rawDesc) : U"";

                float sidePad = ui.dp(10.0f);
                float btnW = std::clamp(row.w * 0.22f, ui.dp(74.0f), ui.dp(110.0f));
                MuiRect btnRect = { row.right() - sidePad - btnW, row.centerY() - touchMin * 0.5f, btnW, touchMin };
                float txtW = std::max(ui.dp(60.0f), btnRect.x - (row.x + sidePad) - ui.dp(10.0f));
                muiDrawTextAligned(title, { row.x + sidePad, row.y + ui.dp(4.0f), txtW, row.h * 0.46f },
                    std::max(cjkMin, muiFitTextSize(title, txtW, ui.dp(14.0f), cjkMin)), selected ? pal.warningAccent : pal.textPrimary, MuiAlign::Start, MuiAlign::Center);
                if (!desc.empty()) {
                    muiDrawTextAligned(desc, { row.x + sidePad, row.y + row.h * 0.50f, txtW, row.h * 0.44f },
                        std::max(cjkMin, muiFitTextSize(desc, txtW, ui.dp(11.5f), cjkMin)), pal.textMuted, MuiAlign::Start, MuiAlign::Center);
                }
                std::u32string verb = muiDecodeGameText(muiText(selected ? 1815 : 1814, selected ? "Selected" : "Select"));
                if (worldOk && (selected || traitCount < TRAITS_MAX_SELECTED_COUNT)) {
                    if (ui.button("cheats.rows.trait." + std::to_string(t), btnRect, verb, selected ? MuiButtonStyle::Primary : MuiButtonStyle::Normal)) {
                        muiSkinPlayButtonSound(false);
                        cheatControllerEnqueue({ CheatCommandType::ToggleTrait, t, 0 });
                    }
                } else {
                    drawDisabledPill(ui, btnRect, verb);
                }
            }
        } else if (perkIds.empty()) {
            muiDrawTextAligned(muiDecodeGameText(muiText(1816, "No owned perks yet")), listRect,
                std::max(cjkMin, ui.dp(12.5f)), pal.textMuted, MuiAlign::Center, MuiAlign::Center);
        } else {
            for (int p : perkIds) {
                MuiRect row = { listRect.x, y, listRect.w, rowH };
                y += rowH;
                if (row.bottom() < listRect.y || row.y > listRect.bottom()) {
                    continue;
                }
                muiFillRect({ row.x, row.bottom() - ui.dp(1.0f), row.w, ui.dp(1.0f) }, pal.divider);

                Perk perk = static_cast<Perk>(p);
                int rank = gDude != nullptr ? perkGetRank(gDude, perk) : 0;
                int maxRank = cheatGetEffectiveMaxPerkRank(p, perkGetMaxRank(perk), perkGetMinLevel(perk));
                const char* rawName = perkGetName(perk);
                const char* rawDesc = perkGetDescription(perk);
                std::u32string title = (rawName != nullptr && rawName[0] != '\0') ? muiDecodeGameText(rawName) : muiDecodeUtf8("Perk");
                std::u32string desc = (rawDesc != nullptr && rawDesc[0] != '\0') ? muiDecodeGameText(rawDesc) : U"";

                float sidePad = ui.dp(10.0f);
                float stepW = std::max(touchMin, ui.dp(40.0f));
                float valW = ui.dp(48.0f);
                float cy = row.centerY() - touchMin * 0.5f;
                MuiRect plusRect = { row.right() - sidePad - stepW, cy, stepW, touchMin };
                MuiRect valRect = { plusRect.x - valW - ui.dp(4.0f), cy, valW, touchMin };
                MuiRect minusRect = { valRect.x - stepW - ui.dp(4.0f), cy, stepW, touchMin };
                float txtW = std::max(ui.dp(60.0f), minusRect.x - (row.x + sidePad) - ui.dp(10.0f));

                muiDrawTextAligned(title, { row.x + sidePad, row.y + ui.dp(4.0f), txtW, row.h * 0.46f },
                    std::max(cjkMin, muiFitTextSize(title, txtW, ui.dp(14.0f), cjkMin)), rank > 0 ? pal.warningAccent : pal.textPrimary, MuiAlign::Start, MuiAlign::Center);
                if (!desc.empty()) {
                    muiDrawTextAligned(desc, { row.x + sidePad, row.y + row.h * 0.50f, txtW, row.h * 0.44f },
                        std::max(cjkMin, muiFitTextSize(desc, txtW, ui.dp(11.5f), cjkMin)), pal.textMuted, MuiAlign::Start, MuiAlign::Center);
                }

                char rankBuf[24];
                std::snprintf(rankBuf, sizeof(rankBuf), "%d/%d", rank, maxRank);
                muiDrawTextAligned(muiDecodeUtf8(rankBuf), valRect, std::max(cjkMin, ui.dp(11.5f)),
                    rank > 0 ? pal.phosphorBright : pal.textMuted, MuiAlign::Center, MuiAlign::Center);

                std::string idBase = "cheats.rows.perk." + std::to_string(p);
                if (worldOk && rank > 0) {
                    if (ui.button(idBase + ".minus", minusRect, U"-", MuiButtonStyle::Normal)) {
                        muiSkinPlayButtonSound(false);
                        cheatControllerEnqueue({ CheatCommandType::AdjustPerkRank, p, -1 });
                    }
                } else {
                    drawDisabledPill(ui, minusRect, U"-");
                }
                if (worldOk && rank < maxRank) {
                    if (ui.button(idBase + ".plus", plusRect, U"+", MuiButtonStyle::Normal)) {
                        muiSkinPlayButtonSound(false);
                        cheatControllerEnqueue({ CheatCommandType::AdjustPerkRank, p, 1 });
                    }
                } else {
                    drawDisabledPill(ui, plusRect, U"+");
                }
            }
        }

        muiPopClip();
    }

    void CheatsScreen::buildRepSupplyTab(MuiContext& ui, const MuiRect& rect, bool compact)
    {
        const MuiThemePalette& pal = muiSkinPalette();
        float touchMin = muiMinTouchPx(ui, 36.0f);
        float cjkMin = muiMinCjkTextPx(ui, 10.5f);
        bool worldOk = !cheatControllerIsBlockedByModalOrMode();

        size_t singleCount = 0;
        const CheatSingleItemSpec* singleSpecs = cheatGetEndgameSingleItems(&singleCount);

        float hdrH = ui.dp(28.0f);
        float infoH = ui.dp(32.0f);
        float rowH = std::max(touchMin + ui.dp(12.0f), ui.dp(compact ? 48.0f : 52.0f));
        float totalH = infoH + ui.dp(4.0f) + hdrH + rowH * 3.0f + hdrH + rowH * 6.0f + hdrH + rowH * static_cast<float>(singleCount) + ui.dp(12.0f);

        if (resetScroll) {
            ui.setScroll("cheats.rows", 0.0f);
            resetScroll = false;
        }
        float offset = ui.scroll("cheats.rows", rect, totalH);
        muiPushClip(rect);

        float y = rect.y - offset;
        auto visible = [&](float rowY, float h) { return rowY + h >= rect.y && rowY <= rect.bottom(); };

        int karma = gGameLoaded ? gameGetGlobalVar(GVAR_PLAYER_REPUTATION) : 0;
        int cityId = -1;
        int townGvar = cheatGetCurrentTownRepGvar(&cityId);
        int townRep = (townGvar >= 0) ? gameGetGlobalVar(static_cast<GameGlobalVar>(townGvar)) : 0;
        int caps = gDude != nullptr ? itemGetTotalCaps(gDude) : 0;
        int curW = gDude != nullptr ? objectGetInventoryWeight(gDude) : 0;
        int maxW = gDude != nullptr ? critterGetStat(gDude, STAT_CARRY_WEIGHT) : 0;

        if (visible(y, infoH)) {
            char buf[160];
            std::snprintf(buf, sizeof(buf), "KARMA %d   CAPS %d   WT %d/%d", karma, caps, curW, maxW);
            MuiRect banner = { rect.x + ui.dp(6.0f), y + ui.dp(2.0f), std::max(ui.dp(40.0f), rect.w - ui.dp(12.0f)), infoH - ui.dp(4.0f) };
            muiFillRoundRect(banner, ui.dp(3.0f), pal.crtShadow.withAlpha(210));
            muiStrokeRoundRect(banner, ui.dp(3.0f), ui.dp(1.0f), pal.divider);
            MuiRect bText = banner.inset(ui.dp(10.0f), ui.dp(2.0f));
            muiDrawTextAligned(muiDecodeUtf8(buf), bText,
                std::max(cjkMin, muiFitTextSize(muiDecodeUtf8(buf), bText.w, ui.dp(13.0f), cjkMin)),
                pal.phosphorBright, MuiAlign::Start, MuiAlign::Center);
        }
        y += infoH + ui.dp(4.0f);

        if (visible(y, hdrH)) {
            drawSectionHeader(ui, { rect.x, y, rect.w, hdrH }, muiDecodeGameText(muiText(1848, "Karma, Infamy & Town Reputation")));
        }
        y += hdrH;

        auto drawCompactBtnRow = [&](const MuiRect& row, const std::u32string& label, const std::vector<std::tuple<std::string, std::u32string, CheatCommand, MuiButtonStyle, bool>>& btns) {
            float sidePad = ui.dp(10.0f);
            muiFillRect({ row.x + ui.dp(6.0f), row.bottom() - ui.dp(1.0f), std::max(ui.dp(20.0f), row.w - ui.dp(12.0f)), ui.dp(1.0f) }, pal.divider.withAlpha(190));
            float btnGap = ui.dp(4.0f);
            float btnW = std::clamp(((row.w - sidePad * 2.0f) * 0.56f) / static_cast<float>(btns.size()), ui.dp(46.0f), ui.dp(78.0f));
            float totalBW = btnW * static_cast<float>(btns.size()) + btnGap * static_cast<float>(btns.size() - 1);
            float lblW = std::max(ui.dp(48.0f), row.right() - sidePad - totalBW - (row.x + sidePad) - ui.dp(10.0f));
            muiDrawTextAligned(label, { row.x + sidePad, row.y, lblW, row.h },
                std::max(cjkMin, muiFitTextSize(label, lblW, ui.dp(13.5f), cjkMin)), pal.textPrimary, MuiAlign::Start, MuiAlign::Center);
            float bx = row.right() - sidePad - totalBW;
            float by = row.centerY() - touchMin * 0.5f;
            for (const auto& b : btns) {
                MuiRect br = { bx, by, btnW, touchMin };
                if (worldOk && std::get<4>(b)) {
                    if (ui.button(std::get<0>(b), br, std::get<1>(b), std::get<3>(b))) {
                        muiSkinPlayButtonSound(false);
                        cheatControllerEnqueue(std::get<2>(b));
                    }
                } else {
                    drawDisabledPill(ui, br, std::get<1>(b));
                }
                bx += btnW + btnGap;
            }
        };

        // Karma
        if (visible(y, rowH)) {
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%s: %d", muiText(1849, "Karma"), karma);
            drawCompactBtnRow({ rect.x, y, rect.w, rowH }, muiDecodeGameText(buf), {
                { "cheats.rows.rep.karma_m100", U"-100", { CheatCommandType::AdjustKarma, -100, 0 }, MuiButtonStyle::Normal, true },
                { "cheats.rows.rep.karma_p100", U"+100", { CheatCommandType::AdjustKarma, 100, 0 }, MuiButtonStyle::Normal, true },
                { "cheats.rows.rep.karma_p500", U"+500", { CheatCommandType::AdjustKarma, 500, 0 }, MuiButtonStyle::Primary, true },
                { "cheats.rows.rep.karma_0", muiDecodeGameText(muiText(1850, "Zero")), { CheatCommandType::AdjustKarma, 0, 1 }, MuiButtonStyle::Normal, true },
            });
        }
        y += rowH;

        // Current Town Rep
        if (visible(y, rowH)) {
            std::u32string townLbl;
            if (townGvar >= 0 && cityId >= 0) {
                char cityName[128] = {};
                wmGetAreaIdxName(static_cast<City>(cityId), cityName);
                char buf[160];
                std::snprintf(buf, sizeof(buf), "%s: %d", cityName[0] != '\0' ? cityName : muiText(1851, "Town"), townRep);
                townLbl = muiDecodeGameText(buf);
            } else {
                townLbl = muiDecodeGameText(muiText(1820, "No town reputation for this map"));
            }
            bool hasTown = (townGvar >= 0);
            drawCompactBtnRow({ rect.x, y, rect.w, rowH }, townLbl, {
                { "cheats.rows.rep.town_m15", U"-15", { CheatCommandType::AdjustCurrentTownRep, -15, 0 }, MuiButtonStyle::Normal, hasTown },
                { "cheats.rows.rep.town_p15", U"+15", { CheatCommandType::AdjustCurrentTownRep, 15, 0 }, MuiButtonStyle::Normal, hasTown },
                { "cheats.rows.rep.town_p30", U"+30", { CheatCommandType::AdjustCurrentTownRep, 30, 0 }, MuiButtonStyle::Primary, hasTown },
                { "cheats.rows.rep.town_0", muiDecodeGameText(muiText(1850, "Zero")), { CheatCommandType::AdjustCurrentTownRep, 0, 1 }, MuiButtonStyle::Normal, hasTown },
            });
        }
        y += rowH;

        // Infamy Whitewash (Childkiller, Slaver, Berserker)
        if (visible(y, rowH)) {
            bool isCk = gGameLoaded && (gameGetGlobalVar(GVAR_CHILDKILLER_REPUTATION) != 0 || killsGetByType(KILL_TYPE_CHILD) > 0);
            bool isSlv = gGameLoaded && gameGetGlobalVar(GVAR_REPUTATION_SLAVER) != 0;
            bool isBsk = gGameLoaded && gameGetGlobalVar(GVAR_BERSERKER_REPUTATION) != 0;
            float sidePad = ui.dp(10.0f);
            float gap = ui.dp(6.0f);
            float bw = (rect.w - sidePad * 2.0f - gap * 2.0f) / 3.0f;
            float by = y + (rowH - touchMin) * 0.5f;
            auto infamyBtn = [&](int idx, const char* id, int msgId, const char* fb, bool active) {
                MuiRect br = { rect.x + sidePad + idx * (bw + gap), by, bw, touchMin };
                std::u32string lbl = muiDecodeGameText(muiText(msgId, fb));
                if (worldOk) {
                    if (ui.button(id, br, lbl, active ? MuiButtonStyle::Danger : MuiButtonStyle::Normal)) {
                        muiSkinPlayButtonSound(true);
                        cheatControllerEnqueue({ CheatCommandType::ClearInfamy, idx, 0 });
                    }
                } else {
                    drawDisabledPill(ui, br, lbl);
                }
            };
            muiFillRect({ rect.x, y + rowH - ui.dp(1.0f), rect.w, ui.dp(1.0f) }, pal.divider);
            infamyBtn(0, "cheats.rows.rep.clear_ck", 1821, "Clear Childkiller", isCk);
            infamyBtn(1, "cheats.rows.rep.clear_slv", 1822, "Clear Slaver", isSlv);
            infamyBtn(2, "cheats.rows.rep.clear_bsk", 1823, "Clear Berserker", isBsk);
        }
        y += rowH;

        if (visible(y, hdrH)) {
            drawSectionHeader(ui, { rect.x, y, rect.w, hdrH }, muiDecodeGameText(muiText(1852, "Caps, Smart Ammo & Supply Packs")));
        }
        y += hdrH;

        // Caps
        if (visible(y, rowH)) {
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%s: %d", muiText(1853, "Caps"), caps);
            drawCompactBtnRow({ rect.x, y, rect.w, rowH }, muiDecodeGameText(buf), {
                { "cheats.rows.caps1k", U"+1K", { CheatCommandType::AddCaps, 1000, 0 }, MuiButtonStyle::Normal, true },
                { "cheats.rows.caps10k", U"+10K", { CheatCommandType::AddCaps, 10000, 0 }, MuiButtonStyle::Primary, true },
                { "cheats.rows.caps100k", U"+100K", { CheatCommandType::AddCaps, 100000, 0 }, MuiButtonStyle::Normal, true },
            });
        }
        y += rowH;

        // Smart Weapon Ammo
        if (visible(y, rowH) && drawActionRow(ui, "cheats.rows.supply.smart_ammo", { rect.x, y, rect.w, rowH },
                muiDecodeGameText(muiText(1817, "Refill Held Weapon & +5 Ammo")),
                muiDecodeGameText(muiText(1819, "Detects active hand caliber automatically")),
                muiDecodeGameText(muiText(1854, "Refill")),
                MuiButtonStyle::Primary, worldOk)) {
            muiSkinPlayButtonSound(true);
            cheatControllerEnqueue({ CheatCommandType::RefillHeldWeaponAndSpawnAmmo, 0, 0 });
        }
        y += rowH;

        // 4 Supply Packs
        const struct {
            const char* id;
            CheatItemPack pack;
            int titleId;
            const char* titleFb;
            int noteId;
            const char* noteFb;
        } kPacks[4] = {
            { "cheats.rows.pack_med", CheatItemPack::Medical, 1727, "Medical Supply Pack", 1728, "Stimpaks, RadAway, Rad-X, Antidote & Trauma Kits" },
            { "cheats.rows.pack_tech", CheatItemPack::Tech, 1729, "Explorer Tech Pack", 1730, "Stealth Boy, Motion Sensor, Shades & Energy Cells" },
            { "cheats.rows.pack_books", CheatItemPack::BooksAndTools, 1824, "Skill Books & Medical Pack", 1855, "Skill books, Doctor's Bag & Lingual Enhancer" },
            { "cheats.rows.pack_power", CheatItemPack::Power, 1731, "Endgame Power Pack", 1732, "Advanced Power Armor, Solar Scorcher & Mega Power Fist" },
        };
        for (const auto& pk : kPacks) {
            if (visible(y, rowH) && drawActionRow(ui, pk.id, { rect.x, y, rect.w, rowH },
                    muiDecodeGameText(muiText(pk.titleId, pk.titleFb)),
                    muiDecodeGameText(muiText(pk.noteId, pk.noteFb)),
                    muiDecodeGameText(muiText(1717, "Supply")),
                    MuiButtonStyle::Normal, worldOk)) {
                muiSkinPlayButtonSound(false);
                cheatControllerEnqueue({ CheatCommandType::SpawnItemPack, static_cast<int>(pk.pack), 0 });
            }
            y += rowH;
        }

        // Endgame Single Items (+1)
        if (visible(y, hdrH)) {
            drawSectionHeader(ui, { rect.x, y, rect.w, hdrH }, muiDecodeGameText(muiText(1856, "Single Endgame Gear (+1)")));
        }
        y += hdrH;

        for (size_t i = 0; i < singleCount; i++) {
            if (visible(y, rowH)) {
                const CheatSingleItemSpec& sp = singleSpecs[i];
                Proto* proto = nullptr;
                bool exists = gGameLoaded && protoGetProto(ProtoId(sp.pid), &proto) == 0 && proto != nullptr;
                std::u32string name = muiDecodeGameText(muiText(sp.labelMsgId, sp.fallbackName));
                if (exists) {
                    const char* pname = protoGetName(ProtoId(sp.pid));
                    if (pname != nullptr && pname[0] != '\0') {
                        name = muiDecodeGameText(pname);
                    }
                }
                if (drawActionRow(ui, "cheats.rows.item." + std::to_string(i), { rect.x, y, rect.w, rowH },
                        name, U"", U"+1", MuiButtonStyle::Normal, worldOk && exists)) {
                    muiSkinPlayButtonSound(false);
                    cheatControllerEnqueue({ CheatCommandType::SpawnSingleItem, static_cast<int>(i), 0 });
                }
            }
            y += rowH;
        }

        muiPopClip();
    }

    void CheatsScreen::buildSustainTab(MuiContext& ui, const MuiRect& rect, bool compact)
    {
        const MuiThemePalette& pal = muiSkinPalette();
        float touchMin = muiMinTouchPx(ui, 36.0f);
        float cjkMin = muiMinCjkTextPx(ui, 10.5f);

        struct SustainRowDef {
            CheatSustainToggle toggle;
            int titleId;
            const char* titleFallback;
            int noteId;
            const char* noteFallback;
            bool value;
        };
        const SustainRowDef items[6] = {
            { CheatSustainToggle::InfiniteAmmo, 1803, "Infinite Ammo (Protagonist)", 1804, "Keeps active guns topped up; never duplicates grenades", settings.handheld.cheat_infinite_ammo },
            { CheatSustainToggle::InfiniteCarry, 1733, "Infinite Carry Weight", 1734, "No encumbrance penalty; config-only (SAVE.DAT stays vanilla)", settings.handheld.cheat_infinite_carry },
            { CheatSustainToggle::InfiniteAp, 1735, "Infinite Combat AP", 1736, "Refills AP during player turn (auto-paused during Auto-Combat)", settings.handheld.cheat_infinite_ap },
            { CheatSustainToggle::GodMode, 1737, "God Mode (No Damage)", 1738, "Blocks player HP loss, cripple, and lethal hits at runtime", settings.handheld.cheat_god_mode },
            { CheatSustainToggle::AlwaysHit, 1739, "Always Hit (95% VATS)", 1740, "Forces 95% hit chance against hostile targets", settings.handheld.cheat_always_hit },
            { CheatSustainToggle::InfiniteCarFuel, 1857, "Infinite Car Fuel", 1858, "Prevents Highwayman fuel cell drain on the world map", settings.handheld.cheat_infinite_car_fuel },
        };

        float rowH = std::max(touchMin + ui.dp(16.0f), ui.dp(compact ? 52.0f : 56.0f));
        float resetBtnH = std::max(touchMin + ui.dp(4.0f), ui.dp(40.0f));
        float totalH = rowH * 6.0f + resetBtnH + ui.dp(12.0f);

        if (resetScroll) {
            ui.setScroll("cheats.rows", 0.0f);
            resetScroll = false;
        }
        float offset = ui.scroll("cheats.rows", rect, totalH);
        muiPushClip(rect);

        float y = rect.y - offset;
        for (int i = 0; i < 6; i++) {
            MuiRect row = { rect.x, y, rect.w, rowH };
            y += rowH;
            if (row.bottom() < rect.y || row.y > rect.bottom()) {
                continue;
            }
            muiFillRect({ row.x, row.bottom() - ui.dp(1.0f), row.w, ui.dp(1.0f) }, pal.divider);

            float sidePad = ui.dp(10.0f);
            float swW = ui.dp(58.0f);
            MuiRect swRect = { row.right() - sidePad - swW, row.centerY() - touchMin * 0.5f, swW, touchMin };

            float textX = row.x + sidePad;
            float textW = std::max(ui.dp(60.0f), swRect.x - textX - ui.dp(12.0f));
            std::u32string title = muiDecodeGameText(muiText(items[i].titleId, items[i].titleFallback));
            std::u32string note = muiDecodeGameText(muiText(items[i].noteId, items[i].noteFallback));

            float titleSz = std::max(cjkMin, muiFitTextSize(title, textW, ui.dp(14.5f), cjkMin));
            float noteSz = std::max(cjkMin, muiFitTextSize(note, textW, ui.dp(11.5f), cjkMin));
            MuiRect titleRect = { textX, row.y + ui.dp(5.0f), textW, row.h * 0.45f };
            MuiRect noteRect = { textX, titleRect.bottom() + ui.dp(1.0f), textW, std::max(ui.dp(15.0f), row.bottom() - titleRect.bottom() - ui.dp(5.0f)) };
            muiDrawTextAligned(title, titleRect, titleSz, pal.textPrimary, MuiAlign::Start, MuiAlign::Center);
            muiDrawTextAligned(note, noteRect, noteSz, pal.textMuted, MuiAlign::Start, MuiAlign::Center);

            bool on = items[i].value;
            std::string swId = "cheats.rows.sustain." + std::to_string(i);
            if (ui.toggle(swId, swRect, &on)) {
                muiSkinPlayButtonSound(false);
                cheatControllerEnqueue({ CheatCommandType::SetSustainToggle, static_cast<int>(items[i].toggle), on ? 1 : 0 });
            }
        }

        y += ui.dp(8.0f);
        MuiRect resetBtn = { rect.x + ui.dp(10.0f), y, std::max(ui.dp(60.0f), rect.w - ui.dp(20.0f)), resetBtnH };
        if (ui.button("cheats.rows.reset_sustain", resetBtn, muiDecodeGameText(muiText(1741, "Reset All Sustain Toggles")), MuiButtonStyle::Danger)) {
            muiSkinPlayButtonSound(true);
            cheatControllerEnqueue({ CheatCommandType::ResetAllSustain, 0, 0 });
        }

        muiPopClip();
    }

    void CheatsScreen::build(MuiContext& ui)
    {
        const MuiThemePalette& pal = muiSkinPalette();
        const bool retro = muiSkinIsRetroTheme();
        float touchMin = muiMinTouchPx(ui, 36.0f);
        float cjkMin = muiMinCjkTextPx(ui, 11.0f);
        ui.dim();

        MuiRect safe = ui.safeRect().inset(ui.dp(8.0f));
        bool compact = safe.h < ui.dp(360.0f) || safe.w < ui.dp(480.0f);
        float cardW = std::min(safe.w, ui.dp(retro ? 780.0f : 720.0f));
        float cardH = std::min(safe.h, ui.dp(retro ? 580.0f : 540.0f));
        MuiRect card = { safe.centerX() - cardW * 0.5f, safe.centerY() - cardH * 0.5f, cardW, cardH };

        if (ui.tappedOutside(card)) {
            back();
        }

        ui.region(card);
        std::u32string title = muiDecodeGameText(muiText(1712, "Protagonist Editor"));
        muiSkinDrawSurfacePanel(card, ui.pixelsPerDp, MuiSurfaceVariant::Window, true, title);

        // Riveted ChassisPanel border is ~17.5dp thick plus the 22dp hazard title header at top.
        float padX = ui.dp(retro ? (compact ? 18.0f : 22.0f) : (compact ? 7.0f : 10.0f));
        float padTop = ui.dp(retro ? (compact ? 26.0f : 32.0f) : (compact ? 26.0f : 32.0f));
        float padBottom = ui.dp(retro ? (compact ? 18.0f : 22.0f) : (compact ? 8.0f : 10.0f));
        MuiRect inner = {
            card.x + padX,
            card.y + padTop,
            std::max(ui.dp(200.0f), card.w - padX * 2.0f),
            std::max(ui.dp(140.0f), card.h - padTop - padBottom),
        };

        if (ui.interactive()) {
            if (muiFocusPollUiButton(MuiFocusAction::LB)) {
                int idx = (static_cast<int>(category) + static_cast<int>(CheatCategory::Count) - 1) % static_cast<int>(CheatCategory::Count);
                switchCategory(static_cast<CheatCategory>(idx));
            } else if (muiFocusPollUiButton(MuiFocusAction::RB)) {
                int idx = (static_cast<int>(category) + 1) % static_cast<int>(CheatCategory::Count);
                switchCategory(static_cast<CheatCategory>(idx));
            }
        }

        // 6 concise top tabs (>= 36dp tall; fits 4:3 640x480@1.5 ~62dp/tab cleanly).
        constexpr int kTabCount = static_cast<int>(CheatCategory::Count);
        float tabH = std::max(touchMin, ui.dp(compact ? 36.0f : 42.0f));
        float tabGap = ui.dp(compact ? 4.0f : 6.0f);
        float tabW = (inner.w - tabGap * (kTabCount - 1)) / static_cast<float>(kTabCount);
        for (int i = 0; i < kTabCount; i++) {
            MuiRect tabRect = { inner.x + i * (tabW + tabGap), inner.y, tabW, tabH };
            bool active = (category == kCategories[i].cat);
            std::string tabId = "cheats.tab." + std::to_string(i);
            std::u32string tabLabel = muiDecodeGameText(muiText(kCategories[i].msgId, kCategories[i].fallback));
            if (ui.button(tabId, tabRect, tabLabel, active ? MuiButtonStyle::Primary : MuiButtonStyle::Normal)) {
                switchCategory(kCategories[i].cat);
            }
        }

        // Footer: Hint | Revert session changes | Back (cleanly inside bottom riveted frame)
        float footerH = std::max(touchMin, ui.dp(compact ? 38.0f : 42.0f));
        float gap = ui.dp(compact ? 6.0f : 10.0f);
        MuiRect footerRect = { inner.x, inner.bottom() - footerH, inner.w, footerH };
        float backW = std::clamp(footerRect.w * 0.20f, ui.dp(76.0f), ui.dp(120.0f));
        float revertW = std::clamp(footerRect.w * 0.29f, ui.dp(106.0f), ui.dp(168.0f));
        MuiRect backRect = { footerRect.right() - backW, footerRect.y, backW, footerRect.h };
        MuiRect revertRect = { backRect.x - gap - revertW, footerRect.y, revertW, footerRect.h };

        if (ui.button("cheats.back", backRect, muiDecodeGameText(muiText(1326, "Back")), MuiButtonStyle::Normal)) {
            muiSkinPlayButtonSound(false);
            back();
        }
        bool hasChanges = cheatControllerHasSessionChanges();
        std::u32string revertLabel = muiDecodeGameText(muiText(1781, "Revert Session"));
        if (hasChanges) {
            if (ui.button("cheats.revert", revertRect, revertLabel, MuiButtonStyle::Danger)) {
                muiSkinPlayButtonSound(true);
                cheatControllerEnqueue({ CheatCommandType::RevertSessionSnapshot, 0, 0 });
            }
        } else {
            drawDisabledPill(ui, revertRect, revertLabel);
        }

        MuiRect hintRect = { footerRect.x + ui.dp(4.0f), footerRect.y, std::max(ui.dp(32.0f), revertRect.x - footerRect.x - ui.dp(12.0f)), footerRect.h };
        std::u32string hintText = muiDecodeGameText(muiText(1782, "Protagonist only · Vanilla SAVE.DAT"));
        float hintSz = std::max(cjkMin, muiFitTextSize(hintText, hintRect.w, ui.dp(12.0f), cjkMin));
        muiPushClip(hintRect);
        muiDrawTextAligned(hintText, hintRect, hintSz, pal.textMuted, MuiAlign::Start, MuiAlign::Center);
        muiPopClip();

        MuiRect bodyRect = { inner.x, inner.y + tabH + gap, inner.w, std::max(ui.dp(60.0f), footerRect.y - gap - (inner.y + tabH + gap)) };
        muiSkinDrawSurfacePanel(bodyRect, ui.pixelsPerDp, MuiSurfaceVariant::RecessedCrt);
        // CrtWell bezel is ~11..13dp thick in retro mode; inset generously so rows/buttons NEVER clip the bezel!
        MuiRect contentRect = retro
            ? bodyRect.inset(ui.dp(compact ? 11.0f : 14.0f), ui.dp(compact ? 10.0f : 12.0f))
            : bodyRect.inset(ui.dp(compact ? 4.0f : 6.0f));

        switch (category) {
        case CheatCategory::Status:
            buildStatusTab(ui, contentRect, compact);
            break;
        case CheatCategory::Stats:
            buildStatsTab(ui, contentRect, compact);
            break;
        case CheatCategory::Skills:
            buildSkillsTab(ui, contentRect, compact);
            break;
        case CheatCategory::Perks:
            buildPerksTab(ui, contentRect, compact);
            break;
        case CheatCategory::RepSupply:
            buildRepSupplyTab(ui, contentRect, compact);
            break;
        case CheatCategory::Sustain:
            buildSustainTab(ui, contentRect, compact);
            break;
        case CheatCategory::Count:
            break;
        }
    }

} // namespace

void muiCheatsScreenRun()
{
    if (!settings.handheld.cheats_enabled) {
        return;
    }

    if (cheatControllerIsBlockedByModalOrMode()) {
        CheatWorldContext ctx = cheatControllerCaptureWorldContext();
        if (ctx.inventoryOrDialogBlocking) {
            muiNotify(muiText(1743, "Close dialog, barter, loot, or inventory before editing"), MuiNoticeKind::Warning);
        } else {
            muiNotify(muiText(1714, "Available in-game only"), MuiNoticeKind::Warning);
        }
        return;
    }

    cheatControllerCaptureSessionSnapshot();

    CheatsScreen screen;
    muiPush(&screen);
    screen.animated = true;

    while (!screen.finished) {
        sharedFpsLimiter.mark();

        int keyCode = inputGetInput();
        if (keyCode == KEY_ESCAPE || (gamepadIsActive() && gamepadUiJustPressed(GamepadButton::B))) {
            screen.back();
        } else if (keyCode != -1) {
            screen.key(keyCode);
        }

        if (_game_user_wants_to_quit != GAME_QUIT_REQUEST_NONE) {
            screen.finished = true;
        }

        devAutotestTick();
        renderPresent();

        // Execute queued commands strictly after renderPresent() returns.
        cheatControllerFlushPending();

        sharedFpsLimiter.throttle();
    }

    cheatControllerClearPending();
    muiRemove(&screen);
}

} // namespace fallout
