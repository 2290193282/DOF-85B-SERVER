#include <string>
#include <cstring>
#include <cstdio>
#include <cerrno>
#include <iconv.h>

// Compile the actual imported function bodies without launching any service.
static std::string gClientEncoding;
static std::string gScriptEncoding;
static std::string gDatabaseEncoding;
class DNFFLib {
public:
    static bool CharacSetSwitch(const char*, const char*, char*, char*);
};
class CodePage {
public:
    static void initCodePage();
    static const char* client();
    static const char* script();
    static const char* database();
    static bool client2Database(char*, char*);
    static bool database2Client(char*, char*);
    static bool script2Database(char*, char*);
};
#include "DNFFunctionLib/CharacSetSwitch.inc"
#include "DNFFunctionLib/initCodePage.inc"
#include "DNFFunctionLib/client.inc"
#include "DNFFunctionLib/script.inc"
#include "DNFFunctionLib/database.inc"
#include "DNFFunctionLib/client2Database.inc"
#include "DNFFunctionLib/database2Client.inc"
#include "DNFFunctionLib/script2Database.inc"

int main() {
    CodePage::initCodePage();
    if (std::strcmp(CodePage::client(), "GBK") ||
        std::strcmp(CodePage::script(), "GBK") ||
        std::strcmp(CodePage::database(), "UTF-8")) return 1;
    // ASCII and GBK text "国服角色", independent of compiler literal charset.
    const char* samples[] = {"Player123", "\xB9\xFA\xB7\xFE\xBD\xC7\xC9\xAB"};
    const char* utf8[] = {"Player123", "\xE5\x9B\xBD\xE6\x9C\x8D\xE8\xA7\x92\xE8\x89\xB2"};
    for (unsigned i = 0; i < 2; ++i) {
        char source[256] = {}, database[768] = {}, back[2304] = {}, script[768] = {};
        std::strcpy(source, samples[i]);
        if (!CodePage::client2Database(source, database) ||
            std::strcmp(database, utf8[i]) ||
            !CodePage::database2Client(database, back) ||
            std::strcmp(back, samples[i]) ||
            !CodePage::script2Database(source, script) ||
            std::strcmp(script, database)) return 2;
    }
    std::puts("PASS: client/script GBK; database UTF-8; ASCII/Chinese round trips");
    return 0;
}
