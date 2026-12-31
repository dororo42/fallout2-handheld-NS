#include "mui.h"
#include "mui_icons.h"
#include "mui_screens.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <string>

#include "art.h"
#include "combat.h"
#include "critter.h"
#include "dev_autotest.h"
#include "fps_limiter.h"
#include "game.h"
#include "game_sound.h"
#include "gamepad_input.h"
#include "hud_layout.h"
#include "input.h"
#include "item.h"
#include "kb.h"
#include "mui_draw.h"
#include "mui_focus.h"
#include "mui_skin.h"
#include "object.h"
#include "svga.h"
#include "touch_hud.h"

namespace fallout {

namespace {

    // Critical tendency tag message IDs (ce.msg 1353..1358) mapped by HitLocation.
    std::u32string critTendencyTag(HitLocation loc)
    {
        switch (loc) {
        case HIT_LOCATION_EYES:
            return muiDecodeGameText(muiText(1353, "High Crit / Blind"));
        case HIT_LOCATION_HEAD:
            return muiDecodeGameText(muiText(1354, "High Damage / Stun"));
        case HIT_LOCATION_LEFT_ARM:
        case HIT_LOCATION_RIGHT_ARM:
            return muiDecodeGameText(muiText(1355, "May Disarm"));
        case HIT_LOCATION_TORSO:
            return muiDecodeGameText(muiText(1356, "Steady Hit"));
        case HIT_LOCATION_LEFT_LEG:
        case HIT_LOCATION_RIGHT_LEG:
            return muiDecodeGameText(muiText(1357, "Knockdown / Slow"));
        case HIT_LOCATION_GROIN:
            return muiDecodeGameText(muiText(1358, "Instant Knockdown"));
        default:
            return std::u32string();
        }
    }

    // Coarse anatomical body-plan groups for species-accurate VATS reticle placement
    // and fallback Pip-Boy wireframes when a custom/mod critter lacks a *NA.FRM portrait.
    enum class CreatureForm {
        Humanoid,
        HulkingBiped,
        Brahmin,
        Quadruped,
        Arachnid,
        Robot,
        Plant,
        Aberration,
    };

    CreatureForm creatureFormForCritter(Object* critter)
    {
        if (critter == nullptr) {
            return CreatureForm::Humanoid;
        }
        switch (critterGetKillType(critter)) {
        case KILL_TYPE_SUPER_MUTANT:
        case KILL_TYPE_DEATH_CLAW:
        case KILL_TYPE_ALIEN:
        case KILL_TYPE_BIG_BAD_BOSS:
            return CreatureForm::HulkingBiped;
        case KILL_TYPE_BRAHMIN:
            return CreatureForm::Brahmin;
        case KILL_TYPE_DOG:
        case KILL_TYPE_RAT:
        case KILL_TYPE_GECKO:
            return CreatureForm::Quadruped;
        case KILL_TYPE_RADSCORPION:
        case KILL_TYPE_GIANT_ANT:
        case KILL_TYPE_MANTIS:
            return CreatureForm::Arachnid;
        case KILL_TYPE_ROBOT:
            return CreatureForm::Robot;
        case KILL_TYPE_PLANT:
            return CreatureForm::Plant;
        case KILL_TYPE_FLOATER:
        case KILL_TYPE_CENTAUR:
            return CreatureForm::Aberration;
        case KILL_TYPE_MAN:
        case KILL_TYPE_WOMAN:
        case KILL_TYPE_CHILD:
        case KILL_TYPE_GHOUL:
        default:
            return CreatureForm::Humanoid;
        }
    }

    // Normalized anatomical node anchor inside the center Pip-Boy CRT portrait box,
    // adapted per creature morphology so VATS lock-on reticles align with real anatomy.
    SDL_FPoint anatomicalAnchor(Object* critter, HitLocation loc, const MuiRect& box)
    {
        float nx = 0.50f;
        float ny = 0.42f;
        const CreatureForm form = creatureFormForCritter(critter);
        const KillType killType = critter != nullptr ? critterGetKillType(critter) : KILL_TYPE_MAN;

        switch (form) {
        case CreatureForm::Brahmin:
            switch (loc) {
            case HIT_LOCATION_HEAD: nx = 0.42f; ny = 0.30f; break;
            case HIT_LOCATION_EYES: nx = 0.38f; ny = 0.25f; break;
            case HIT_LOCATION_TORSO: nx = 0.52f; ny = 0.48f; break;
            case HIT_LOCATION_GROIN: nx = 0.52f; ny = 0.64f; break;
            case HIT_LOCATION_RIGHT_ARM: nx = 0.32f; ny = 0.68f; break;
            case HIT_LOCATION_LEFT_ARM: nx = 0.68f; ny = 0.68f; break;
            case HIT_LOCATION_RIGHT_LEG: nx = 0.36f; ny = 0.80f; break;
            case HIT_LOCATION_LEFT_LEG: nx = 0.66f; ny = 0.80f; break;
            default: break;
            }
            break;
        case CreatureForm::Arachnid:
            switch (loc) {
            case HIT_LOCATION_HEAD: nx = 0.50f; ny = 0.34f; break;
            case HIT_LOCATION_EYES: nx = 0.50f; ny = 0.29f; break;
            case HIT_LOCATION_TORSO: nx = 0.50f; ny = 0.50f; break;
            case HIT_LOCATION_GROIN: nx = 0.50f; ny = (killType == KILL_TYPE_RADSCORPION) ? 0.19f : 0.70f; break;
            case HIT_LOCATION_RIGHT_ARM: nx = 0.24f; ny = 0.40f; break;
            case HIT_LOCATION_LEFT_ARM: nx = 0.76f; ny = 0.40f; break;
            case HIT_LOCATION_RIGHT_LEG: nx = 0.28f; ny = 0.68f; break;
            case HIT_LOCATION_LEFT_LEG: nx = 0.72f; ny = 0.68f; break;
            default: break;
            }
            break;
        case CreatureForm::Quadruped:
            switch (loc) {
            case HIT_LOCATION_HEAD: nx = 0.50f; ny = 0.26f; break;
            case HIT_LOCATION_EYES: nx = 0.50f; ny = 0.21f; break;
            case HIT_LOCATION_TORSO: nx = 0.50f; ny = 0.48f; break;
            case HIT_LOCATION_GROIN: nx = 0.50f; ny = 0.65f; break;
            case HIT_LOCATION_RIGHT_ARM: nx = 0.28f; ny = 0.48f; break;
            case HIT_LOCATION_LEFT_ARM: nx = 0.72f; ny = 0.48f; break;
            case HIT_LOCATION_RIGHT_LEG: nx = 0.34f; ny = 0.76f; break;
            case HIT_LOCATION_LEFT_LEG: nx = 0.66f; ny = 0.76f; break;
            default: break;
            }
            break;
        case CreatureForm::Robot:
            switch (loc) {
            case HIT_LOCATION_HEAD: nx = 0.50f; ny = 0.20f; break;
            case HIT_LOCATION_EYES: nx = 0.50f; ny = 0.16f; break;
            case HIT_LOCATION_TORSO: nx = 0.50f; ny = 0.44f; break;
            case HIT_LOCATION_GROIN: nx = 0.50f; ny = 0.60f; break;
            case HIT_LOCATION_RIGHT_ARM: nx = 0.22f; ny = 0.42f; break;
            case HIT_LOCATION_LEFT_ARM: nx = 0.78f; ny = 0.42f; break;
            case HIT_LOCATION_RIGHT_LEG: nx = 0.37f; ny = 0.76f; break;
            case HIT_LOCATION_LEFT_LEG: nx = 0.63f; ny = 0.76f; break;
            default: break;
            }
            break;
        case CreatureForm::Plant:
            switch (loc) {
            case HIT_LOCATION_HEAD: nx = 0.50f; ny = 0.24f; break;
            case HIT_LOCATION_EYES: nx = 0.50f; ny = 0.19f; break;
            case HIT_LOCATION_TORSO: nx = 0.50f; ny = 0.50f; break;
            case HIT_LOCATION_GROIN: nx = 0.50f; ny = 0.68f; break;
            case HIT_LOCATION_RIGHT_ARM: nx = 0.22f; ny = 0.44f; break;
            case HIT_LOCATION_LEFT_ARM: nx = 0.78f; ny = 0.44f; break;
            case HIT_LOCATION_RIGHT_LEG: nx = 0.36f; ny = 0.80f; break;
            case HIT_LOCATION_LEFT_LEG: nx = 0.64f; ny = 0.80f; break;
            default: break;
            }
            break;
        case CreatureForm::Aberration:
            switch (loc) {
            case HIT_LOCATION_HEAD: nx = 0.50f; ny = 0.24f; break;
            case HIT_LOCATION_EYES: nx = 0.50f; ny = 0.19f; break;
            case HIT_LOCATION_TORSO: nx = 0.50f; ny = 0.44f; break;
            case HIT_LOCATION_GROIN: nx = 0.50f; ny = 0.62f; break;
            case HIT_LOCATION_RIGHT_ARM: nx = 0.23f; ny = 0.48f; break;
            case HIT_LOCATION_LEFT_ARM: nx = 0.77f; ny = 0.48f; break;
            case HIT_LOCATION_RIGHT_LEG: nx = 0.36f; ny = 0.77f; break;
            case HIT_LOCATION_LEFT_LEG: nx = 0.64f; ny = 0.77f; break;
            default: break;
            }
            break;
        case CreatureForm::HulkingBiped:
            switch (loc) {
            case HIT_LOCATION_HEAD: nx = 0.50f; ny = 0.17f; break;
            case HIT_LOCATION_EYES: nx = 0.50f; ny = 0.13f; break;
            case HIT_LOCATION_TORSO: nx = 0.50f; ny = 0.40f; break;
            case HIT_LOCATION_GROIN: nx = 0.50f; ny = 0.58f; break;
            case HIT_LOCATION_RIGHT_ARM: nx = 0.21f; ny = 0.40f; break;
            case HIT_LOCATION_LEFT_ARM: nx = 0.79f; ny = 0.40f; break;
            case HIT_LOCATION_RIGHT_LEG: nx = 0.36f; ny = 0.79f; break;
            case HIT_LOCATION_LEFT_LEG: nx = 0.64f; ny = 0.79f; break;
            default: break;
            }
            break;
        case CreatureForm::Humanoid:
        default:
            switch (loc) {
            case HIT_LOCATION_HEAD: nx = 0.50f; ny = 0.16f; break;
            case HIT_LOCATION_EYES: nx = 0.50f; ny = 0.12f; break;
            case HIT_LOCATION_TORSO: nx = 0.50f; ny = 0.39f; break;
            case HIT_LOCATION_GROIN: nx = 0.50f; ny = 0.56f; break;
            case HIT_LOCATION_RIGHT_ARM: nx = 0.25f; ny = 0.38f; break;
            case HIT_LOCATION_LEFT_ARM: nx = 0.75f; ny = 0.38f; break;
            case HIT_LOCATION_RIGHT_LEG: nx = 0.38f; ny = 0.77f; break;
            case HIT_LOCATION_LEFT_LEG: nx = 0.62f; ny = 0.77f; break;
            default: break;
            }
            break;
        }
        return { box.x + box.w * nx, box.y + box.h * ny };
    }

    // Subtle non-intrusive Pip-Boy CRT corner calibration marks around the portrait.
    void drawCrtCalibrationOverlay(const MuiRect& box, float dp)
    {
        MuiColor tickCol = kSkinCrtGreenDim.withAlpha(125);
        float t = std::max(1.0f, 1.0f * dp);
        float arm = std::clamp(std::min(box.w, box.h) * 0.085f, 6.0f * dp, 14.0f * dp);
        float pad = 3.0f * dp;
        float x0 = box.x + pad;
        float x1 = box.right() - pad;
        float y0 = box.y + pad;
        float y1 = box.bottom() - pad;

        muiDrawLine(x0, y0, x0 + arm, y0, t, tickCol);
        muiDrawLine(x0, y0, x0, y0 + arm, t, tickCol);
        muiDrawLine(x1 - arm, y0, x1, y0, t, tickCol);
        muiDrawLine(x1, y0, x1, y0 + arm, t, tickCol);
        muiDrawLine(x0, y1 - arm, x0, y1, t, tickCol);
        muiDrawLine(x0, y1, x0 + arm, y1, t, tickCol);
        muiDrawLine(x1, y1 - arm, x1, y1, t, tickCol);
        muiDrawLine(x1 - arm, y1, x1, y1, t, tickCol);
    }

    // Draws a species-accurate Pip-Boy phosphor green-line fallback silhouette ONLY when
    // neither the critter's *NA.FRM called-shot portrait nor its standing sprite is available.
    void drawFallbackCreatureWireframe(Object* critter, const MuiRect& box, float dp)
    {
        auto pt = [&box](float nx, float ny) -> SDL_FPoint {
            return { box.x + box.w * nx, box.y + box.h * ny };
        };

        MuiColor wire = kSkinCrtGreen.withAlpha(190);
        MuiColor glow = kSkinCrtGreen.withAlpha(55);
        float thick = std::max(1.2f, 1.4f * dp);
        float glowThick = thick * 2.4f;

        auto strokePoly = [&](const std::vector<SDL_FPoint>& pts, bool closed) {
            muiDrawPolyline(pts, glowThick, glow, closed);
            muiDrawPolyline(pts, thick, wire, closed);
        };

        // Subtle tactical CRT grid ticks.
        MuiColor gridCol = kSkinCrtGreenDim.withAlpha(90);
        muiDrawLine(box.x + box.w * 0.12f, box.centerY(), box.right() - box.w * 0.12f, box.centerY(), std::max(1.0f, 0.8f * dp), gridCol);
        muiDrawLine(box.centerX(), box.y + box.h * 0.06f, box.centerX(), box.bottom() - box.h * 0.08f, std::max(1.0f, 0.8f * dp), gridCol);

        const CreatureForm form = creatureFormForCritter(critter);
        const KillType killType = critter != nullptr ? critterGetKillType(critter) : KILL_TYPE_MAN;
        float unitR = std::min(box.w, box.h);

        switch (form) {
        case CreatureForm::Brahmin: {
            // Twin horned bovine heads + broad barrel body + 4 sturdy legs.
            SDL_FPoint h1 = pt(0.32f, 0.28f);
            SDL_FPoint h2 = pt(0.54f, 0.26f);
            muiStrokeCircle(h1.x, h1.y, unitR * 0.075f, thick, wire);
            muiStrokeCircle(h2.x, h2.y, unitR * 0.075f, thick, wire);
            strokePoly({ pt(0.22f, 0.20f), pt(0.27f, 0.24f) }, false);
            strokePoly({ pt(0.64f, 0.18f), pt(0.59f, 0.22f) }, false);
            strokePoly({ pt(0.28f, 0.36f), pt(0.76f, 0.36f), pt(0.82f, 0.56f), pt(0.72f, 0.66f), pt(0.30f, 0.66f), pt(0.22f, 0.52f) }, true);
            strokePoly({ pt(0.32f, 0.66f), pt(0.30f, 0.86f) }, false);
            strokePoly({ pt(0.42f, 0.66f), pt(0.40f, 0.86f) }, false);
            strokePoly({ pt(0.62f, 0.66f), pt(0.64f, 0.86f) }, false);
            strokePoly({ pt(0.72f, 0.66f), pt(0.75f, 0.86f) }, false);
            break;
        }
        case CreatureForm::Arachnid: {
            // Segmented carapace, front pincers/mandibles, 6 legs, arched tail for Radscorpion.
            strokePoly({ pt(0.40f, 0.36f), pt(0.60f, 0.36f), pt(0.68f, 0.52f), pt(0.58f, 0.68f), pt(0.42f, 0.68f), pt(0.32f, 0.52f) }, true);
            // Front pincers
            strokePoly({ pt(0.40f, 0.38f), pt(0.24f, 0.34f), pt(0.20f, 0.24f), pt(0.28f, 0.28f) }, false);
            strokePoly({ pt(0.60f, 0.38f), pt(0.76f, 0.34f), pt(0.80f, 0.24f), pt(0.72f, 0.28f) }, false);
            // 3 pairs of legs
            for (float ly : { 0.46f, 0.56f, 0.65f }) {
                strokePoly({ pt(0.34f, ly), pt(0.20f, ly + 0.04f), pt(0.16f, ly + 0.14f) }, false);
                strokePoly({ pt(0.66f, ly), pt(0.80f, ly + 0.04f), pt(0.84f, ly + 0.14f) }, false);
            }
            if (killType == KILL_TYPE_RADSCORPION) {
                strokePoly({ pt(0.50f, 0.36f), pt(0.50f, 0.24f), pt(0.58f, 0.16f), pt(0.48f, 0.14f) }, false);
            }
            break;
        }
        case CreatureForm::Quadruped: {
            // Low agile predator/rodent/gecko silhouette with snout, arched spine, 4 legs & tail.
            SDL_FPoint head = pt(0.50f, 0.24f);
            muiStrokeCircle(head.x, head.y, unitR * 0.085f, thick, wire);
            strokePoly({ pt(0.42f, 0.32f), pt(0.58f, 0.32f), pt(0.66f, 0.50f), pt(0.60f, 0.66f), pt(0.40f, 0.66f), pt(0.34f, 0.50f) }, true);
            strokePoly({ pt(0.36f, 0.40f), pt(0.24f, 0.50f), pt(0.22f, 0.64f) }, false);
            strokePoly({ pt(0.64f, 0.40f), pt(0.76f, 0.50f), pt(0.78f, 0.64f) }, false);
            strokePoly({ pt(0.42f, 0.66f), pt(0.34f, 0.78f), pt(0.32f, 0.88f) }, false);
            strokePoly({ pt(0.58f, 0.66f), pt(0.66f, 0.78f), pt(0.68f, 0.88f) }, false);
            strokePoly({ pt(0.50f, 0.66f), pt(0.54f, 0.80f), pt(0.64f, 0.86f) }, false);
            break;
        }
        case CreatureForm::Robot: {
            // Domed optical sensor + armored rectangular chassis + manipulator arms + treads/thruster.
            SDL_FPoint dome = pt(0.50f, 0.19f);
            muiStrokeCircle(dome.x, dome.y, unitR * 0.085f, thick, wire);
            muiFillCircle(dome.x, dome.y, unitR * 0.028f, kSkinCrtGreenBright);
            strokePoly({ pt(0.34f, 0.28f), pt(0.66f, 0.28f), pt(0.66f, 0.60f), pt(0.34f, 0.60f) }, true);
            strokePoly({ pt(0.34f, 0.34f), pt(0.20f, 0.38f), pt(0.18f, 0.54f) }, false);
            strokePoly({ pt(0.66f, 0.34f), pt(0.80f, 0.38f), pt(0.82f, 0.54f) }, false);
            strokePoly({ pt(0.34f, 0.64f), pt(0.66f, 0.64f), pt(0.72f, 0.84f), pt(0.28f, 0.84f) }, true);
            break;
        }
        case CreatureForm::Plant: {
            // Spore plant: open Venus-flytrap maw, curved stalk, leafy fronds, and roots.
            SDL_FPoint maw = pt(0.50f, 0.24f);
            muiStrokeCircle(maw.x, maw.y, unitR * 0.11f, thick, wire);
            strokePoly({ pt(0.50f, 0.35f), pt(0.46f, 0.56f), pt(0.50f, 0.76f) }, false);
            strokePoly({ pt(0.48f, 0.46f), pt(0.26f, 0.38f), pt(0.18f, 0.50f) }, false);
            strokePoly({ pt(0.48f, 0.46f), pt(0.74f, 0.38f), pt(0.82f, 0.50f) }, false);
            strokePoly({ pt(0.50f, 0.76f), pt(0.30f, 0.86f) }, false);
            strokePoly({ pt(0.50f, 0.76f), pt(0.50f, 0.89f) }, false);
            strokePoly({ pt(0.50f, 0.76f), pt(0.70f, 0.86f) }, false);
            break;
        }
        case CreatureForm::Aberration: {
            // Bulbous hovering/mutated torso with sprawling tendrils.
            SDL_FPoint body = pt(0.50f, 0.34f);
            muiStrokeCircle(body.x, body.y, unitR * 0.17f, thick, wire);
            strokePoly({ pt(0.38f, 0.48f), pt(0.24f, 0.64f), pt(0.22f, 0.82f) }, false);
            strokePoly({ pt(0.46f, 0.52f), pt(0.42f, 0.70f), pt(0.38f, 0.86f) }, false);
            strokePoly({ pt(0.54f, 0.52f), pt(0.58f, 0.70f), pt(0.62f, 0.86f) }, false);
            strokePoly({ pt(0.62f, 0.48f), pt(0.76f, 0.64f), pt(0.78f, 0.82f) }, false);
            break;
        }
        case CreatureForm::HulkingBiped: {
            // Broad hunched powerhouse (Super Mutant / Deathclaw / Horrigan).
            SDL_FPoint headCenter = pt(0.50f, 0.16f);
            float headR = unitR * 0.082f;
            muiStrokeCircle(headCenter.x, headCenter.y, headR, glowThick, glow);
            muiStrokeCircle(headCenter.x, headCenter.y, headR, thick, wire);
            strokePoly({ pt(0.38f, 0.23f), pt(0.62f, 0.23f), pt(0.74f, 0.32f), pt(0.66f, 0.56f), pt(0.50f, 0.60f), pt(0.34f, 0.56f), pt(0.26f, 0.32f) }, true);
            strokePoly({ pt(0.26f, 0.32f), pt(0.16f, 0.44f), pt(0.18f, 0.62f) }, false);
            strokePoly({ pt(0.74f, 0.32f), pt(0.84f, 0.44f), pt(0.82f, 0.62f) }, false);
            strokePoly({ pt(0.40f, 0.58f), pt(0.35f, 0.74f), pt(0.32f, 0.90f) }, false);
            strokePoly({ pt(0.60f, 0.58f), pt(0.65f, 0.74f), pt(0.68f, 0.90f) }, false);
            break;
        }
        case CreatureForm::Humanoid:
        default: {
            SDL_FPoint headCenter = pt(0.50f, 0.15f);
            float headR = unitR * 0.085f;
            muiStrokeCircle(headCenter.x, headCenter.y, headR, glowThick, glow);
            muiStrokeCircle(headCenter.x, headCenter.y, headR, thick, wire);
            muiDrawLine(headCenter.x - headR * 0.55f, headCenter.y - headR * 0.2f, headCenter.x + headR * 0.55f, headCenter.y - headR * 0.2f, thick, kSkinCrtGreenBright.withAlpha(200));
            strokePoly({
                           pt(0.46f, 0.23f),
                           pt(0.54f, 0.23f),
                           pt(0.66f, 0.29f),
                           pt(0.61f, 0.52f),
                           pt(0.50f, 0.58f),
                           pt(0.39f, 0.52f),
                           pt(0.34f, 0.29f),
                       },
                true);
            strokePoly({ pt(0.34f, 0.29f), pt(0.24f, 0.37f), pt(0.20f, 0.53f) }, false);
            strokePoly({ pt(0.66f, 0.29f), pt(0.76f, 0.37f), pt(0.80f, 0.53f) }, false);
            strokePoly({ pt(0.42f, 0.54f), pt(0.38f, 0.72f), pt(0.35f, 0.89f) }, false);
            strokePoly({ pt(0.58f, 0.54f), pt(0.62f, 0.72f), pt(0.65f, 0.89f) }, false);
            break;
        }
        }
    }

    // Interface 6: Pip-Boy green-line anatomical target + 8 industrial nameplate cards.
    class CalledShotScreen : public MuiScreen {
    public:
        Object* critter = nullptr;
        HitMode hitMode = HIT_MODE_RIGHT_WEAPON_PRIMARY;
        CalledShotTarget targets[kCalledShotTargetCount];
        int chosen = -1;
        bool cancelled = false;
        int lastActiveIndex = 0;

        CalledShotScreen()
        {
            modal = true;
        }

        void build(MuiContext& ui) override;
        void back() override { cancelled = true; }

    private:
        MuiRect freeArea(MuiContext& ui);
        MuiRect buildTargetCard(MuiContext& ui, int index, const MuiRect& rect, bool rightColumn, bool* outActive);
    };

    CalledShotScreen gCalledShotScreen;

    MuiRect CalledShotScreen::freeArea(MuiContext& ui)
    {
        MuiRect safe = ui.safeRect().inset(ui.dp(8.0f));
        float gap = ui.dp(10.0f);
        float left = safe.x;
        float top = safe.y;
        float right = safe.right();

        MuiRect rect;
        for (HudElementId id : { HudElementId::Skills, HudElementId::Highlight, HudElementId::Sneak, HudElementId::Log, HudElementId::RadialSystem, HudElementId::RadialTactical }) {
            if (touchHudGetElementRect(id, &rect) && rect.w > 0.0f) {
                left = std::max(left, rect.right() + gap);
            }
        }

        for (HudElementId id : { HudElementId::Menu, HudElementId::QuickSave, HudElementId::StatusCapsule, HudElementId::Inventory, HudElementId::Map }) {
            if (touchHudGetElementRect(id, &rect) && rect.w > 0.0f) {
                top = std::max(top, rect.bottom() + gap);
            }
        }

        for (HudElementId id : { HudElementId::EndTurn, HudElementId::EndCombat, HudElementId::Status, HudElementId::Modes, HudElementId::HandLeft }) {
            if (touchHudGetElementRect(id, &rect) && rect.w > 0.0f) {
                right = std::min(right, rect.x - gap);
            }
        }

        if (right - left < ui.dp(420.0f) || safe.bottom() - top < ui.dp(200.0f)) {
            return safe;
        }

        return { left, top, right - left, safe.bottom() - top };
    }

    MuiRect CalledShotScreen::buildTargetCard(MuiContext& ui, int index, const MuiRect& rect, bool rightColumn, bool* outActive)
    {
        const CalledShotTarget& target = targets[index];
        const float dp = ui.pixelsPerDp;
        const std::string widgetId = "calledshot." + std::to_string(index);

        bool pressed = false;
        if (ui.touchable(widgetId, rect, &pressed)) {
            muiSkinPlayButtonSound(true);
            chosen = index;
        }

        bool focused = muiFocusIsFocused(widgetId);
        if (outActive != nullptr) {
            *outActive = pressed || focused;
        }

        // Industrial cold-rolled steel nameplate card.
        muiSkinDrawMetalPanel(rect, dp, false, false);
        if (pressed || focused) {
            muiFillRect(rect.inset(ui.dp(2.0f)), kSkinFocusGold.withAlpha(pressed ? 42 : 24));
            muiStrokeRoundRect(rect.inset(ui.dp(1.0f)), ui.dp(2.0f), ui.dp(1.4f), pressed ? kSkinAmber : kSkinFocusGold);
        }

        // Outer side: recessed 7-segment LED hit-chance readout + '%' unit.
        float pad = ui.dp(7.0f);
        float ledBoxW = std::clamp(rect.w * 0.34f, ui.dp(46.0f), ui.dp(68.0f));
        float ledBoxH = std::max(rect.h - pad * 2.0f, ui.dp(24.0f));
        MuiRect ledBox = rightColumn
            ? MuiRect { rect.right() - pad - ledBoxW, rect.y + pad, ledBoxW, ledBoxH }
            : MuiRect { rect.x + pad, rect.y + pad, ledBoxW, ledBoxH };

        bool lowChance = target.chance < 30;
        std::string chanceDigits = target.chance >= 0 ? std::to_string(target.chance) : "--";
        float pctW = ui.dp(11.0f);
        MuiRect digitsRect = { ledBox.x, ledBox.y, std::max(ledBox.w - pctW, ui.dp(24.0f)), ledBox.h };
        muiSkinDrawLedNumber(digitsRect, dp, chanceDigits, lowChance);

        MuiRect pctRect = { digitsRect.right(), ledBox.y, pctW, ledBox.h };
        muiFillRect(pctRect, kSkinCrtShadow);
        muiDrawTextAligned(U"%", pctRect, ui.dp(10.5f), lowChance ? kSkinLedRed : kSkinCrtGreen, MuiAlign::Center, MuiAlign::Center);

        // Inner side: body part title + critical tendency tag (1353..1358).
        MuiRect textArea = rightColumn
            ? MuiRect { rect.x + pad, rect.y + ui.dp(4.0f), std::max(ledBox.x - rect.x - pad * 1.8f, ui.dp(40.0f)), rect.h - ui.dp(8.0f) }
            : MuiRect { ledBox.right() + pad * 0.8f, rect.y + ui.dp(4.0f), std::max(rect.right() - ledBox.right() - pad * 1.8f, ui.dp(40.0f)), rect.h - ui.dp(8.0f) };

        float topH = textArea.h * 0.56f;
        MuiRect nameRect = { textArea.x, textArea.y, textArea.w, topH };
        MuiRect tagRect = { textArea.x, nameRect.bottom(), textArea.w, textArea.h - topH };

        MuiAlign align = rightColumn ? MuiAlign::Start : MuiAlign::End;
        std::u32string partName = target.name != nullptr ? muiDecodeGameText(target.name) : std::u32string();
        float nameSize = muiFitTextSize(partName, nameRect.w, ui.dp(14.5f), ui.dp(10.0f));
        MuiColor nameColor = (focused || pressed) ? kSkinAmber : muiRgb(0xEEF2DF);
        muiDrawTextAligned(partName, nameRect, nameSize, nameColor, align, MuiAlign::Center);

        std::u32string critTag = critTendencyTag(target.location);
        float tagSize = muiFitTextSize(critTag, tagRect.w, ui.dp(10.5f), ui.dp(8.0f));
        MuiColor tagColor = lowChance ? muiRgb(0xE0897D) : kSkinCrtGreenBright.withAlpha(220);
        muiDrawTextAligned(critTag, tagRect, tagSize, tagColor, align, MuiAlign::Center);

        if (focused) {
            muiSkinDrawFocusBrackets(rect, dp, ui.now);
        }

        return rect;
    }

    void CalledShotScreen::build(MuiContext& ui)
    {
        if (ui.interactive() && muiFocusPollUiButton(MuiFocusAction::Back)) {
            cancelled = true;
            return;
        }

        const float dp = ui.pixelsPerDp;
        MuiRect area = freeArea(ui);

        float width = std::min(area.w, ui.dp(620.0f));
        float height = std::min(area.h, ui.dp(344.0f));
        MuiRect panel = { area.centerX() - width * 0.5f, area.centerY() - height * 0.5f, width, height };

        if (ui.tappedOutside(panel)) {
            cancelled = true;
            return;
        }

        std::u32string targetName = critter != nullptr ? muiDecodeGameText(objectGetName(critter)) : std::u32string();
        muiSkinDrawMetalPanel(panel, dp, true, true, targetName);
        ui.region(panel);

        // Top-right red dome Cancel button ("calledshot.cancel").
        float closeSize = ui.dp(24.0f);
        MuiRect closeRect = { panel.right() - closeSize - ui.dp(18.0f), panel.y + ui.dp(6.0f), closeSize, closeSize };
        bool closePressed = false;
        if (ui.touchable("calledshot.cancel", closeRect, &closePressed)) {
            muiSkinPlayButtonSound(false);
            cancelled = true;
            return;
        }
        muiSkinDrawRedButton(closeRect, dp, U"X", ui.dp(10.5f), closePressed, false, muiFocusIsFocused("calledshot.cancel"));

        // Body layout: Left 4 industrial cards | Center CRT green wireframe | Right 4 industrial cards.
        // Riveted ChassisPanel border is ~17.5dp thick; inset cleanly so cards never touch the steel frame.
        float headerH = ui.dp(32.0f);
        float sidePad = ui.dp(19.0f);
        float bottomPad = ui.dp(19.0f);
        MuiRect body = {
            panel.x + sidePad,
            panel.y + headerH + ui.dp(4.0f),
            panel.w - sidePad * 2.0f,
            panel.bottom() - panel.y - headerH - ui.dp(4.0f) - bottomPad,
        };

        float colGap = ui.dp(10.0f);
        // std::clamp requires lo <= hi (UB otherwise): guarantee ordered bounds on short panels.
        float bodyH = std::max(0.0f, body.h);
        float minCrtW = ui.dp(80.0f);
        float maxCrtW = std::max(minCrtW, bodyH * 185.0f / 235.0f);
        float crtWidth = std::clamp(body.w * 0.29f, minCrtW, maxCrtW);
        crtWidth = std::min(crtWidth, std::max(0.0f, body.w - colGap * 2.0f));
        float columnWidth = std::max(0.0f, (body.w - crtWidth - colGap * 2.0f) * 0.5f);

        MuiRect leftCol = { body.x, body.y, columnWidth, bodyH };
        MuiRect crtPanel = { leftCol.right() + colGap, body.y, crtWidth, bodyH };
        MuiRect rightCol = { crtPanel.right() + colGap, body.y, columnWidth, bodyH };

        // Draw center recessed CRT panel with the target creature's authentic Fallout 2
        // called-shot anatomy diagram (*NA.FRM) — never overlaid with a hardcoded humanoid!
        muiSkinDrawCrtPanel(crtPanel, dp, true);
        MuiRect crtInner = muiSkinIsRetroTheme()
            ? crtPanel.inset(ui.dp(11.0f), ui.dp(10.0f))
            : crtPanel.inset(ui.dp(5.0f));
        float footerH = ui.dp(20.0f);
        MuiRect artBox = { crtInner.x, crtInner.y, crtInner.w, std::max(crtInner.h - footerH - ui.dp(2.0f), ui.dp(40.0f)) };
        MuiRect fittedArt = artBox;

        bool drewCreatureArt = false;
        int artW = 0;
        int artH = 0;
        if (critter != nullptr) {
            const FrmId frmId(critter, ANIM_CALLED_SHOT_PIC, WeaponAnimation::None, ROTATION_NE);
            SDL_Texture* texture = muiArtTexture(frmId, 0, &artW, &artH);
            if (texture != nullptr && artW > 0 && artH > 0) {
                fittedArt = muiFitRect(artBox, static_cast<float>(artW), static_cast<float>(artH));
                muiDrawTexture(texture, fittedArt, { 255, 255, 255, 255 });
                drewCreatureArt = true;
            } else {
                // Fallback for custom/mod critters without a dedicated *NA.FRM:
                // render their actual standing sprite in warm phosphor CRT tint.
                const FrmId standFrm(critter, ANIM_STAND, WeaponAnimation::None, ROTATION_SE);
                SDL_Texture* standTex = muiArtTexture(standFrm, 0, &artW, &artH, ROTATION_SE);
                if (standTex != nullptr && artW > 0 && artH > 0) {
                    fittedArt = muiFitRect(artBox.inset(ui.dp(6.0f)), static_cast<float>(artW), static_cast<float>(artH));
                    muiDrawTexture(standTex, fittedArt, { 195, 255, 195, 240 });
                    drewCreatureArt = true;
                }
            }
        }
        if (drewCreatureArt) {
            drawCrtCalibrationOverlay(artBox, dp);
        } else {
            drawFallbackCreatureWireframe(critter, artBox, dp);
        }

        // Build the 8 cards (4 left, 4 right) and track which location is focused/active.
        float rowGap = ui.dp(6.0f);
        float rowHeight = std::max(ui.dp(8.0f), std::min((bodyH - rowGap * 3.0f) / 4.0f, ui.dp(64.0f)));
        float topY = body.y + (body.h - rowHeight * 4.0f - rowGap * 3.0f) * 0.5f;

        std::array<MuiRect, kCalledShotTargetCount> cardRects;
        int activeIndex = -1;
        for (int row = 0; row < 4; row++) {
            float y = topY + static_cast<float>(row) * (rowHeight + rowGap);
            bool activeLeft = false;
            bool activeRight = false;
            cardRects[row] = buildTargetCard(ui, row, { leftCol.x, y, leftCol.w, rowHeight }, false, &activeLeft);
            cardRects[row + 4] = buildTargetCard(ui, row + 4, { rightCol.x, y, rightCol.w, rowHeight }, true, &activeRight);
            if (activeLeft) {
                activeIndex = row;
            } else if (activeRight) {
                activeIndex = row + 4;
            }
        }

        if (activeIndex != -1) {
            lastActiveIndex = activeIndex;
        } else {
            activeIndex = std::clamp(lastActiveIndex, 0, kCalledShotTargetCount - 1);
        }

        // Draw target lock-on reticle on the species-accurate anatomical node + leader line to active card.
        SDL_FPoint node = anatomicalAnchor(critter, targets[activeIndex].location, fittedArt);
        bool onRight = activeIndex >= 4;
        SDL_FPoint edgeAnchor = {
            onRight ? cardRects[activeIndex].x : cardRects[activeIndex].right(),
            cardRects[activeIndex].centerY(),
        };
        muiDrawLine(node.x, node.y, edgeAnchor.x, edgeAnchor.y, std::max(1.2f, 1.3f * dp), kSkinFocusGold.withAlpha(185));

        float retR = ui.dp(10.0f);
        muiStrokeCircle(node.x, node.y, retR, std::max(1.5f, 1.6f * dp), kSkinFocusGold);
        muiFillCircle(node.x, node.y, ui.dp(2.5f), kSkinCrtGreenBright);
        muiDrawLine(node.x - retR - ui.dp(4.0f), node.y, node.x - retR * 0.45f, node.y, std::max(1.2f, 1.4f * dp), kSkinFocusGold);
        muiDrawLine(node.x + retR * 0.45f, node.y, node.x + retR + ui.dp(4.0f), node.y, std::max(1.2f, 1.4f * dp), kSkinFocusGold);
        muiDrawLine(node.x, node.y - retR - ui.dp(4.0f), node.x, node.y - retR * 0.45f, std::max(1.2f, 1.4f * dp), kSkinFocusGold);
        muiDrawLine(node.x, node.y + retR * 0.45f, node.x, node.y + retR + ui.dp(4.0f), std::max(1.2f, 1.4f * dp), kSkinFocusGold);

        // Bottom CRT AP Cost readout (1363).
        if (gDude != nullptr) {
            int apCost = weaponGetActionPointCost(gDude, hitMode, true);
            char apBuf[48];
            std::snprintf(apBuf, sizeof(apBuf), muiText(1363, "AP Cost: %d"), apCost);
            std::u32string apText = muiDecodeGameText(apBuf);
            MuiRect footer = { crtInner.x, crtInner.bottom() - footerH, crtInner.w, footerH };
            muiFillRect(footer, kSkinCrtShadow.withAlpha(180));
            muiDrawTextAligned(apText, footer, muiFitTextSize(apText, footer.w - ui.dp(6.0f), ui.dp(11.5f), ui.dp(8.5f)), kSkinCrtGreenBright, MuiAlign::Center, MuiAlign::Center);
        }
    }

} // namespace

int muiSelectCalledShot(Object* critter, int hitMode, HitLocation* location)
{
    CalledShotScreen& screen = gCalledShotScreen;
    screen.critter = critter;
    screen.hitMode = static_cast<HitMode>(hitMode);
    screen.chosen = -1;
    screen.cancelled = false;
    screen.lastActiveIndex = 0;
    calledShotGetTargets(critter, static_cast<HitMode>(hitMode), screen.targets);
    muiPush(&screen);

    while (screen.chosen == -1 && !screen.cancelled) {
        sharedFpsLimiter.mark();

        int keyCode = inputGetInput();
        if (keyCode == KEY_ESCAPE) {
            screen.back();
        }

        devAutotestTick();

        if (_game_user_wants_to_quit != GAME_QUIT_REQUEST_NONE) {
            screen.cancelled = true;
        }

        renderPresent();
        sharedFpsLimiter.throttle();
    }

    muiRemove(&screen);

    if (screen.chosen == -1) {
        return -1;
    }

    *location = screen.targets[screen.chosen].location;
    return 0;
}

} // namespace fallout
