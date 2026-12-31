#include "jni_utf8.h"

#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

using namespace fallout;

#define CHECK(expr)                                                                     \
    do {                                                                                \
        if (!(expr)) {                                                                  \
            std::fprintf(stderr, "jni_utf8_test:%d: FAILED: %s\n", __LINE__, #expr);    \
            return EXIT_FAILURE;                                                        \
        }                                                                               \
    } while (0)

} // namespace

int main()
{
    // ASCII and NUL.
    {
        const uint16_t u[] = { 'A', 0x0000, 'B' };
        std::string s = utf16ToUtf8(u, 3);
        CHECK(s.size() == 3 && s[0] == 'A' && s[1] == '\0' && s[2] == 'B');
    }
    // BMP Chinese: 力量 -> E5 8A 9B E9 87 8F.
    {
        const uint16_t u[] = { 0x529B, 0x91CF };
        CHECK(utf16ToUtf8(u, 2) == std::string("\xE5\x8A\x9B\xE9\x87\x8F", 6));
    }
    // Supplementary emoji U+1F600 (D83D DE00) -> F0 9F 98 80 (4-byte UTF-8, not 6-byte CESU-8).
    {
        const uint16_t u[] = { 0xD83D, 0xDE00 };
        CHECK(utf16ToUtf8(u, 2) == std::string("\xF0\x9F\x98\x80", 4));
    }
    // CJK Ext B U+20000 (D840 DC00) -> F0 A0 80 80.
    {
        const uint16_t u[] = { 0xD840, 0xDC00 };
        CHECK(utf16ToUtf8(u, 2) == std::string("\xF0\xA0\x80\x80", 4));
    }
    // Isolated surrogates replaced by U+FFFD (EF BF BD), not encoded as surrogate codepoints.
    {
        const uint16_t highOnly[] = { 0xD83D, 'x' };
        CHECK(utf16ToUtf8(highOnly, 2) == std::string("\xEF\xBF\xBDx", 4));
        const uint16_t lowOnly[] = { 0xDE00 };
        CHECK(utf16ToUtf8(lowOnly, 1) == std::string("\xEF\xBF\xBD", 3));
    }
    // Mixed BMP + supplementary filename-like string.
    {
        const uint16_t u[] = { 0x4FDD, 0x5B58, '/', 0xD83D, 0xDE00 };
        std::string s = utf16ToUtf8(u, 5);
        CHECK(s == std::string("\xE4\xBF\x9D\xE5\xAD\x98/\xF0\x9F\x98\x80", 10));
    }

    CHECK(utf16ToUtf8(nullptr, 0).empty());
    std::printf("jni_utf8_test: ok\n");
    return EXIT_SUCCESS;
}
