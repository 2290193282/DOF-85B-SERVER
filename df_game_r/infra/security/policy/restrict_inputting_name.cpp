#include "infra/security/policy/restrict_inputting_name.h"

#include "common/types/code_page.h"
#include "old_data/PVF/common/datamanager/rdar_script.h"
#include "old_data/PVF/common/datamanager/dnf_lex.h"

#include <algorithm>
#include <climits>
#include <stdint.h>
#include <cstring>
#include <string>

namespace restrict_inputting_name {

namespace {

bool ReadUtf8CodePoint(const unsigned char** cursor, uint32_t* output) {
    if (!cursor || !*cursor || !output || **cursor == 0u) {
        return false;
    }

    const unsigned char* source = *cursor;
    const unsigned char first = *source++;
    uint32_t value = 0u;
    unsigned int continuation_count = 0u;
    if (first <= 0x7fu) {
        value = first;
    } else if (first >= 0xc2u && first <= 0xdfu) {
        value = first & 0x1fu;
        continuation_count = 1u;
    } else if (first >= 0xe0u && first <= 0xefu) {
        value = first & 0x0fu;
        continuation_count = 2u;
    } else if (first >= 0xf0u && first <= 0xf4u) {
        value = first & 0x07u;
        continuation_count = 3u;
    } else {
        return false;
    }

    for (unsigned int index = 0u; index < continuation_count; ++index) {
        const unsigned char next = *source++;
        if (next < 0x80u || next > 0xbfu) {
            return false;
        }
        value = (value << 6u) | static_cast<uint32_t>(next & 0x3fu);
    }

    if ((continuation_count == 2u && value < 0x800u) ||
        (continuation_count == 3u && value < 0x10000u) ||
        value > 0x10ffffu || (value >= 0xd800u && value <= 0xdfffu)) {
        return false;
    }

    *cursor = source;
    *output = value;
    return true;
}

}  // namespace

bool RestrictInputtingNameData::isLoaded_ = false;
std::vector<std::pair<int, int> >
    RestrictInputtingNameData::unicodeRangeDataList_;

// IDA_EA: 0x8AC2ECA
// IDA_NAME: _ZN23restrict_inputting_name25RestrictInputtingNameData22importUnicodeRangeDataEPKcPSt6vectorISt4pairIiiESaIS5_EE
// DEMANGLED: restrict_inputting_name::RestrictInputtingNameData::importUnicodeRangeData(char const*,std::vector<std::pair<int,int>>*)
int RestrictInputtingNameData::importUnicodeRangeData(
    const char* filename,
    std::vector<std::pair<int, int> >* range_data) {
    if (!loadRDARScriptFile("etc\\", filename)) {
        return 0;
    }

    std::string token;
    while (ScanType(token, true) == 1) {
        if (token == "[allow unicode range]") {
            std::vector<std::pair<int, int> > parsed;
            while (true) {
                if (ScanType(token, true) != 1) {
                    return 0;
                }
                if (token == "[/allow unicode range]") {
                    break;
                }
                if (token == "[range]") {
                    int begin = 0;
                    int end = 0;
                    if (!ScanInt(&begin) || !ScanInt(&end)) {
                        return 0;
                    }
                    parsed.push_back(std::make_pair(begin, end));
                }
            }
            *range_data = parsed;
        }
    }

    return 0;
}

// IDA_EA: 0x8AC3168
// IDA_NAME: _ZN23restrict_inputting_name25RestrictInputtingNameDataC2Ev
// DEMANGLED: restrict_inputting_name::RestrictInputtingNameData::RestrictInputtingNameData(void)
RestrictInputtingNameData::RestrictInputtingNameData() {
    if (isLoaded_ != true) {
        isLoaded_ = importUnicodeRangeData(
            "RestrictNameUnicodeRangeTable.etc",
            &unicodeRangeDataList_) != 0;
    }
}

// IDA_EA: 0x8AC31A0
// IDA_NAME: _ZNK23restrict_inputting_name25RestrictInputtingNameData9isInRangeEw
// DEMANGLED: restrict_inputting_name::RestrictInputtingNameData::isInRange(wchar_t)const
int RestrictInputtingNameData::isInRange(wchar_t value) const {
    for (std::vector<std::pair<int, int> >::size_type index = 0;
         index < unicodeRangeDataList_.size(); ++index) {
        if (unicodeRangeDataList_[index].first <= value &&
            unicodeRangeDataList_[index].second >= value) {
            return 1;
        }
    }
    return 0;
}

// IDA_EA: 0x8AC321C
// IDA_NAME: _ZNK23restrict_inputting_name18IsNoneUnicodeRangeclEw
// DEMANGLED: restrict_inputting_name::IsNoneUnicodeRange::operator()(wchar_t)const
int IsNoneUnicodeRange::operator()(wchar_t value) const {
    return isInRange(value) ^ 1;
}

// IDA_EA: 0x8AC3240
// IDA_NAME: _ZN23restrict_inputting_name18IsNoneUnicodeRangeC2Ev
// DEMANGLED: restrict_inputting_name::IsNoneUnicodeRange::IsNoneUnicodeRange(void)
IsNoneUnicodeRange::IsNoneUnicodeRange() : RestrictInputtingNameData() {}

// IDA_EA: 0x8AC2D6C
// IDA_NAME: _ZN23restrict_inputting_name23isUtf8StrInUnicodeRangeEPKc
// DEMANGLED: restrict_inputting_name::isUtf8StrInUnicodeRange(char const*)
int isUtf8StrInUnicodeRange(const char* text) {
    if (!text) {
        return 0;
    }

    RestrictInputtingNameData range_data;
    const bool enforce_configured_ranges =
        !RestrictInputtingNameData::unicodeRangeDataList_.empty();
    const unsigned char* cursor =
        reinterpret_cast<const unsigned char*>(text);
    while (*cursor != 0u) {
        uint32_t code_point = 0u;
        if (!ReadUtf8CodePoint(&cursor, &code_point) ||
            code_point > static_cast<uint32_t>(WCHAR_MAX) ||
            (enforce_configured_ranges &&
             range_data.isInRange(static_cast<wchar_t>(code_point)) != 1)) {
            return 0;
        }
    }
    return 1;
}

int isClientStrInUnicodeRange(const char* text) {
    if (!text) {
        return 0;
    }
    const std::size_t input_length = std::strlen(text);
    std::vector<char> utf8(input_length * 3u + 1u, 0);
    if (CodePage::client2Database(
            const_cast<char*>(text), &utf8[0]) != 1) {
        return 0;
    }
    return isUtf8StrInUnicodeRange(&utf8[0]);
}

// IDA_EA: 0x8AC2DE4
// IDA_NAME: _ZN23restrict_inputting_name23isWideStrInUnicodeRangeEPKw
// DEMANGLED: restrict_inputting_name::isWideStrInUnicodeRange(wchar_t const*)
int isWideStrInUnicodeRange(const wchar_t* text) {
    IsNoneUnicodeRange is_none_unicode_range;
    const std::size_t length = ::wcslen(text);
    return std::any_of(text, text + length, is_none_unicode_range) == false;
}

}  // namespace restrict_inputting_name
