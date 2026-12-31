#ifndef FALLOUT_WINDOW_WORD_WRAP_LOGIC_H_
#define FALLOUT_WINDOW_WORD_WRAP_LOGIC_H_

#include <functional>
#include <string>
#include <vector>

namespace fallout {

// Wraps [text] into display lines of at most [maxWidth] pixels (with [indent]
// included in the first line's starting width budget), never splitting a
// multi-byte character: [charWidth] receives a pointer to the current character
// and writes its byte length via [*byteLen] and returns its width in pixels.
// Guaranteed to terminate and make forward progress on every input (newlines,
// unspaced CJK, over-wide single glyphs, narrow widths).
std::vector<std::string> windowWordWrapLines(
    const char* text,
    int maxWidth,
    int indent,
    const std::function<int(const char*, int* byteLen)>& charWidth);

} // namespace fallout

#endif /* FALLOUT_WINDOW_WORD_WRAP_LOGIC_H_ */
