#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#ifndef CHECK
#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__, #expr); exit(EXIT_FAILURE); } } while (0)
#endif

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <fstream>
#include <string>
#include <unordered_map>
#include <vector>

#include "chs_font_manager.h"
#include "cjk_charset.h"
#include "config.h"
#include "content_config.h"
#include "db.h"
#include "debug.h"
#include "memory.h"
#include "message.h"
#include "platform_compat.h"
#include "random.h"
#include "settings.h"

namespace {

struct MockStream {
    std::string data;
    size_t pos = 0;
};

std::unordered_map<fallout::File*, MockStream> gOpenStreams;
std::unordered_map<std::string, std::string> gVirtualFiles;
std::string gVfsRoot;
bool gChsActive = false;
std::string gChsEncoding = "GBK";

std::string normalizeVfsKey(const char* path)
{
    std::string key(path != nullptr ? path : "");
    for (char& ch : key) {
        if (ch == '\\') {
            ch = '/';
        } else {
            ch = static_cast<char>(tolower(static_cast<unsigned char>(ch)));
        }
    }
    return key;
}

bool readDiskFile(const std::string& path, std::string* out)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return false;
    }
    out->assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return true;
}

fallout::File* openMemoryStream(const std::string& bytes)
{
    auto* handle = new fallout::XFile();
    gOpenStreams.emplace(handle, MockStream{ bytes, 0 });
    return handle;
}

fallout::File* openDiskStream(const std::string& path)
{
    std::string bytes;
    if (!readDiskFile(path, &bytes)) {
        fprintf(stderr, "Failed to read disk file: %s\n", path.c_str());
        return nullptr;
    }
    return openMemoryStream(bytes);
}

std::string getMessageText(fallout::MessageList* list, int id)
{
    fallout::MessageListItem item = {};
    item.num = id;
    CHECK(fallout::messageListGetItem(list, &item));
    CHECK(item.text != nullptr);
    return std::string(item.text);
}

} // namespace

namespace fallout {

Settings settings;
Config gContentConfig = {};

bool chsFontsActive()
{
    return gChsActive;
}

const char* chsFontEncodingName()
{
    return gChsEncoding.c_str();
}

File* fileOpen(const char* filename, const char* /*mode*/)
{
    std::string key = normalizeVfsKey(filename);
    auto it = gVirtualFiles.find(key);
    if (it != gVirtualFiles.end()) {
        return openMemoryStream(it->second);
    }

    if (!gVfsRoot.empty()) {
        std::string diskPath = gVfsRoot + "/" + key;
        std::string bytes;
        if (readDiskFile(diskPath, &bytes)) {
            return openMemoryStream(bytes);
        }
    }

    return nullptr;
}

int fileClose(File* stream)
{
    if (stream == nullptr) {
        return 0;
    }
    auto it = gOpenStreams.find(stream);
    CHECK(it != gOpenStreams.end());
    gOpenStreams.erase(it);
    delete stream;
    return 0;
}

int fileReadChar(File* stream)
{
    auto it = gOpenStreams.find(stream);
    CHECK(it != gOpenStreams.end());
    MockStream& mock = it->second;
    if (mock.pos >= mock.data.size()) {
        return -1;
    }
    return static_cast<unsigned char>(mock.data[mock.pos++]);
}

char* fileReadString(char* str, size_t size, File* stream)
{
    if (str == nullptr || size == 0) {
        return nullptr;
    }
    size_t i = 0;
    while (i + 1 < size) {
        int ch = fileReadChar(stream);
        if (ch == -1) {
            break;
        }
        str[i++] = static_cast<char>(ch);
        if (ch == '\n') {
            break;
        }
    }
    if (i == 0) {
        return nullptr;
    }
    str[i] = '\0';
    return str;
}

long fileTell(File* stream)
{
    auto it = gOpenStreams.find(stream);
    CHECK(it != gOpenStreams.end());
    return static_cast<long>(it->second.pos);
}

int fileSeek(File* stream, long offset, int origin)
{
    auto it = gOpenStreams.find(stream);
    CHECK(it != gOpenStreams.end());
    MockStream& mock = it->second;
    long base = 0;
    if (origin == SEEK_CUR) {
        base = static_cast<long>(mock.pos);
    } else if (origin == SEEK_END) {
        base = static_cast<long>(mock.data.size());
    }
    long target = base + offset;
    if (target < 0) {
        return -1;
    }
    mock.pos = std::min(static_cast<size_t>(target), mock.data.size());
    return 0;
}

void* internal_malloc(size_t size)
{
    return malloc(size);
}

void* internal_realloc(void* ptr, size_t size)
{
    return realloc(ptr, size);
}

void internal_free(void* ptr)
{
    free(ptr);
}

char* internal_strdup(const char* string)
{
    size_t len = strlen(string);
    char* copy = static_cast<char*>(malloc(len + 1));
    if (copy != nullptr) {
        memcpy(copy, string, len + 1);
    }
    return copy;
}

int debugPrint(const char* /*format*/, ...)
{
    return 0;
}

int randomBetween(int min, int /*max*/)
{
    return min;
}

bool configGetBool(Config* /*config*/, const char* /*sectionKey*/, const char* /*key*/, bool* /*valuePtr*/)
{
    return false;
}

bool configGetString(Config* /*config*/, const char* /*sectionKey*/, const char* /*key*/, char** /*valuePtr*/)
{
    return false;
}

bool configGetString(Config* /*config*/, const char* /*sectionKey*/, const char* /*key*/, char** valuePtr, const char* defaultValue)
{
    if (valuePtr != nullptr) {
        *valuePtr = const_cast<char*>(defaultValue);
    }
    return true;
}

int compat_stricmp(const char* string1, const char* string2)
{
    while (*string1 != '\0' && *string2 != '\0') {
        int c1 = tolower(static_cast<unsigned char>(*string1));
        int c2 = tolower(static_cast<unsigned char>(*string2));
        if (c1 != c2) {
            return c1 - c2;
        }
        string1++;
        string2++;
    }
    return tolower(static_cast<unsigned char>(*string1)) - tolower(static_cast<unsigned char>(*string2));
}

char* compat_strupr(char* string)
{
    for (char* p = string; *p != '\0'; ++p) {
        *p = static_cast<char>(toupper(static_cast<unsigned char>(*p)));
    }
    return string;
}

} // namespace fallout

namespace {

void resetEnv()
{
    gVirtualFiles.clear();
    gVfsRoot.clear();
    gChsActive = false;
    gChsEncoding = "GBK";
    fallout::settings.system.language = "english";
}

void testRealCeMsgFiles(const std::string& ceDatRoot)
{
    resetEnv();
    gVfsRoot = ceDatRoot;

    // 1. Real Traditional Chinese (Big5) ce.msg via messageListLoadFromFile.
    {
        const std::string chtPath = ceDatRoot + "/text/cht/game/ce.msg";
        fallout::File* stream = openDiskStream(chtPath);
        CHECK(stream != nullptr);

        fallout::MessageList list = {};
        CHECK(fallout::messageListInit(&list));
        CHECK(fallout::messageListLoadFromFile(&list, stream, chtPath.c_str()));
        CHECK(list.entries_num == 1014);

        // ID 165 is "散開" (Big5: B4 B2 B6 7D), previously truncated at 0x7D.
        std::string text165 = getMessageText(&list, 165);
        CHECK(text165 == "\xB4\xB2\xB6\x7D");
        CHECK(fallout::cjkDecodeString(text165.c_str(), fallout::CjkEncoding::Big5) == U"\u6563\u958B");

        int entriesWith0x7D = 0;
        int entriesWith0x7B = 0;
        for (int i = 0; i < list.entries_num; ++i) {
            const char* text = list.entries[i].text;
            CHECK(text != nullptr);
            if (strchr(text, '}') != nullptr) {
                entriesWith0x7D++;
            }
            if (strchr(text, '{') != nullptr) {
                entriesWith0x7B++;
            }
            std::u32string decoded = fallout::cjkDecodeString(text, fallout::CjkEncoding::Big5);
            CHECK(decoded.find(U'\uFFFD') == std::u32string::npos);
        }
        CHECK(entriesWith0x7D == 35);
        CHECK(entriesWith0x7B > 0);

        fallout::messageListFree(&list);
        CHECK(list.entries_num == 0);
        CHECK(list.entries == nullptr);
    }

    // 2. Real Traditional Chinese via messageListLoadInLanguage (also merges English fallback
    //    which contains CP1252 0x85 0x7D on line 320).
    {
        fallout::settings.system.language = "cht";
        gChsActive = true;
        gChsEncoding = "Big5";

        fallout::MessageList list = {};
        CHECK(fallout::messageListInit(&list));
        CHECK(fallout::messageListLoadInLanguage(&list, "game\\ce.msg", "cht"));
        CHECK(list.entries_num == 1014);
        CHECK(getMessageText(&list, 165) == "\xB4\xB2\xB6\x7D");
        fallout::messageListFree(&list);
    }

    // 3. Real Simplified Chinese (GBK) ce.msg.
    {
        fallout::settings.system.language = "chinese";
        gChsActive = true;
        gChsEncoding = "GBK";

        fallout::MessageList list = {};
        CHECK(fallout::messageListInit(&list));
        CHECK(fallout::messageListLoadInLanguage(&list, "game\\ce.msg", "chinese"));
        CHECK(list.entries_num == 1014);
        fallout::messageListFree(&list);
    }

    // 4. Real English (CP1252) ce.msg even while Big5 font state is active.
    {
        fallout::settings.system.language = "cht";
        gChsActive = true;
        gChsEncoding = "Big5";

        const std::string enPath = ceDatRoot + "/text/english/game/ce.msg";
        fallout::File* stream = openDiskStream(enPath);
        CHECK(stream != nullptr);

        fallout::MessageList list = {};
        CHECK(fallout::messageListInit(&list));
        CHECK(fallout::messageListLoadFromFile(&list, stream, enPath.c_str()));
        CHECK(list.entries_num == 1014);
        CHECK(getMessageText(&list, 1180) == "Yes");
        CHECK(getMessageText(&list, 1181) == "No");
        CHECK(getMessageText(&list, 409) == std::string("Downloading update\x85"));
        fallout::messageListFree(&list);
    }
}

void testSingleByteAndFallbackMerge()
{
    resetEnv();
    fallout::settings.system.language = "cht";
    gChsActive = true;
    gChsEncoding = "Big5";

    // Russian CP1251: 0xE0 0x7D ("а}") and 0xFF 0x7D ("я}") must never swallow '}'.
    {
        std::string rus = "{100}{}{\xE0}\n{101}{}{\xFF}\n";
        fallout::MessageList list = {};
        CHECK(fallout::messageListInit(&list));
        CHECK(fallout::messageListLoadFromFile(&list, openMemoryStream(rus), "text\\russian\\game\\test.msg"));
        CHECK(list.entries_num == 2);
        CHECK(getMessageText(&list, 100) == "\xE0");
        CHECK(getMessageText(&list, 101) == "\xFF");
        fallout::messageListFree(&list);
    }

    // Uppercase slash path and nested "text" directory before actual text/<lang>/.
    {
        std::string rus = "{10}{}{\xE0}\n";
        fallout::MessageList list = {};
        CHECK(fallout::messageListInit(&list));
        CHECK(fallout::messageListLoadFromFile(&list, openMemoryStream(rus), "/tmp/text/cht/repo/TEXT/RUSSIAN/GAME/TEST.MSG"));
        CHECK(list.entries_num == 1);
        CHECK(getMessageText(&list, 10) == "\xE0");
        fallout::messageListFree(&list);
    }

    // English fallback merge into CHT when fallback entry ends with CP1252 0x85 before '}'.
    {
        gVirtualFiles["text/cht/game/merge.msg"] = "{165}{}{\xB4\xB2\xB6\x7D}\n";
        gVirtualFiles["text/english/game/merge.msg"] = "{165}{}{Spread out}\n{409}{}{Downloading update\x85}\n";

        fallout::MessageList list = {};
        CHECK(fallout::messageListInit(&list));
        CHECK(fallout::messageListLoadInLanguage(&list, "game\\merge.msg", "cht"));
        CHECK(list.entries_num == 2);
        CHECK(getMessageText(&list, 165) == "\xB4\xB2\xB6\x7D");
        CHECK(getMessageText(&list, 409) == std::string("Downloading update\x85"));
        fallout::messageListFree(&list);
    }

    // Missing localized file falling back directly to English with CP1252 0x85 0x7D.
    {
        gVirtualFiles.clear();
        gVirtualFiles["text/english/game/only_en.msg"] = "{409}{}{Downloading update\x85}\n";

        fallout::MessageList list = {};
        CHECK(fallout::messageListInit(&list));
        CHECK(fallout::messageListLoadInLanguage(&list, "game\\only_en.msg", "cht"));
        CHECK(list.entries_num == 1);
        CHECK(getMessageText(&list, 409) == std::string("Downloading update\x85"));
        fallout::messageListFree(&list);
    }
}

void testGbkAndBig5CommentsAndTrailRanges()
{
    resetEnv();

    // GBK fields and outer comments containing trail bytes 0x7D and 0x7B.
    {
        std::string gbk =
            "# comment \x81\x7D and \x81\x7B\n"
            "bare note \xFE\x7D \xFE\x7B\n"
            "{1}{}{\x81\x7D}\n"
            "{2}{}{\x81\x7B}\n"
            "{3}{}{\x81\x80}\n";
        fallout::MessageList list = {};
        CHECK(fallout::messageListInit(&list));
        CHECK(fallout::messageListLoadFromFile(&list, openMemoryStream(gbk), "text\\chinese\\game\\gbk.msg"));
        CHECK(list.entries_num == 3);
        CHECK(getMessageText(&list, 1) == "\x81\x7D");
        CHECK(getMessageText(&list, 2) == "\x81\x7B");
        CHECK(getMessageText(&list, 3) == "\x81\x80");
        fallout::messageListFree(&list);

        // "chs" alias also maps to GBK.
        CHECK(fallout::messageListInit(&list));
        CHECK(fallout::messageListLoadFromFile(&list, openMemoryStream(gbk), "text/chs/game/gbk.msg"));
        CHECK(list.entries_num == 3);
        fallout::messageListFree(&list);
    }

    // Big5 outer comments containing "散開" (B4 B2 B6 7D) and "程度" (B5 7B AB D7),
    // plus non-Big5 trail byte 0x80 followed by '}' (stray lead 0x81, unread 0x80, then '}' ends field).
    {
        std::string big5 =
            "# \xB4\xB2\xB6\x7D \xB5\x7B\xAB\xD7\n"
            "{165}{}{\xB4\xB2\xB6\x7D}\n"
            "{166}{}{\xB5\x7B\xAB\xD7}\n"
            "{167}{}{\x81\x80}\n";
        fallout::MessageList list = {};
        CHECK(fallout::messageListInit(&list));
        CHECK(fallout::messageListLoadFromFile(&list, openMemoryStream(big5), "/work/text/wrapper/text/cht/game/big5.msg"));
        CHECK(list.entries_num == 3);
        CHECK(getMessageText(&list, 165) == "\xB4\xB2\xB6\x7D");
        CHECK(getMessageText(&list, 166) == "\xB5\x7B\xAB\xD7");
        CHECK(getMessageText(&list, 167) == "\x81\x80");
        fallout::messageListFree(&list);
    }
}

void testUtf8ZeroRegressionAndBomPushback()
{
    resetEnv();
    fallout::settings.system.language = "cht";
    gChsActive = true;
    gChsEncoding = "Big5";

    // UTF-8 with BOM under CHT/Chinese path: "是" = E6 98 AF (orphan 0xAF right before '}').
    {
        std::string utf8Bom = "\xEF\xBB\xBF{100}{}{\xE6\x98\xAF}\n{101}{}{\xE4\xB8\xAD}\n";
        for (const char* path : { "text\\cht\\game\\u8.msg", "text\\chinese\\game\\u8.msg" }) {
            fallout::MessageList list = {};
            CHECK(fallout::messageListInit(&list));
            CHECK(fallout::messageListLoadFromFile(&list, openMemoryStream(utf8Bom), path));
            CHECK(list.entries_num == 2);
            CHECK(getMessageText(&list, 100) == "\xE6\x98\xAF");
            CHECK(getMessageText(&list, 101) == "\xE4\xB8\xAD");
            fallout::messageListFree(&list);
        }
    }

    // UTF-8 without BOM when font manager reports UTF-8 encoding.
    {
        gChsActive = true;
        gChsEncoding = "UTF-8";
        gVirtualFiles["text/cht/game/u8_nobom.msg"] = "{100}{}{\xE6\x98\xAF}\n";

        fallout::MessageList list = {};
        CHECK(fallout::messageListInit(&list));
        CHECK(fallout::messageListLoadInLanguage(&list, "game\\u8_nobom.msg", "cht"));
        CHECK(list.entries_num == 1);
        CHECK(getMessageText(&list, 100) == "\xE6\x98\xAF");
        fallout::messageListFree(&list);
    }

    // Partial BOM prefix (0xEF 0xBB 0x41) pushed back in exact order.
    {
        gChsActive = false;
        std::string partialBom = "\xEF\xBB\x41{1}{}{ok}\n";
        fallout::MessageList list = {};
        CHECK(fallout::messageListInit(&list));
        CHECK(fallout::messageListLoadFromFile(&list, openMemoryStream(partialBom), "text\\english\\game\\pb.msg"));
        CHECK(list.entries_num == 1);
        CHECK(getMessageText(&list, 1) == "ok");
        fallout::messageListFree(&list);
    }

    // Single 0xEF byte at EOF.
    {
        fallout::MessageList list = {};
        CHECK(fallout::messageListInit(&list));
        CHECK(fallout::messageListLoadFromFile(&list, openMemoryStream("\xEF"), "text\\cht\\game\\eof.msg"));
        CHECK(list.entries_num == 0);
        fallout::messageListFree(&list);
    }
}

void testFallbackPathExtraction()
{
    resetEnv();
    fallout::settings.system.language = "cht";
    gChsActive = false;

    // No text/<lang>/ component -> falls back to settings.system.language ("cht" -> Big5).
    {
        std::string big5 = "{165}{}{\xB4\xB2\xB6\x7D}\n";
        fallout::MessageList list = {};
        CHECK(fallout::messageListInit(&list));
        CHECK(fallout::messageListLoadFromFile(&list, openMemoryStream(big5), "custom.msg"));
        CHECK(list.entries_num == 1);
        CHECK(getMessageText(&list, 165) == "\xB4\xB2\xB6\x7D");
        fallout::messageListFree(&list);
    }

    // "mytext/cht/game/x.msg" must NOT match "text/" boundary; falls back to English (None).
    {
        fallout::settings.system.language = "english";
        std::string rus = "{1}{}{\xE0}\n";
        fallout::MessageList list = {};
        CHECK(fallout::messageListInit(&list));
        CHECK(fallout::messageListLoadFromFile(&list, openMemoryStream(rus), "mytext\\cht\\game\\x.msg"));
        CHECK(list.entries_num == 1);
        CHECK(getMessageText(&list, 1) == "\xE0");
        fallout::messageListFree(&list);
    }

    // "text/ce.msg" has no language directory; falls back to active font encoding (Big5).
    {
        fallout::settings.system.language = "english";
        gChsActive = true;
        gChsEncoding = "Big5";
        std::string big5 = "{165}{}{\xB4\xB2\xB6\x7D}\n";
        fallout::MessageList list = {};
        CHECK(fallout::messageListInit(&list));
        CHECK(fallout::messageListLoadFromFile(&list, openMemoryStream(big5), "text\\ce.msg"));
        CHECK(list.entries_num == 1);
        CHECK(getMessageText(&list, 165) == "\xB4\xB2\xB6\x7D");
        fallout::messageListFree(&list);
    }
}

void testBoundaryConditionsAndLeakFreeFailure()
{
    resetEnv();

    // Null language guard.
    {
        fallout::MessageList list = {};
        CHECK(fallout::messageListInit(&list));
        CHECK(!fallout::messageListLoadInLanguage(&list, "game\\ce.msg", nullptr));
        fallout::messageListFree(&list);
    }

    // Partial load failure + idempotent messageListFree (ASan/LSan verifies zero leak).
    {
        std::string broken = "{1}{}{first}\n}\n{2}{}{second}\n";
        fallout::MessageList list = {};
        CHECK(fallout::messageListInit(&list));
        CHECK(!fallout::messageListLoadFromFile(&list, openMemoryStream(broken), "text\\english\\game\\broken.msg"));
        CHECK(list.entries_num == 1);
        fallout::messageListFree(&list);
        fallout::messageListFree(&list);
        CHECK(list.entries_num == 0);
        CHECK(list.entries == nullptr);
    }

    // Repository load failure also frees partially loaded entries without leaking.
    {
        fallout::settings.system.language = "english";
        gVirtualFiles["text/english/game/repo_broken.msg"] = "{1}{}{first}\n{2}{}{unterminated";
        CHECK(fallout::messageListRepositoryInit());
        CHECK(fallout::messageListRepositoryAddExtra("game\\repo_broken.msg") == -2);
        fallout::messageListRepositoryExit();
    }

    // Stray DBCS lead byte before newline/space inside field and at EOF.
    {
        std::string stray = "{1}{}{\xB6\n \xB6 }\n";
        fallout::MessageList list = {};
        CHECK(fallout::messageListInit(&list));
        CHECK(fallout::messageListLoadFromFile(&list, openMemoryStream(stray), "text\\cht\\game\\stray.msg"));
        CHECK(list.entries_num == 1);
        CHECK(getMessageText(&list, 1) == std::string("\xB6 \xB6 "));
        fallout::messageListFree(&list);

        std::string strayEof = "{1}{}{\xB6";
        CHECK(fallout::messageListInit(&list));
        CHECK(!fallout::messageListLoadFromFile(&list, openMemoryStream(strayEof), "text\\cht\\game\\stray_eof.msg"));
        fallout::messageListFree(&list);
    }

    // MESSAGE_LIST_ITEM_FIELD_MAX_SIZE (4096) boundary: oversized fields truncate cleanly
    // (without splitting a 2-byte DBCS sequence) and keep loading subsequent entries.
    {
        const size_t maxChars = MESSAGE_LIST_ITEM_FIELD_MAX_SIZE - 1;
        std::string okDbcs = "{1}{}{" + std::string(maxChars - 2, 'a') + "\xB6\x7D}\n";
        fallout::MessageList list = {};
        CHECK(fallout::messageListInit(&list));
        CHECK(fallout::messageListLoadFromFile(&list, openMemoryStream(okDbcs), "text\\cht\\game\\max_ok.msg"));
        CHECK(getMessageText(&list, 1).size() == maxChars);
        fallout::messageListFree(&list);

        std::string overflowDbcs = "{1}{}{" + std::string(maxChars - 1, 'a') + "\xB6\x7D}\n{2}{}{after}\n";
        CHECK(fallout::messageListInit(&list));
        CHECK(fallout::messageListLoadFromFile(&list, openMemoryStream(overflowDbcs), "text\\cht\\game\\max_ovf.msg"));
        CHECK(list.entries_num == 2);
        CHECK(getMessageText(&list, 1).size() == maxChars - 1);
        CHECK(getMessageText(&list, 2) == "after");
        fallout::messageListFree(&list);

        std::string okAscii = "{1}{}{" + std::string(maxChars, 'x') + "}\n";
        CHECK(fallout::messageListInit(&list));
        CHECK(fallout::messageListLoadFromFile(&list, openMemoryStream(okAscii), "text\\english\\game\\ascii_ok.msg"));
        CHECK(getMessageText(&list, 1).size() == maxChars);
        fallout::messageListFree(&list);

        std::string overflowAscii = "{1}{}{" + std::string(maxChars + 50, 'x') + "}\n{2}{}{next}\n";
        CHECK(fallout::messageListInit(&list));
        CHECK(fallout::messageListLoadFromFile(&list, openMemoryStream(overflowAscii), "text\\english\\game\\ascii_ovf.msg"));
        CHECK(list.entries_num == 2);
        CHECK(getMessageText(&list, 1).size() == maxChars);
        CHECK(getMessageText(&list, 2) == "next");
        fallout::messageListFree(&list);

        // 2000-byte Chinese dialog entry succeeds intact (previously failed at 1024).
        std::string longUtf8Body;
        while (longUtf8Body.size() < 2000) {
            longUtf8Body += "\xE4\xBD\xA0\xE5\xA5\xBD"; // "你好" (6 bytes)
        }
        std::string longUtf8 = "\xEF\xBB\xBF{1}{}{" + longUtf8Body + "}\n";
        CHECK(fallout::messageListInit(&list));
        CHECK(fallout::messageListLoadFromFile(&list, openMemoryStream(longUtf8), "text\\chinese\\dialog\\long.msg"));
        CHECK(getMessageText(&list, 1) == longUtf8Body);
        fallout::messageListFree(&list);
    }

    // P1-1 regression: UTF-8 without BOM containing '。' (E3 80 82, trailing 0x82 eats '}' in GBK)
    // retries with MessageDbcsMode::None and succeeds.
    {
        resetEnv();
        fallout::settings.system.language = "chinese";
        gVirtualFiles["text/chinese/dialog/utf8_nobom.msg"] = "{100}{}{\xE4\xBD\xA0\xE5\xA5\xBD\xE3\x80\x82}\n";
        fallout::MessageList list = {};
        CHECK(fallout::messageListInit(&list));
        CHECK(fallout::messageListLoadInLanguage(&list, "dialog\\utf8_nobom.msg", "chinese"));
        CHECK(list.entries_num == 1);
        CHECK(getMessageText(&list, 100) == "\xE4\xBD\xA0\xE5\xA5\xBD\xE3\x80\x82");
        fallout::messageListFree(&list);
    }

    // P1-1 regression: unrecoverable corrupted localized .msg falls back cleanly to English.
    {
        resetEnv();
        fallout::settings.system.language = "chinese";
        gVirtualFiles["text/chinese/dialog/corrupt.msg"] = "{1}{}{partial}\n}\n{2}{}{broken\n";
        gVirtualFiles["text/english/dialog/corrupt.msg"] = "{1}{}{English line}\n";
        fallout::MessageList list = {};
        CHECK(fallout::messageListInit(&list));
        CHECK(fallout::messageListLoadInLanguage(&list, "dialog\\corrupt.msg", "chinese"));
        CHECK(list.entries_num == 1);
        CHECK(getMessageText(&list, 1) == "English line");
        fallout::messageListFree(&list);
    }

    // Regression: '#' line comments containing '{' / '}' and padded IDs `{ 100 }` must load cleanly.
    {
        resetEnv();
        fallout::settings.system.language = "chs";
        gVirtualFiles["text/chs/dialog/lorenzo.msg"] =
            "# {100}{}{Old English commented line}\n"
            "# stray closing brace }\n"
            "{ 100 }{}{\xC2\xDE\xC2\xD7\xD7\xF4}\n"
            "{101 }{}{\xC4\xE3\xBA\xC3}\n";
        gVirtualFiles["text/english/dialog/lorenzo.msg"] = "{100}{}{Well, if it isn't a potential customer!}\n{101}{}{Hello}\n";
        fallout::MessageList list = {};
        CHECK(fallout::messageListInit(&list));
        CHECK(fallout::messageListLoadInLanguage(&list, "dialog\\lorenzo.msg", "chs"));
        CHECK(list.entries_num == 2);
        CHECK(getMessageText(&list, 100) == "\xC2\xDE\xC2\xD7\xD7\xF4");
        CHECK(getMessageText(&list, 101) == "\xC4\xE3\xBA\xC3");
        fallout::messageListFree(&list);
    }

    // Regression: sibling Chinese folder alias fallback (`chs` -> `chinese` before `english`).
    {
        resetEnv();
        fallout::settings.system.language = "chs";
        gVirtualFiles["text/chinese/dialog/alias_npc.msg"] = "{100}{}{\xC2\xDE\xC2\xD7\xD7\xF4}\n";
        gVirtualFiles["text/english/dialog/alias_npc.msg"] = "{100}{}{Lorenzo}\n{101}{}{Fallback line}\n";
        fallout::MessageList list = {};
        CHECK(fallout::messageListInit(&list));
        CHECK(fallout::messageListLoadInLanguage(&list, "dialog\\alias_npc.msg", "chs"));
        CHECK(list.entries_num == 2);
        CHECK(getMessageText(&list, 100) == "\xC2\xDE\xC2\xD7\xD7\xF4");
        CHECK(getMessageText(&list, 101) == "Fallback line");
        fallout::messageListFree(&list);
    }

    // Regression: schinese / tchinese sibling aliases must parse in GBK/Big5 mode
    // so trail byte 0x7D ("}") inside a double-byte char is not treated as field end.
    {
        resetEnv();
        fallout::settings.system.language = "chs";
        gVirtualFiles["text/schinese/dialog/alias7d_s.msg"] = "{100}{}{\xB0\x7D}\n";
        gVirtualFiles["text/english/dialog/alias7d_s.msg"] = "{100}{}{English instead}\n";
        fallout::MessageList list = {};
        CHECK(fallout::messageListInit(&list));
        CHECK(fallout::messageListLoadInLanguage(&list, "dialog\\alias7d_s.msg", "chs"));
        CHECK(getMessageText(&list, 100) == "\xB0\x7D");
        fallout::messageListFree(&list);
    }
    {
        resetEnv();
        fallout::settings.system.language = "cht";
        // Big5 "散開" = B4 B2 B6 7D (開 trail is 0x7D).
        gVirtualFiles["text/tchinese/dialog/alias7d_t.msg"] = "{100}{}{\xB4\xB2\xB6\x7D}\n";
        gVirtualFiles["text/english/dialog/alias7d_t.msg"] = "{100}{}{English instead}\n";
        fallout::MessageList list = {};
        CHECK(fallout::messageListInit(&list));
        CHECK(fallout::messageListLoadInLanguage(&list, "dialog\\alias7d_t.msg", "cht"));
        CHECK(getMessageText(&list, 100) == "\xB4\xB2\xB6\x7D");
        fallout::messageListFree(&list);
    }
}

} // namespace

int main(int argc, char** argv)
{
    const std::string ceDatRoot = (argc > 1 && argv[1][0] != '\0') ? argv[1] : "files/ce.dat";
    testRealCeMsgFiles(ceDatRoot);
    testSingleByteAndFallbackMerge();
    testGbkAndBig5CommentsAndTrailRanges();
    testUtf8ZeroRegressionAndBomPushback();
    testFallbackPathExtraction();
    testBoundaryConditionsAndLeakFreeFailure();
    CHECK(gOpenStreams.empty());
    printf("message_dbcs_test: all checks passed\n");
    return 0;
}
