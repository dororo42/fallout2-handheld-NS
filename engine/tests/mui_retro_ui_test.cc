#include <cassert>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include <lodepng.h>

#include "mui_disclosure.h"
#include "mui_retro_atlas.h"

using namespace fallout;

namespace {

void testNineSliceInvariants()
{
    const RetroSpriteMetrics& chassis = muiRetroSpriteMetrics(RetroSpriteId::ChassisPanel);
    assert(chassis.w > 0 && chassis.h > 0);
    assert(chassis.insetL > 0 && chassis.insetT > 0 && chassis.insetR > 0 && chassis.insetB > 0);

    // Normal large panel emits 9 contiguous patches covering exact destination bounds.
    MuiRect largeDst = { 10.0f, 20.0f, 400.0f, 260.0f };
    RetroNineSlicePatch patches[9];
    int count = muiRetroBuildNineSlicePatches(chassis, largeDst, 2.0f, 1.0f, patches);
    assert(count == 9);
    float totalArea = 0.0f;
    for (int i = 0; i < count; i++) {
        assert(patches[i].src.w > 0 && patches[i].src.h > 0);
        assert(patches[i].dst.w > 0.0f && patches[i].dst.h > 0.0f);
        assert(patches[i].dst.x >= largeDst.x - 0.01f);
        assert(patches[i].dst.y >= largeDst.y - 0.01f);
        assert(patches[i].dst.right() <= largeDst.right() + 0.01f);
        assert(patches[i].dst.bottom() <= largeDst.bottom() + 0.01f);
        totalArea += patches[i].dst.w * patches[i].dst.h;
    }
    assert(std::fabs(totalArea - (largeDst.w * largeDst.h)) < 1.0f);

    // Corner preservation: TL and BR corners stay identical size.
    assert(std::fabs(patches[0].dst.w - patches[8].dst.w) < 0.01f);
    assert(std::fabs(patches[0].dst.h - patches[8].dst.h) < 0.01f);

    // Ultra-tiny destination clamps cleanly without negative dimensions or overflow.
    MuiRect tinyDst = { 0.0f, 0.0f, 18.0f, 14.0f };
    int tinyCount = muiRetroBuildNineSlicePatches(chassis, tinyDst, 2.0f, 1.0f, patches);
    assert(tinyCount >= 1 && tinyCount <= 9);
    float tinyArea = 0.0f;
    for (int i = 0; i < tinyCount; i++) {
        assert(patches[i].dst.w > 0.0f && patches[i].dst.h > 0.0f);
        tinyArea += patches[i].dst.w * patches[i].dst.h;
    }
    assert(std::fabs(tinyArea - (tinyDst.w * tinyDst.h)) < 1.0f);

    // Non-9-slice sprite emits a single patch.
    const RetroSpriteMetrics& wheel = muiRetroSpriteMetrics(RetroSpriteId::RadialWheel);
    int wheelCount = muiRetroBuildNineSlicePatches(wheel, { 0.0f, 0.0f, 200.0f, 200.0f }, 1.0f, 1.0f, patches);
    assert(wheelCount == 1);
    assert(patches[0].src.w == wheel.w && patches[0].src.h == wheel.h);

    // Tiled quad emitter covers destination exactly with no stretching or negative subrects.
    const RetroSpriteMetrics& tileM = muiRetroSpriteMetrics(RetroSpriteId::SeamlessMetalTile);
    RetroNineSlicePatch tiled[64];
    MuiRect tileDst = { 5.0f, 8.0f, 330.0f, 210.0f };
    int tiledCount = muiRetroBuildTiledQuads({ tileM.x, tileM.y, tileM.w, tileM.h }, tileDst, 1.0f, tiled, 64);
    assert(tiledCount == 6); // 3x2 tiles for 128x128 across 330x210
    float tiledArea = 0.0f;
    for (int i = 0; i < tiledCount; i++) {
        assert(tiled[i].src.w > 0 && tiled[i].src.w <= tileM.w);
        assert(tiled[i].src.h > 0 && tiled[i].src.h <= tileM.h);
        assert(tiled[i].dst.x >= tileDst.x - 0.01f && tiled[i].dst.right() <= tileDst.right() + 0.01f);
        assert(tiled[i].dst.y >= tileDst.y - 0.01f && tiled[i].dst.bottom() <= tileDst.bottom() + 0.01f);
        tiledArea += tiled[i].dst.w * tiled[i].dst.h;
    }
    assert(std::fabs(tiledArea - (tileDst.w * tileDst.h)) < 1.0f);
}

void testFormFactorResolver()
{
    assert(muiResolveFormFactor(1, 700.0f, 1.6f, false) == UiFormFactor::Handheld);
    assert(muiResolveFormFactor(2, 700.0f, 1.6f, true) == UiFormFactor::Phone);
    assert(muiResolveFormFactor(3, 360.0f, 2.1f, true) == UiFormFactor::Tablet);

    assert(muiResolveFormFactor(0, 692.0f, 1.60f, false) == UiFormFactor::Tablet);
    assert(muiResolveFormFactor(0, 720.0f, 1.60f, true) == UiFormFactor::Tablet);
    assert(muiResolveFormFactor(0, 400.0f, 1.78f, true) == UiFormFactor::Handheld);
    assert(muiResolveFormFactor(0, 320.0f, 1.33f, false) == UiFormFactor::Handheld);
    assert(muiResolveFormFactor(0, 390.0f, 2.22f, false) == UiFormFactor::Phone);
}

void testSlideProgress()
{
    assert(muiDisclosureSlideProgress(true, 100, 100, true) == 1.0f);
    assert(muiDisclosureSlideProgress(false, 100, 100, true) == 0.0f);

    float p0 = muiDisclosureSlideProgress(true, 1000, 1000, false, 200);
    float pMid = muiDisclosureSlideProgress(true, 1000, 1100, false, 200);
    float pEnd = muiDisclosureSlideProgress(true, 1000, 1200, false, 200);
    assert(p0 == 0.0f);
    assert(pMid > 0.5f && pMid < 1.0f);
    assert(pEnd == 1.0f);

    float cMid = muiDisclosureSlideProgress(false, 2000, 2100, false, 200);
    float cEnd = muiDisclosureSlideProgress(false, 2000, 2200, false, 200);
    assert(cMid > 0.0f && cMid < 0.5f);
    assert(cEnd == 0.0f);
}

void verifyIconSheet(const std::string& path, int expectedW, int expectedH, int count, const RetroIconCell* cells)
{
    std::vector<unsigned char> rgba;
    unsigned w = 0;
    unsigned h = 0;
    unsigned err = lodepng::decode(rgba, w, h, path);
    if (err != 0) {
        std::fprintf(stderr, "Failed to decode %s: %s\n", path.c_str(), lodepng_error_text(err));
        assert(false);
    }
    assert(static_cast<int>(w) == expectedW);
    assert(static_cast<int>(h) == expectedH);

    for (int i = 0; i < count; i++) {
        const RetroIconCell& c = cells[i];
        assert(c.x >= 0 && c.y >= 0 && c.w > 0 && c.h > 0);
        assert(c.x + c.w <= static_cast<int>(w));
        assert(c.y + c.h <= static_cast<int>(h));
        int visiblePixels = 0;
        for (int y = c.y; y < c.y + c.h; y++) {
            for (int x = c.x; x < c.x + c.w; x++) {
                if (rgba[(static_cast<size_t>(y) * w + x) * 4 + 3] >= 64) {
                    visiblePixels++;
                }
            }
        }
        assert(visiblePixels >= 300);
    }
}

void testAtlasPngIntegrity(const char* ceDatRoot)
{
    std::string path = std::string(ceDatRoot) + "/art/ui_retro/retro_atlas.png";
    std::vector<unsigned char> rgba;
    unsigned w = 0;
    unsigned h = 0;
    unsigned err = lodepng::decode(rgba, w, h, path);
    if (err != 0) {
        std::fprintf(stderr, "Failed to decode %s: %s\n", path.c_str(), lodepng_error_text(err));
        assert(false);
    }
    assert(static_cast<int>(w) == kRetroAtlasWidth);
    assert(static_cast<int>(h) == kRetroAtlasHeight);

    for (int i = 0; i < static_cast<int>(RetroSpriteId::Count); i++) {
        const RetroSpriteMetrics& m = muiRetroSpriteMetrics(static_cast<RetroSpriteId>(i));
        assert(m.x >= 0 && m.y >= 0);
        assert(m.w > 0 && m.h > 0);
        assert(m.x + m.w <= static_cast<int>(w));
        assert(m.y + m.h <= static_cast<int>(h));
        assert(m.insetL + m.insetR < m.w);
        assert(m.insetT + m.insetB < m.h);

        int cx = m.x + m.w / 2;
        int cy = m.y + m.h / 2;
        unsigned char centerAlpha = rgba[(static_cast<size_t>(cy) * w + cx) * 4 + 3];
        assert(centerAlpha >= 200);
    }

    verifyIconSheet(
        std::string(ceDatRoot) + "/art/ui_retro/pipboy_icons.png",
        kPipboyIconsWidth,
        kPipboyIconsHeight,
        static_cast<int>(PipboyIconId::Count),
        kPipboyIconCells);

    verifyIconSheet(
        std::string(ceDatRoot) + "/art/ui_retro/retro_ui_icons.png",
        kRetroUiIconsWidth,
        kRetroUiIconsHeight,
        static_cast<int>(RetroUiIconId::Count),
        kRetroUiIconCells);
}

} // namespace

int main(int argc, char** argv)
{
    testNineSliceInvariants();
    testFormFactorResolver();
    testSlideProgress();
    if (argc >= 2) {
        testAtlasPngIntegrity(argv[1]);
    }
    std::printf("mui_retro_ui_test PASS\n");
    return 0;
}
