#ifndef FALLOUT_CHS_FONT_BLEND_H_
#define FALLOUT_CHS_FONT_BLEND_H_

namespace fallout {

// Maps glyph coverage alpha to the 7 foreground blend rows (color.cc rows 1..7).
// Row 0 is identity and rows 8+ are highlight/lightening rows, so solid glyph
// interiors (alpha == 255) map to row 7 (100% target color), alpha == 1 to row 1.
inline int chsFontAlphaBlendRow(unsigned char alpha)
{
    if (alpha == 0) {
        return 0;
    }
    return 1 + (static_cast<int>(alpha) - 1) * 7 / 255;
}

} // namespace fallout

#endif /* FALLOUT_CHS_FONT_BLEND_H_ */
