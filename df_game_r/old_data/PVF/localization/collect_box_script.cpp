#include "old_data/PVF/localization/collect_box_script.h"

#include "old_data/PVF/common/rdar_script.h"
#include "old_data/PVF/localization/collect_box_time_policy.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <string>
#include <vector>

namespace collect_box_script {
namespace {

enum TokenKind { kInteger, kString, kType };

struct Token {
    Token() : kind(kString), integer(0), text() {}
    TokenKind kind;
    int integer;
    std::string text;
};

struct Extension {
    Extension() : item_id(0u), days(0u), unlimited(false) {}
    uint32_t item_id;
    uint32_t days;
    bool unlimited;
};

struct Bead {
    Bead() : item_id(0u), enchant_type(0) {}
    uint32_t item_id;
    int enchant_type;
};

struct Config {
    Config()
        : box_id(0u), expiration(), extensions(), beads() {}
    uint8_t box_id;
    collect_box_time::Window expiration;
    std::vector<Extension> extensions;
    std::vector<Bead> beads;
};

typedef std::vector<Config> Catalog;

Catalog& Published() {
    static Catalog catalog;
    return catalog;
}

std::atomic<bool>& ReadyFlag() {
    static std::atomic<bool> ready(false);
    return ready;
}

void LowerAscii(std::string* value) {
    if (!value) return;
    for (size_t index = 0u; index < value->size(); ++index) {
        char& ch = (*value)[index];
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    }
}

class ScriptUnloadGuard {
public:
    ScriptUnloadGuard() {}
    ~ScriptUnloadGuard() { unloadRDARScriptFile(); }

private:
    ScriptUnloadGuard(const ScriptUnloadGuard&);
    ScriptUnloadGuard& operator=(const ScriptUnloadGuard&);
};

bool ReadTokens(const char* filename, std::vector<Token>* tokens) {
    if (!filename || !tokens || !loadRDARScriptFile("", filename)) {
        return false;
    }
    ScriptUnloadGuard unload;
    tokens->clear();
    while (1) {
        int integer = 0;
        float real = 0.0f;
        std::string text;
        const DNFLEX_TOKEN value = ScanAll(&integer, &real, &text);
        if (value == DNF_TOK_EOF) return true;
        Token token;
        if (value == DNF_TOK_DECIMAL || value == DNF_TOK_HEXADECIMAL) {
            if (integer < 0) return false;
            token.kind = kInteger;
            token.integer = integer;
        } else if (value == DNF_TOK_STRING) {
            token.kind = kString;
            token.text = text;
        } else if (value == DNF_TOK_TYPE) {
            token.kind = kType;
            token.text = text;
            LowerAscii(&token.text);
        } else {
            return false;
        }
        tokens->push_back(token);
    }
}

bool TakeInteger(const std::vector<Token>& tokens,
                 size_t* cursor,
                 uint32_t* value) {
    if (!cursor || !value || *cursor >= tokens.size() ||
        tokens[*cursor].kind != kInteger) {
        return false;
    }
    *value = static_cast<uint32_t>(tokens[*cursor].integer);
    ++*cursor;
    return true;
}

bool IsCalendarString(const std::string& value) {
    if (value.size() != 19u || value[4] != '-' || value[7] != '-' ||
        value[10] != ' ' || value[13] != ':' || value[16] != ':') {
        return false;
    }
    for (size_t index = 0u; index < value.size(); ++index) {
        if (index == 4u || index == 7u || index == 10u ||
            index == 13u || index == 16u) continue;
        if (value[index] < '0' || value[index] > '9') return false;
    }
    const int year = std::atoi(value.substr(0u, 4u).c_str());
    const int month = std::atoi(value.substr(5u, 2u).c_str());
    const int day = std::atoi(value.substr(8u, 2u).c_str());
    const int hour = std::atoi(value.substr(11u, 2u).c_str());
    const int minute = std::atoi(value.substr(14u, 2u).c_str());
    const int second = std::atoi(value.substr(17u, 2u).c_str());
    if (year < 1970 || year > 2038 || month < 1 || month > 12 ||
        hour > 23 || minute > 59 || second > 59) return false;
    static const int month_days[] =
        {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    const int maximum = month_days[month - 1] + (month == 2 && leap ? 1 : 0);
    return day > 0 && day <= maximum;
}

bool TakeExpiry(const std::vector<Token>& tokens,
                size_t* cursor,
                uint32_t* value) {
    if (!cursor || !value || *cursor >= tokens.size()) return false;
    const Token& token = tokens[*cursor];
    if (token.kind == kInteger) {
        return TakeInteger(tokens, cursor, value) && *value != 0u;
    }
    // CN has no separate DATE_TIME lexer token: packed date/time values are
    // STRINGs.  Keep the target client's shared local-time32 conversion.
    int32_t converted = 0;
    if (token.kind != kString || !IsCalendarString(token.text) ||
        !ParseUsableDateTime19ToTime32(token.text, &converted) || converted <= 0) {
        return false;
    }
    *value = static_cast<uint32_t>(converted);
    ++*cursor;
    return true;
}

bool TakeClosing(const std::vector<Token>& tokens,
                 size_t* cursor,
                 const char* closing) {
    if (!cursor || !closing || *cursor >= tokens.size() ||
        tokens[*cursor].kind != kType ||
        tokens[*cursor].text != closing) {
        return false;
    }
    ++*cursor;
    return true;
}

bool ParseExtensions(const std::vector<Token>& tokens,
                     size_t* cursor,
                     Config* config) {
    std::set<uint32_t> unique;
    while (*cursor < tokens.size() && tokens[*cursor].kind != kType) {
        uint32_t item_id = 0u;
        uint32_t days = 0u;
        if (!TakeInteger(tokens, cursor, &item_id) || item_id == 0u ||
            !TakeInteger(tokens, cursor, &days) ||
            !unique.insert(item_id).second) {
            return false;
        }
        Extension rule;
        rule.item_id = item_id;
        rule.days = days;
        rule.unlimited = days == 0u;
        config->extensions.push_back(rule);
    }
    return TakeClosing(tokens, cursor, "[/extend item]");
}

bool ParseBeads(const std::vector<Token>& tokens,
                size_t* cursor,
                Config* config) {
    uint32_t columns = 0u;
    uint32_t rows = 0u;
    if (!TakeInteger(tokens, cursor, &columns) || columns == 0u ||
        !TakeInteger(tokens, cursor, &rows) || rows == 0u ||
        columns > kMaximumBeadCount || rows > kMaximumBeadCount ||
        columns * rows > kMaximumBeadCount) {
        return false;
    }
    std::set<uint32_t> unique;
    while (*cursor < tokens.size() && tokens[*cursor].kind != kType) {
        uint32_t item_id = 0u;
        uint32_t enchant_type = 0u;
        if (!TakeInteger(tokens, cursor, &item_id) || item_id == 0u ||
            !TakeInteger(tokens, cursor, &enchant_type) ||
            enchant_type == 0u || !unique.insert(item_id).second) {
            return false;
        }
        Bead bead;
        bead.item_id = item_id;
        bead.enchant_type = static_cast<int>(enchant_type);
        config->beads.push_back(bead);
    }
    return config->beads.size() ==
               static_cast<size_t>(columns * rows) &&
           TakeClosing(tokens, cursor, "[/item position info]");
}

bool ParseBox(const std::vector<Token>& tokens, size_t* position,
              Config* config) {
    size_t cursor = *position;
    bool found_index = false;
    bool found_base = false;
    bool found_maximum = false;
    bool found_extensions = false;
    bool found_beads = false;
    bool found_end = false;
    while (cursor < tokens.size()) {
        if (tokens[cursor].kind != kType) return false;
        const std::string tag = tokens[cursor++].text;
        if (tag == "[/collect box info]") {
            found_end = true;
            break;
        }
        if (tag == "[index]") {
            uint32_t value = 0u;
            if (found_index || !TakeInteger(tokens, &cursor, &value) ||
                value == 0u || value > 255u) {
                return false;
            }
            config->box_id = static_cast<uint8_t>(value);
            found_index = true;
        } else if (tag == "[base expiration date]") {
            if (found_base ||
                !TakeExpiry(tokens, &cursor, &config->expiration.base)) {
                return false;
            }
            found_base = true;
        } else if (tag == "[max expiration date]") {
            if (found_maximum ||
                !TakeExpiry(tokens, &cursor, &config->expiration.maximum)) {
                return false;
            }
            found_maximum = true;
        } else if (tag == "[extend item]") {
            if (found_extensions ||
                !ParseExtensions(tokens, &cursor, config)) {
                return false;
            }
            found_extensions = true;
        } else if (tag == "[item position info]") {
            if (found_beads || !ParseBeads(tokens, &cursor, config)) {
                return false;
            }
            found_beads = true;
        } else {
            if (tag == "[collect box info]" || tag.compare(0u, 2u, "[/") == 0) {
                return false;
            }
            // UI-only scalar/list values belong to the client.  Keep the
            // server grammar bounded by consuming only until the next tag.
            while (cursor < tokens.size() && tokens[cursor].kind != kType) {
                ++cursor;
            }
        }
    }
    *position = cursor;
    return found_end && found_index && found_base &&
           found_maximum && found_extensions && found_beads &&
           config->expiration.maximum >= config->expiration.base;
}

bool ParseMain(Catalog* catalog) {
    std::vector<Token> tokens;
    if (!catalog ||
        !ReadTokens("localization/collectbox/collectboxinfo.etc", &tokens)) {
        return false;
    }
    std::set<uint8_t> unique;
    size_t cursor = 0u;
    while (cursor < tokens.size()) {
        Config config;
        if (tokens[cursor].kind != kType ||
            tokens[cursor++].text != "[collect box info]" ||
            !ParseBox(tokens, &cursor, &config) ||
            !unique.insert(config.box_id).second) return false;
        catalog->push_back(config);
    }
    return !catalog->empty();
}

bool ValidateBuffTypes(const Catalog& catalog) {
    std::vector<Token> tokens;
    if (!ReadTokens("localization/collectbox/collectboxbuffinfo.etc",
                    &tokens)) {
        return false;
    }
    std::set<int> available;
    size_t cursor = 0u;
    while (cursor < tokens.size()) {
        if (tokens[cursor].kind != kType ||
            tokens[cursor++].text != "[enchant info]") {
            return false;
        }
        uint32_t type = 0u;
        if (!TakeInteger(tokens, &cursor, &type) || type == 0u ||
            !available.insert(static_cast<int>(type)).second) {
            return false;
        }
        bool closed = false;
        while (cursor < tokens.size()) {
            if (tokens[cursor].kind == kType &&
                tokens[cursor].text == "[/enchant info]") {
                ++cursor;
                closed = true;
                break;
            }
            ++cursor;
        }
        if (!closed) return false;
    }
    for (size_t box_index = 0u; box_index < catalog.size(); ++box_index) {
        const Config& config = catalog[box_index];
        for (size_t index = 0u; index < config.beads.size(); ++index) {
            if (available.find(config.beads[index].enchant_type) ==
                available.end()) {
                return false;
            }
        }
    }
    return !available.empty();
}

const Config* FindBox(uint8_t box_id) {
    if (!ReadyFlag().load(std::memory_order_acquire)) return 0;
    const Catalog& catalog = Published();
    for (size_t index = 0u; index < catalog.size(); ++index) {
        if (catalog[index].box_id == box_id) return &catalog[index];
    }
    return 0;
}

}  // namespace

bool LoadConfig() {
    ReadyFlag().store(false, std::memory_order_relaxed);
    Catalog parsed;
    if (!ParseMain(&parsed)) {
        std::fprintf(stderr, "[COLLECTBOX_CONFIG] failed stage=box_catalog\n");
        return false;
    }
    if (!ValidateBuffTypes(parsed)) {
        std::fprintf(stderr, "[COLLECTBOX_CONFIG] failed stage=buff_references\n");
        return false;
    }
    Published() = parsed;
    ReadyFlag().store(true, std::memory_order_release);
    std::fprintf(stderr, "[COLLECTBOX_CONFIG] ready boxes=%u\n",
                 static_cast<unsigned int>(parsed.size()));
    return true;
}

bool IsReady() { return ReadyFlag().load(std::memory_order_acquire); }

bool HasBox(uint8_t box_id) { return FindBox(box_id) != 0; }

uint8_t DefaultBoxId() { return BoxIdAt(0u); }

unsigned int BoxCount() {
    return IsReady() ? static_cast<unsigned int>(Published().size()) : 0u;
}

uint8_t BoxIdAt(unsigned int index) {
    return IsReady() && index < Published().size()
               ? Published()[index].box_id : 0u;
}

unsigned int BeadCapacity(uint8_t box_id) {
    const Config* const config = FindBox(box_id);
    return config ? static_cast<unsigned int>(config->beads.size()) : 0u;
}

uint32_t BaseExpiry(uint8_t box_id) {
    const Config* const config = FindBox(box_id);
    return config ? config->expiration.base : 0u;
}

uint32_t MaximumExpiry(uint8_t box_id) {
    const Config* const config = FindBox(box_id);
    return config ? config->expiration.maximum : 0u;
}

bool IsRawExpiry(uint8_t box_id, uint32_t expiry_at) {
    const Config* const config = FindBox(box_id);
    return config && expiry_at >= config->expiration.base &&
           expiry_at <= config->expiration.maximum;
}

bool IsStoredExpiry(uint8_t box_id, uint32_t expiry_at) {
    const Config* const config = FindBox(box_id);
    return config && collect_box_time::IsStoredExpiry(config->expiration,
                                                     expiry_at);
}

bool IsBead(uint8_t box_id, uint32_t item_id) {
    const Config* const config = FindBox(box_id);
    if (!config) return false;
    const std::vector<Bead>& beads = config->beads;
    for (size_t index = 0u; index < beads.size(); ++index) {
        if (beads[index].item_id == item_id) return true;
    }
    return false;
}

bool IsExtension(uint8_t box_id, uint32_t item_id,
                 uint32_t* extension_days,
                 bool* unlimited) {
    const Config* const config = FindBox(box_id);
    if (!config) return false;
    const std::vector<Extension>& extensions = config->extensions;
    for (size_t index = 0u; index < extensions.size(); ++index) {
        if (extensions[index].item_id != item_id) continue;
        if (extension_days) *extension_days = extensions[index].days;
        if (unlimited) *unlimited = extensions[index].unlimited;
        return true;
    }
    return false;
}

uint32_t RemainingSeconds(uint8_t box_id, uint32_t expiry_at, uint32_t now) {
    const Config* const config = FindBox(box_id);
    return config ? collect_box_time::RemainingSeconds(
                        config->expiration, expiry_at, now) : 0u;
}

}  // namespace collect_box_script
