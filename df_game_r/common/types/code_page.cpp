#include "common/types/code_page.h"

#include "common/manager/dnff_lib.h"

#include <cctype>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <string>

namespace {

std::string gClientEncoding;
std::string gScriptEncoding;
std::string gDatabaseEncoding;
// DNF12 CN Etc/EtcParameter.etc carries raw [nation code] 1.  This is a
// configuration-owned schema discriminator, distinct from ISO country text
// and from Etc/ServerParameter.etc's independent nation field.
int gEtcParameterNationCode = 1;

bool EncodingEquals(const char* lhs, const char* rhs) {
    if (!lhs || !rhs) {
        return false;
    }
    while (*lhs && *rhs) {
        const unsigned char left = static_cast<unsigned char>(*lhs++);
        const unsigned char right = static_cast<unsigned char>(*rhs++);
        if (std::toupper(left) != std::toupper(right)) {
            return false;
        }
    }
    return *lhs == '\0' && *rhs == '\0';
}

bool SetChinaTextEncoding(std::string* target, const char* encoding) {
    if (target == 0 || encoding == 0 || encoding[0] == '\0') {
        return false;
    }
    if (EncodingEquals(encoding, "GBK") ||
        EncodingEquals(encoding, "CP936")) {
        *target = "GBK";
        return true;
    }
    return false;
}

bool SetUtf8DatabaseEncoding(std::string* target, const char* encoding) {
    if (target == 0 || encoding == 0 || encoding[0] == '\0') {
        return false;
    }
    if (EncodingEquals(encoding, "UTF-8") ||
        EncodingEquals(encoding, "UTF8")) {
        *target = "UTF-8";
        return true;
    }
    return false;
}

}  // namespace

// IDA_EA: 0x8108D88
// IDA_NAME: _ZN8CodePage12initCodePageEv
// DEMANGLED: CodePage::initCodePage(void)
int CodePage::initCodePage() {
    if (gClientEncoding.empty()) {
        // DNF12 CN client strings and the exported CHN PVF are CP936/GBK.
        // Environment values loaded before this call remain authoritative;
        // this is only the fail-safe default for the single target profile.
        gClientEncoding = "GBK";
    }
    if (gScriptEncoding.empty()) {
        gScriptEncoding = "GBK";
    }
    if (gDatabaseEncoding.empty()) {
        gDatabaseEncoding = "UTF-8";
    }
    return 1;
}

// PVF_EVIDENCE: target n_string.lst resolves all script namespaces through
// *.chn.str; target region profile selects CP936/GBK before script import.
// These setters only select conversion providers and do not own PVF state.
int CodePage::setClientEncoding(const char* encoding) {
    // The DNF12 production process owns one client ABI: Windows code page
    // 936.  Rejecting every other configured value prevents the old Taiwan
    // BIG5 profile from silently selecting a different packet layout.
    return SetChinaTextEncoding(&gClientEncoding, encoding) ? 1 : 0;
}

int CodePage::setScriptEncoding(const char* encoding) {
    return SetChinaTextEncoding(&gScriptEncoding, encoding) ? 1 : 0;
}

int CodePage::setDatabaseEncoding(const char* encoding) {
    return SetUtf8DatabaseEncoding(&gDatabaseEncoding, encoding) ? 1 : 0;
}

int CodePage::setEtcParameterNationCode(const char* value) {
    if (value == 0 || value[0] == '\0') {
        return 0;
    }
    errno = 0;
    char* end = 0;
    const long parsed = std::strtol(value, &end, 10);
    if (errno == ERANGE || end == value || *end != '\0' ||
        parsed < INT_MIN || parsed > INT_MAX) {
        return 0;
    }
    gEtcParameterNationCode = static_cast<int>(parsed);
    return 1;
}

int CodePage::expectedEtcParameterNationCode() {
    return gEtcParameterNationCode;
}

// IDA_EA: 0x8108DCC
// IDA_NAME: _ZN8CodePage6scriptEv
// DEMANGLED: CodePage::script(void)
const char* CodePage::script() {
    return gScriptEncoding.c_str();
}

// IDA_EA: 0x8108DE0
// IDA_NAME: _ZN8CodePage8databaseEv
// DEMANGLED: CodePage::database(void)
const char* CodePage::database() {
    return gDatabaseEncoding.c_str();
}

// IDA_EA: 0x8108DF4
// IDA_NAME: _ZN8CodePage6clientEv
// DEMANGLED: CodePage::client(void)
const char* CodePage::client() {
    return gClientEncoding.c_str();
}

// IDA_EA: 0x8108E08
// IDA_NAME: _ZN8CodePage15script2DatabaseEPcS0_
// DEMANGLED: CodePage::script2Database(char *,char *)
int CodePage::script2Database(char* input, char* outbuf) {
    if (gDatabaseEncoding.compare(gScriptEncoding) == 0) {
        return 1;
    }
    return DNFFLib::CharacSetSwitch(gScriptEncoding.c_str(),
                                    gDatabaseEncoding.c_str(),
                                    input,
                                    outbuf);
}

// IDA_EA: 0x8108E6D
// IDA_NAME: _ZN8CodePage15database2ScriptEPcS0_
// DEMANGLED: CodePage::database2Script(char *,char *)
int CodePage::database2Script(char* input, char* outbuf) {
    if (gDatabaseEncoding.compare(gScriptEncoding) == 0) {
        return 1;
    }
    return DNFFLib::CharacSetSwitch(gDatabaseEncoding.c_str(),
                                    gScriptEncoding.c_str(),
                                    input,
                                    outbuf);
}

// IDA_EA: 0x8108ED2
// IDA_NAME: _ZN8CodePage15client2DatabaseEPcS0_
// DEMANGLED: CodePage::client2Database(char *,char *)
int CodePage::client2Database(char* input, char* outbuf) {
    if (gDatabaseEncoding.compare(gClientEncoding) == 0) {
        return 1;
    }
    return DNFFLib::CharacSetSwitch(gClientEncoding.c_str(),
                                    gDatabaseEncoding.c_str(),
                                    input,
                                    outbuf);
}

// IDA_EA: 0x8108F37
// IDA_NAME: _ZN8CodePage15database2ClientEPcS0_
// DEMANGLED: CodePage::database2Client(char *,char *)
int CodePage::database2Client(char* input, char* outbuf) {
    if (gDatabaseEncoding.compare(gClientEncoding) == 0) {
        return 1;
    }
    return DNFFLib::CharacSetSwitch(gDatabaseEncoding.c_str(),
                                    gClientEncoding.c_str(),
                                    input,
                                    outbuf);
}
