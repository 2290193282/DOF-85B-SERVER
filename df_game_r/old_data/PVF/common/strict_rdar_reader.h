#ifndef OLDSRV_OLD_DATA_PVF_COMMON_STRICT_RDAR_READER_H_
#define OLDSRV_OLD_DATA_PVF_COMMON_STRICT_RDAR_READER_H_

#include "old_data/PVF/common/rdar_script.h"

#include <string>


namespace strict_rdar {

// Small token-level adapter for startup importers which must distinguish a
// real end-of-stream from a failed typed scan.  The legacy ScanType/ScanInt
// helpers both return their normal failure value at a section boundary, so a
// parser built only from those helpers can accidentally accept a truncated or
// newly extended PVF file.
struct Token {
    Token()
        : type(DNF_TOK_ERROR), integer_value(0), float_value(0.0f), text() {}

    DNFLEX_TOKEN type;
    int integer_value;
    float float_value;
    std::string text;
};

inline Token ReadToken() {
    Token token;
    token.type = ScanAll(&token.integer_value,
                         &token.float_value,
                         &token.text);
    return token;
}

inline bool IsInteger(const Token& token) {
    return token.type == DNF_TOK_DECIMAL ||
           token.type == DNF_TOK_HEXADECIMAL;
}

inline bool IsNumber(const Token& token) {
    return IsInteger(token) || token.type == DNF_TOK_FLOAT;
}

inline float NumberAsFloat(const Token& token) {
    return token.type == DNF_TOK_FLOAT
               ? token.float_value
               : static_cast<float>(token.integer_value);
}

inline bool ReadNumber(float* value) {
    if (value == 0) {
        return false;
    }
    const Token token = ReadToken();
    if (!IsNumber(token)) {
        return false;
    }
    *value = NumberAsFloat(token);
    return true;
}

inline bool ReadInteger(int* value) {
    if (value == 0) {
        return false;
    }
    const Token token = ReadToken();
    if (!IsInteger(token)) {
        return false;
    }
    *value = token.integer_value;
    return true;
}

inline bool ReadString(std::string* value) {
    if (value == 0) {
        return false;
    }
    const Token token = ReadToken();
    if (token.type != DNF_TOK_STRING) {
        return false;
    }
    *value = token.text;
    return true;
}

inline bool ReadType(const char* expected) {
    if (expected == 0) {
        return false;
    }
    const Token token = ReadToken();
    return token.type == DNF_TOK_TYPE && token.text == expected;
}

inline bool ReadEndOfFile() {
    return ReadToken().type == DNF_TOK_EOF;
}

}  // namespace strict_rdar

#endif  // OLDSRV_OLD_DATA_PVF_COMMON_STRICT_RDAR_READER_H_
