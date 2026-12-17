#include "old_game/appearance/avatar/dream_avatar_bind_catalog.h"
#include "common/config.h"

#include "old_data/PVF/common/rdar_script.h"

#include <atomic>
#include <set>

namespace dream_avatar_bind_catalog {
namespace {

const char* const kJobs[oldsrv::config::kCharacterJobCount] = {
    "[swordman]", "[fighter]", "[gunner]", "[mage]", "[priest]",
    "[at gunner]", "[thief]", "[at fighter]", "[at mage]",
    "[demonic swordman]", "[creator mage]", "[at swordman]", "[knight]"};
const char* const kParts[kPartCount] = {
    "hat", "hair", "face", "coat", "pants", "shoes", "neck", "belt"};
std::atomic<bool> g_ready(false);
Catalog g_catalog;


int NameIndex(const std::string& name, const char* const* names, int count) {
    for (int index = 0; index < count; ++index) {
        if (name == names[index]) return index;
    }
    return -1;
}


bool Take(const std::vector<Token>& tokens, size_t& cursor,
          Token::Kind kind, const char* text) {
    if (cursor >= tokens.size() || tokens[cursor].kind != kind ||
        tokens[cursor].text != text) return false;
    ++cursor;
    return true;
}


bool Integer(const std::vector<Token>& tokens, size_t& cursor, int& value) {
    if (cursor >= tokens.size() || tokens[cursor].kind != Token::kInteger ||
        tokens[cursor].integer < 0) return false;
    value = tokens[cursor++].integer;
    return true;
}


bool PartValues(const std::vector<Token>& tokens, size_t& cursor,
                int width, Catalog& parsed, const char* closing) {
    bool seen[kPartCount] = {false};
    for (int row = 0; row < kPartCount; ++row) {
        if (cursor >= tokens.size() || tokens[cursor].kind != Token::kString)
            return false;
        const int part = NameIndex(tokens[cursor++].text, kParts, kPartCount);
        if (part < 0 || seen[part]) return false;
        seen[part] = true;
        for (int column = 0; column < width; ++column) {
            int value = 0;
            if (!Integer(tokens, cursor, value)) return false;
            if (width == 1) parsed.goal_values[part] = value;
            else parsed.plus_values[part][column] = value;
        }
    }
    return Take(tokens, cursor, Token::kType, closing);
}


class Unload {
public:


    ~Unload() { unloadRDARScriptFile(); }


};


bool ReadTokens(std::vector<Token>& tokens) {
    if (!loadRDARScriptFile("Etc/", "chn_absolute_bind_cube.etc")) return false;
    Unload unload;
    for (;;) {
        int integer = 0;
        float real = 0.0f;
        std::string text;
        const DNFLEX_TOKEN type = ScanAll(&integer, &real, &text);
        if (type == DNF_TOK_EOF) return true;
        if (tokens.size() >= 4096u) return false;
        Token token;
        token.integer = integer;
        token.text = text;
        if (type == DNF_TOK_DECIMAL || type == DNF_TOK_HEXADECIMAL) {
            if (integer < 0) return false;
            token.kind = Token::kInteger;
        } else if (type == DNF_TOK_STRING || type == DNF_TOK_TYPE) {
            token.kind = type == DNF_TOK_TYPE ? Token::kType : Token::kString;
        } else {
            return false;
        }
        tokens.push_back(token);
    }
}

}  // namespace


Catalog::Catalog() {
    for (int job = 0; job < oldsrv::config::kCharacterJobCount; ++job) {
        for (int part = 0; part < kPartCount; ++part) results[job][part] = 0u;
    }
    for (int part = 0; part < kPartCount; ++part) {
        goal_values[part] = 0;
        for (int column = 0; column < 3; ++column) plus_values[part][column] = 0;
    }
}


bool Parse(const std::vector<Token>& tokens, Catalog* output) {
    if (!output || tokens.size() > 4096u) return false;
    Catalog parsed;
    size_t cursor = 0u;
    if (!Take(tokens, cursor, Token::kType, "[absolute bind plus value]") ||
        !PartValues(tokens, cursor, 3, parsed,
                    "[/absolute bind plus value]") ||
        !Take(tokens, cursor, Token::kType, "[output avatar goal value]") ||
        !PartValues(tokens, cursor, 1, parsed,
                    "[/output avatar goal value]") ||
        !Take(tokens, cursor, Token::kType, "[absolute bind cube]")) return false;
    int cube = -1;
    if (!Integer(tokens, cursor, cube) || cube != 0 ||
        !Take(tokens, cursor, Token::kType, "[absolute bind plus rare]"))
        return false;
    bool jobs_seen[oldsrv::config::kCharacterJobCount] = {false};
    for (int row = 0; row < oldsrv::config::kCharacterJobCount; ++row) {
        // Packed PVF job labels are string tokens, even though their text
        // looks like a bracketed section. Text exports can classify them as
        // types. Only the exact known job names are accepted below.
        if (cursor >= tokens.size() ||
            (tokens[cursor].kind != Token::kType &&
             tokens[cursor].kind != Token::kString))
            return false;
        const int job = NameIndex(tokens[cursor++].text, kJobs,
                                  oldsrv::config::kCharacterJobCount);
        if (job < 0 || jobs_seen[job]) return false;
        jobs_seen[job] = true;
        bool parts_seen[kPartCount] = {false};
        std::set<int> output_ids;
        for (int part_row = 0; part_row < kPartCount; ++part_row) {
            if (cursor >= tokens.size() || tokens[cursor].kind != Token::kString)
                return false;
            const int part = NameIndex(tokens[cursor++].text, kParts, kPartCount);
            int item_id = 0;
            if (part < 0 || parts_seen[part] ||
                !Integer(tokens, cursor, item_id) || item_id <= 0 ||
                !output_ids.insert(item_id).second) return false;
            parts_seen[part] = true;
            parsed.results[job][part] = static_cast<uint32_t>(item_id);
        }
    }
    if (!Take(tokens, cursor, Token::kType, "[/absolute bind plus rare]") ||
        !Take(tokens, cursor, Token::kType, "[/absolute bind cube]") ||
        cursor != tokens.size()) return false;
    for (int part = 0; part < kPartCount; ++part) {
        if (parsed.goal_values[part] <= 0) return false;
    }
    *output = parsed;
    return true;
}


bool Initialize() {
    if (g_ready.load(std::memory_order_acquire)) return true;
    try {
        std::vector<Token> tokens;
        Catalog parsed;
        if (!ReadTokens(tokens) || !Parse(tokens, &parsed)) return false;
        g_catalog = parsed;
        g_ready.store(true, std::memory_order_release);
        return true;
    } catch (...) {
        return false;
    }
}


const Catalog* Get() {
    return g_ready.load(std::memory_order_acquire) ? &g_catalog : 0;
}


bool FindResult(int job, uint32_t item_id, int* native_part) {
    const Catalog* const catalog = Get();
    if (!catalog || !native_part || item_id == 0u || job < 0 ||
        job >= oldsrv::config::kCharacterJobCount) return false;
    for (int part = 0; part < kPartCount; ++part) {
        if (catalog->results[job][part] == item_id) {
            *native_part = part;
            return true;
        }
    }
    return false;
}

}  // namespace dream_avatar_bind_catalog
