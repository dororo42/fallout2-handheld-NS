#ifndef FALLOUT_MUI_RETRO_ATLAS_H_
#define FALLOUT_MUI_RETRO_ATLAS_H_

#include <SDL.h>

#include "mui_draw.h"
#include "mui_retro_atlas_data.h"

namespace fallout {

// One source/destination sub-rectangle emitted by 9-slice or tiled layout.
struct RetroNineSlicePatch {
    SDL_Rect src;
    MuiRect dst;
};

// Pure-math 9-slice decomposition (also unit-tested without SDL renderer).
// Returns the number of valid non-empty patches written to [out] (0..9).
int muiRetroBuildNineSlicePatches(
    const RetroSpriteMetrics& metrics,
    const MuiRect& dst,
    float dpScale,
    float borderScale,
    RetroNineSlicePatch out[9]);

// Pure-math tiled-region emitter: tiles [src] across [dst] at native tile size
// (src.w * tileScale, src.h * tileScale) without stretching, cropping partial
// edge tiles cleanly. Returns number of emitted quads written to [out] (up to maxOut).
int muiRetroBuildTiledQuads(
    const SDL_Rect& src,
    const MuiRect& dst,
    float tileScale,
    RetroNineSlicePatch* out,
    int maxOut);

// Returns the baked sprite metrics for [id].
const RetroSpriteMetrics& muiRetroSpriteMetrics(RetroSpriteId id);
const RetroIconCell& muiRetroPipboyIconCell(PipboyIconId id);
const RetroIconCell& muiRetroUiIconCell(RetroUiIconId id);

// Returns true when `art\ui_retro\retro_atlas.png` is decoded and ready for GPU rendering.
bool muiRetroAtlasAvailable();

// Draws a single sprite stretched to [dst]. Returns false if the atlas is unavailable.
bool muiRetroDrawSprite(RetroSpriteId id, const MuiRect& dst, MuiColor tint = { 255, 255, 255, 255 });

// Draws a single sprite preserving its native aspect ratio, centered inside [bounds].
bool muiRetroDrawSpriteAspect(RetroSpriteId id, const MuiRect& bounds, MuiColor tint = { 255, 255, 255, 255 });

// Draws a 9-slice sprite from the heavy-rust Pip-Boy atlas.
// For metallic chassis/plate sprites, border strips and interior centers tile
// at 1:1 physical grain resolution (using SeamlessMetalTile for ChassisPanel)
// so wide/tall panels never stretch or smear rust texture.
bool muiRetroDrawNineSlice(
    RetroSpriteId id,
    const MuiRect& dst,
    float dpScale,
    float borderScale = 1.0f,
    MuiColor tint = { 255, 255, 255, 255 });

// Draws a green-phosphor Pip-Boy 2000 Vault Boy cartoon line-art icon from `pipboy_icons.png`.
bool muiRetroDrawPipboyIcon(PipboyIconId id, const MuiRect& bounds, MuiColor tint = { 255, 255, 255, 255 });

// Draws a pre-rendered 1998 wasteland UI / navigation / slot icon from `retro_ui_icons.png`.
bool muiRetroDrawUiIcon(RetroUiIconId id, const MuiRect& bounds, MuiColor tint = { 255, 255, 255, 255 });

// Clears decoded CPU caches (for diagnostics or reload tests).
void muiRetroAtlasReset();

} // namespace fallout

#endif /* FALLOUT_MUI_RETRO_ATLAS_H_ */
