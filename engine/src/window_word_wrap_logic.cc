#include "window_word_wrap_logic.h"

namespace fallout {

// Baseline stub for red-phase verification: returns input unchanged without wrapping.
std::vector<std::string> windowWordWrapLines(
    const char* text,
    int maxWidth,
    int indent,
    const std::function<int(const char*, int* byteLen)>& charWidth)
{
    (void)maxWidth;
    (void)indent;
    (void)charWidth;
    std::vector<std::string> out;
    if (text != nullptr && *text != '\0') {
        out.emplace_back(text);
    }
    return out;
}

} // namespace fallout
