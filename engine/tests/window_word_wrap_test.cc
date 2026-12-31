#include "window_word_wrap_logic.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {

using namespace fallout;

#define CHECK(expr)                                                                               \
    do {                                                                                          \
        if (!(expr)) {                                                                            \
            std::fprintf(stderr, "window_word_wrap_test:%d: FAILED: %s\n", __LINE__, #expr);       \
            return EXIT_FAILURE;                                                                  \
        }                                                                                         \
    } while (0)

// Monospace ASCII width callback (8 px per byte) that never splits bytes.
std::function<int(const char*, int*)> asciiWidth(int px)
{
    return [px](const char* p, int* byteLen) {
        *byteLen = 1;
        if (*p == '\n') {
            return 0;
        }
        return px;
    };
}

// Simulated GBK-aware callback: lead byte >= 0x81 consumes 2 bytes, space consumes 1.
std::function<int(const char*, int*)> gbkWidth(int halfWidth)
{
    return [halfWidth](const char* p, int* byteLen) {
        unsigned char c = static_cast<unsigned char>(*p);
        if (c == '\n') {
            *byteLen = 1;
            return 0;
        }
        if (c >= 0x81) {
            *byteLen = 2;
            return halfWidth * 2;
        }
        *byteLen = 1;
        return halfWidth;
    };
}

std::string joinNoNewline(const std::vector<std::string>& lines)
{
    std::string s;
    for (const auto& line : lines) {
        s += line;
    }
    return s;
}

} // namespace

int main()
{
    // 1. Explicit newlines: no empty-string infinite loop, no leftover '\n' in lines.
    {
        auto lines = windowWordWrapLines("abc\ndef", 500, 0, asciiWidth(8));
        CHECK(lines.size() == 2);
        CHECK(lines[0] == "abc");
        CHECK(lines[1] == "def");
    }
    {
        auto lines = windowWordWrapLines("a\n\nb\n", 500, 0, asciiWidth(8));
        CHECK(lines.size() >= 3 && lines.size() <= 4);
        std::string all = joinNoNewline(lines);
        CHECK(all.find('\n') == std::string::npos);
    }

    // 2. Unspaced long word exceeding width must hard-wrap and preserve all non-space content.
    {
        std::string word = "supercalifragilisticexpialidocious0123456789";
        auto lines = windowWordWrapLines(word.c_str(), 40, 0, asciiWidth(8)); // 5 chars per line
        CHECK(lines.size() >= 8);
        CHECK(joinNoNewline(lines) == word);
        for (const auto& line : lines) {
            CHECK(!line.empty());
        }
    }

    // 3. Unspaced GBK Chinese long string: terminates, preserves every byte pair, never splits characters.
    {
        // "你好世界" in GBK repeated 40 times (320 bytes total).
        const std::string unit = "\xC4\xE3\xBA\xC3\xCA\xC0\xBD\xE7";
        std::string text;
        for (int i = 0; i < 40; i++) {
            text += unit;
        }
        auto lines = windowWordWrapLines(text.c_str(), 32, 0, gbkWidth(8)); // 2 GBK chars per line
        CHECK(lines.size() >= 40 && lines.size() <= 200);
        CHECK(joinNoNewline(lines) == text);
        for (const auto& line : lines) {
            CHECK(!line.empty());
            CHECK(line.size() % 2 == 0);
        }
    }

    // 4. Degenerate widths (maxWidth <= 0, single char wider than maxWidth, indent > maxWidth):
    //    must still terminate and consume input in bounded lines with forward progress.
    {
        for (int maxW : { 0, -10, 4 }) {
            auto lines = windowWordWrapLines("abcdefghij", maxW, 100, asciiWidth(8));
            CHECK(!lines.empty() && lines.size() <= 20);
            CHECK(joinNoNewline(lines) == "abcdefghij");
        }
    }

    // 5. Normal English word wrap keeps whole words together when spaces exist.
    {
        auto lines = windowWordWrapLines("alpha beta gamma", 60, 0, asciiWidth(8)); // 7 chars fit
        CHECK(lines.size() == 3);
        CHECK(lines[0] == "alpha");
        CHECK(lines[1] == "beta");
        CHECK(lines[2] == "gamma");
    }

    // 6. Null or empty input returns empty vector without touching callback unsafely.
    {
        CHECK(windowWordWrapLines(nullptr, 100, 0, asciiWidth(8)).empty());
        CHECK(windowWordWrapLines("", 100, 0, asciiWidth(8)).empty());
    }

    std::printf("window_word_wrap_test: ok\n");
    return EXIT_SUCCESS;
}
