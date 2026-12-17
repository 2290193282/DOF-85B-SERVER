#include "old_data/PVF/etc/emotion_type_tags.h"

#include "old_data/PVF/common/rdar_script.h"

#include <algorithm>
#include <string>

typedef char stOneEmotionData_Size_Must_Be_0x24[
    (sizeof(stOneEmotionData) == 0x24) ? 1 : -1];
typedef char stEmotionTypeTagsInfo_Size_Must_Be_0x24[
    (sizeof(stEmotionTypeTagsInfo) == 0x24) ? 1 : -1];
typedef char stSpecialEmotionData_Size_Must_Be_0x30[
    (sizeof(stSpecialEmotionData) == 0x30) ? 1 : -1];

namespace {

struct EmotionScriptToken {
    EmotionScriptToken() : type(DNF_TOK_ERROR), int_value(0), text() {}

    DNFLEX_TOKEN type;
    int int_value;
    std::string text;
};

EmotionScriptToken ReadEmotionToken() {
    EmotionScriptToken token;
    float float_value = 0.0f;
    token.type = ScanAll(&token.int_value, &float_value, &token.text);
    return token;
}

bool IsEmotionInteger(const EmotionScriptToken& token) {
    return token.type == DNF_TOK_DECIMAL ||
           token.type == DNF_TOK_HEXADECIMAL;
}

bool IsEmotionTag(const EmotionScriptToken& token, const char* expected) {
    return token.type == DNF_TOK_TYPE && token.text == expected;
}

bool ReadEmotionInteger(int* output) {
    const EmotionScriptToken token = ReadEmotionToken();
    if (output == 0 || !IsEmotionInteger(token)) {
        return false;
    }
    *output = token.int_value;
    return true;
}

bool ReadEmotionString(std::string* output) {
    const EmotionScriptToken token = ReadEmotionToken();
    if (output == 0 || token.type != DNF_TOK_STRING) {
        return false;
    }
    *output = token.text;
    return true;
}

bool ReadEmotionAliases(std::vector<std::string>* aliases) {
    while (1) {
        const EmotionScriptToken token = ReadEmotionToken();
        if (token.type != DNF_TOK_STRING) {
            return false;
        }
        if (token.text == "$END") {
            return !aliases->empty();
        }
        aliases->push_back(token.text);
    }
}

bool HasEmotionType(const std::vector<int>& values, int emotion_id) {
    return std::find(values.begin(), values.end(), emotion_id) != values.end();
}

bool ReadNormalEmotionRows(stEmotionTypeTagsInfo* info) {
    while (1) {
        const EmotionScriptToken first = ReadEmotionToken();
        if (IsEmotionTag(first, "[/EMOTION INFO]")) {
            return !info->emotion_data.empty();
        }
        if (!IsEmotionInteger(first) || first.int_value < 0 ||
            HasEmotionType(info->emotion_types, first.int_value)) {
            return false;
        }

        stOneEmotionData data;
        data.value_00 = first.int_value;
        int first_flag = 0;
        int second_flag = 0;
        int third_flag = 0;
        if (!ReadEmotionInteger(&data.value_04) || data.value_04 < 0 ||
            !ReadEmotionString(&data.value_08) ||
            !ReadEmotionString(&data.value_0c) ||
            !ReadEmotionInteger(&first_flag) || first_flag < 0 ||
            first_flag > 1 ||
            !ReadEmotionInteger(&second_flag) || second_flag < 0 ||
            second_flag > 1 ||
            !ReadEmotionInteger(&third_flag) || third_flag < 0 ||
            third_flag > 1 ||
            !ReadEmotionString(&data.value_14) ||
            !ReadEmotionAliases(&data.values_18)) {
            return false;
        }
        data.value_10 = first_flag != 0;
        data.value_11 = second_flag != 0;
        data.value_12 = third_flag != 0;
        info->emotion_types.push_back(data.value_00);
        info->emotion_data.push_back(data);
    }
}

bool ReadSpecialEmotionRows(stEmotionTypeTagsInfo* info) {
    while (1) {
        const EmotionScriptToken first = ReadEmotionToken();
        if (IsEmotionTag(first, "[/SPECIAL EMOTION INFO]")) {
            return !info->special_emotion_data.empty();
        }
        if (!IsEmotionInteger(first) || first.int_value < 0 ||
            info->findSpecialEmotionData(first.int_value) != 0) {
            return false;
        }

        stSpecialEmotionData data;
        data.emotion_id = first.int_value;
        if (!ReadEmotionInteger(&data.condition_value) ||
            data.condition_value < 0) {
            return false;
        }

        EmotionScriptToken token = ReadEmotionToken();
        while (IsEmotionInteger(token)) {
            data.condition_parameters.push_back(token.int_value);
            token = ReadEmotionToken();
        }
        if (data.condition_parameters.empty() ||
            token.type != DNF_TOK_STRING) {
            return false;
        }
        data.embossed_animation = token.text;
        int first_flag = 0;
        int second_flag = 0;
        if (!ReadEmotionString(&data.normal_animation) ||
            !ReadEmotionInteger(&first_flag) || first_flag < 0 ||
            first_flag > 1 ||
            !ReadEmotionInteger(&second_flag) || second_flag < 0 ||
            second_flag > 1 ||
            !ReadEmotionString(&data.display_name) ||
            !ReadEmotionAliases(&data.aliases)) {
            return false;
        }
        data.first_flag = first_flag != 0;
        data.second_flag = second_flag != 0;
        info->special_emotion_data.push_back(data);
    }
}

}  // namespace

// IDA_EA: 0x8370BB0
// IDA_NAME: _ZN16stOneEmotionDataD2Ev
// DEMANGLED: stOneEmotionData::~stOneEmotionData()
stOneEmotionData::~stOneEmotionData() {}

// IDA_EA: 0x891B560
// IDA_NAME: _ZN16stOneEmotionDataC2Ev
// DEMANGLED: stOneEmotionData::stOneEmotionData(void)
stOneEmotionData::stOneEmotionData()
    : value_08(), value_0c(), value_14(), values_18() {
    clear();
}

// IDA_EA: 0x891B61A
// IDA_NAME: _ZN16stOneEmotionData5clearEv
// DEMANGLED: stOneEmotionData::clear(void)
int stOneEmotionData::clear() {
    value_00 = 0;
    value_04 = 0;
    value_08.clear();
    value_0c.clear();
    value_10 = false;
    value_11 = false;
    value_12 = false;
    value_14.clear();
    values_18.clear();
    // The old function returns after vector::clear without assigning EAX.
#if !remake_verify
    return 0;
#endif
}

// IDA_EA: 0x892CE7C
// IDA_NAME: _ZN16stOneEmotionDataC2ERKS_
// DEMANGLED: stOneEmotionData::stOneEmotionData(stOneEmotionData const&)
stOneEmotionData::stOneEmotionData(const stOneEmotionData& other)
    : value_00(other.value_00),
      value_04(other.value_04),
      value_08(other.value_08),
      value_0c(other.value_0c),
      value_10(other.value_10),
      value_11(other.value_11),
      value_12(other.value_12),
      value_14(other.value_14),
      values_18(other.values_18) {}

// IDA_EA: 0x892CFFC
// IDA_NAME: _ZN16stOneEmotionDataaSERKS_
// DEMANGLED: stOneEmotionData::operator=(stOneEmotionData const&)
stOneEmotionData& stOneEmotionData::operator=(
    const stOneEmotionData& other) {
    value_00 = other.value_00;
    value_04 = other.value_04;
    value_08 = other.value_08;
    value_0c = other.value_0c;
    value_10 = other.value_10;
    value_11 = other.value_11;
    value_12 = other.value_12;
    value_14 = other.value_14;
    values_18 = other.values_18;
    return *this;
}

// IDA_EA: 0x8370C4C
// IDA_NAME: _ZN21stEmotionTypeTagsInfoC2Ev
// DEMANGLED: stEmotionTypeTagsInfo::stEmotionTypeTagsInfo(void)
stEmotionTypeTagsInfo::stEmotionTypeTagsInfo()
    : emotion_types(), emotion_data(), special_emotion_data() {
    clear();
}

// IDA_EA: 0x8370CB4
// IDA_NAME: _ZN21stEmotionTypeTagsInfoD2Ev
// DEMANGLED: stEmotionTypeTagsInfo::~stEmotionTypeTagsInfo()
stEmotionTypeTagsInfo::~stEmotionTypeTagsInfo() {}

// IDA_EA: 0x8370CFA
// IDA_NAME: _ZN21stEmotionTypeTagsInfo5clearEv
// DEMANGLED: stEmotionTypeTagsInfo::clear(void)
int stEmotionTypeTagsInfo::clear() {
    emotion_types.clear();
    emotion_data.clear();
    special_emotion_data.clear();
    // The old function returns after vector::clear without assigning EAX.
#if !remake_verify
    return 0;
#endif
}

stSpecialEmotionData::stSpecialEmotionData()
    : emotion_id(0),
      condition_value(0),
      condition_parameters(),
      embossed_animation(),
      normal_animation(),
      first_flag(false),
      second_flag(false),
      reserved_1e(),
      display_name(),
      aliases() {}

stSpecialEmotionData::~stSpecialEmotionData() {}

const stSpecialEmotionData* stEmotionTypeTagsInfo::findSpecialEmotionData(
    int emotion_id) const {
    for (std::vector<stSpecialEmotionData>::const_iterator it =
             special_emotion_data.begin();
         it != special_emotion_data.end(); ++it) {
        if (it->emotion_id == emotion_id) {
            return &*it;
        }
    }
    return 0;
}

// IDA_EA: 0x890DE85
// IDA_NAME: _Z27importEmotionTypeTagsScriptPKcP21stEmotionTypeTagsInfo
// DEMANGLED: importEmotionTypeTagsScript(char const*,stEmotionTypeTagsInfo *)
int importEmotionTypeTagsScript(const char* filename,
                                stEmotionTypeTagsInfo* info) {
    if (filename == 0 || info == 0 ||
        !loadRDARScriptFile("", filename)) {
        return 0;
    }

    info->clear();
    if (!IsEmotionTag(ReadEmotionToken(), "[EMOTION INFO]") ||
        !ReadNormalEmotionRows(info) ||
        !IsEmotionTag(ReadEmotionToken(), "[SPECIAL EMOTION INFO]") ||
        !ReadSpecialEmotionRows(info) ||
        ReadEmotionToken().type != DNF_TOK_EOF) {
        return 0;
    }
    return 1;
}
