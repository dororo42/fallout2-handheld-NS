#ifndef PREVIEW_PNG_FAST_H_
#define PREVIEW_PNG_FAST_H_

#include <vector>

#include <lodepng.h>

namespace fallout {

// Fast deterministic RGBA8 preview PNG encoder.
// TDD placeholder using default slow auto_convert settings; replaced in fix commit.
inline bool previewPngEncodeFast(const std::vector<unsigned char>& rgba, unsigned width, unsigned height, std::vector<unsigned char>& out)
{
    if (width == 0 || height == 0 || rgba.size() != static_cast<size_t>(width) * height * 4) {
        return false;
    }
    return lodepng::encode(out, rgba, width, height, LCT_RGBA, 8) == 0;
}

} // namespace fallout

#endif // PREVIEW_PNG_FAST_H_
