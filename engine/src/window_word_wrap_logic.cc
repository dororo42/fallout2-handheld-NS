#include "window_word_wrap_logic.h"

#include <algorithm>
#include <cctype>

namespace fallout {

std::vector<std::string> windowWordWrapLines(
    const char* text,
    int maxWidth,
    int indent,
    const std::function<int(const char*, int* byteLen)>& charWidth)
{
    std::vector<std::string> lines;
    if (text == nullptr || *text == '\0' || !charWidth) {
        return lines;
    }

    const std::string s(text);
    const int limit = std::max(maxWidth, 1);
    const size_t npos = std::string::npos;

    size_t pos = 0;
    int lineIndex = 0;
    while (pos < s.size() && s[pos] != '\0') {
        int width = lineIndex == 0 ? std::max(indent, 0) : 0;
        size_t cur = pos;
        size_t lastFitEnd = pos;
        size_t lastSpaceStart = npos;
        size_t lastSpaceEnd = npos;

        while (cur < s.size() && s[cur] != '\n') {
            int byteLen = 1;
            int cw = charWidth(s.c_str() + cur, &byteLen);
            if (byteLen <= 0) {
                byteLen = 1;
            }
            byteLen = std::min(byteLen, 4);
            // Never read past the terminating NUL (bounded by remaining bytes).
            if (static_cast<size_t>(byteLen) > s.size() - cur) {
                byteLen = 1;
            }
            cw = std::max(cw, 0);

            if (width + cw > limit) {
                if (lastFitEnd == pos) {
                    // A single character (or first line with large indent) exceeds budget:
                    // force-include exactly this one character to guarantee progress.
                    lastFitEnd = cur + static_cast<size_t>(byteLen);
                    cur = lastFitEnd;
                }
                break;
            }

            if (s[cur] == ' ') {
                lastSpaceStart = cur;
                lastSpaceEnd = cur + static_cast<size_t>(byteLen);
            }
            width += cw;
            cur += static_cast<size_t>(byteLen);
            lastFitEnd = cur;
        }

        const size_t prevPos = pos;
        if (cur < s.size() && s[cur] == '\n') {
            // Explicit newline reached: emit segment and consume '\n' strictly.
            size_t endTrim = cur;
            while (endTrim > pos && s[endTrim - 1] == ' ') {
                --endTrim;
            }
            lines.push_back(s.substr(pos, endTrim - pos));
            pos = cur + 1;
        } else if (cur >= s.size()) {
            // Reached end of string with remaining text (or force-consumed tail).
            size_t endTrim = std::min(lastFitEnd, cur);
            while (endTrim > pos && s[endTrim - 1] == ' ') {
                --endTrim;
            }
            if (endTrim > pos || (lines.empty() && pos < cur)) {
                lines.push_back(s.substr(pos, endTrim - pos));
            }
            pos = s.size();
        } else {
            // Stopped due to width: break at last fitting space if one exists inside line, else hard wrap.
            if (lastSpaceStart != npos && lastSpaceStart > pos) {
                size_t breakEnd = lastSpaceStart;
                while (breakEnd > pos && s[breakEnd - 1] == ' ') {
                    --breakEnd;
                }
                lines.push_back(s.substr(pos, breakEnd - pos));
                size_t nextPos = lastSpaceEnd;
                while (nextPos < s.size() && s[nextPos] == ' ') {
                    ++nextPos;
                }
                pos = nextPos;
            } else {
                size_t endTrim = lastFitEnd;
                lines.push_back(s.substr(pos, endTrim - pos));
                pos = lastFitEnd;
            }
        }

        if (pos <= prevPos) {
            // Structural safety net: never allow zero-progress iterations.
            pos = std::min(prevPos + 1, s.size());
        }
        lineIndex++;
    }

    return lines;
}

} // namespace fallout
