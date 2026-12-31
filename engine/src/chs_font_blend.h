#ifndef FALLOUT_CHS_FONT_BLEND_H_
#define FALLOUT_CHS_FONT_BLEND_H_

namespace fallout {

// Baseline mapping (alpha / 26) before fix: solid strokes map to rows 8..9.
inline int chsFontAlphaBlendRow(unsigned char alpha)
{
    return static_cast<int>(alpha) / 26;
}

} // namespace fallout

#endif /* FALLOUT_CHS_FONT_BLEND_H_ */
