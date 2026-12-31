#ifndef FALLOUT_JNI_UTF8_H_
#define FALLOUT_JNI_UTF8_H_

#include <cstddef>
#include <cstdint>
#include <string>

#ifdef __ANDROID__
#include <jni.h>
#endif

namespace fallout {

inline void appendCodepointUtf8(std::string& out, uint32_t cp)
{
    if (cp < 0x80u) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800u) {
        out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp < 0x10000u) {
        out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else {
        out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
}

// Converts a UTF-16 code-unit sequence (Java jchar[]) to standard UTF-8:
// surrogate pairs become 4-byte UTF-8, isolated surrogates become U+FFFD.
inline std::string utf16ToUtf8(const uint16_t* units, size_t count)
{
    std::string out;
    if (units == nullptr || count == 0) {
        return out;
    }
    out.reserve(count);
    for (size_t i = 0; i < count; i++) {
        uint32_t cp = units[i];
        if (cp >= 0xD800u && cp <= 0xDBFFu) {
            if (i + 1 < count && units[i + 1] >= 0xDC00u && units[i + 1] <= 0xDFFFu) {
                cp = 0x10000u + ((cp - 0xD800u) << 10) + (units[++i] - 0xDC00u);
            } else {
                cp = 0xFFFDu;
            }
        } else if (cp >= 0xDC00u && cp <= 0xDFFFu) {
            cp = 0xFFFDu;
        }
        appendCodepointUtf8(out, cp);
    }
    return out;
}

#ifdef __ANDROID__
// Reads Java string as UTF-16 via GetStringChars (avoiding GetStringUTFChars'
// Modified UTF-8 CESU-8 encoding) and converts to standard UTF-8.
inline std::string jstringToUtf8(JNIEnv* env, jstring value)
{
    std::string out;
    if (env == nullptr || value == nullptr) {
        return out;
    }
    const jchar* chars = env->GetStringChars(value, nullptr);
    if (chars == nullptr) {
        return out;
    }
    jsize length = env->GetStringLength(value);
    out = utf16ToUtf8(reinterpret_cast<const uint16_t*>(chars), static_cast<size_t>(length));
    env->ReleaseStringChars(value, chars);
    return out;
}
#endif

} // namespace fallout

#endif /* FALLOUT_JNI_UTF8_H_ */
