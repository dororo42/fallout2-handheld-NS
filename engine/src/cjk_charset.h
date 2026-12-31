#ifndef FALLOUT_CJK_CHARSET_H_
#define FALLOUT_CJK_CHARSET_H_

#include <cstddef>
#include <string>

namespace fallout {

enum class CjkEncoding {
    Gbk,
    Big5,
    Utf8,
};

CjkEncoding cjkEncodingFromName(const char* name);
bool cjkIsUtf8String(const char* text);
int cjkCharLength(const char* text, CjkEncoding encoding);

// Returns the byte length (<= maxBytes) of the longest complete-character prefix
// of NUL-terminated [text] that fits in maxBytes, never cutting a DBCS pair in half.
inline size_t cjkDbcsSafePrefixLength(const char* text, size_t maxBytes)
{
    if (text == nullptr || maxBytes == 0) {
        return 0;
    }
    size_t i = 0;
    while (i < maxBytes && text[i] != '\0') {
        unsigned char c = static_cast<unsigned char>(text[i]);
        if (c >= 0x81 && c <= 0xFE) {
            unsigned char next = (i + 1 < maxBytes) ? static_cast<unsigned char>(text[i + 1]) : 0;
            if (next == 0) {
                // Lead byte would have no trail inside budget: drop the lead byte.
                break;
            }
            bool validTrail = (next >= 0x40 && next <= 0x7E) || (next >= 0x80 && next <= 0xFE);
            i += validTrail ? 2 : 1;
        } else {
            i += 1;
        }
    }
    return i > maxBytes ? maxBytes : i;
}
char32_t cjkDecodeChar(const char* text, CjkEncoding encoding, int* length = nullptr);
std::u32string cjkDecodeString(const char* text, CjkEncoding encoding);
std::string cjkEncodeString(const std::u32string& text, CjkEncoding encoding);

} // namespace fallout

#endif /* FALLOUT_CJK_CHARSET_H_ */
