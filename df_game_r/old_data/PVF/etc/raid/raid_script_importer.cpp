#include "old_data/PVF/etc/raid/raid_script_importer.h"

#include "old_data/PVF/common/dnf_lex.h"
#include "old_data/PVF/common/rdar_script.h"
#include "old_data/PVF/etc/raid/raid_script_validation.h"

#include <cerrno>
#include <climits>
#include <cstddef>
#include <cstdlib>
#include <iomanip>
#include <limits>
#include <new>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace raid {
namespace {

const int kMaximumRaidDocumentBytes = 4 * 1024 * 1024;
const unsigned long long kMaximumRaidImportBytes = 8ull * 1024ull * 1024ull;
const std::size_t kMaximumRaidTokens = 65536u;
const std::size_t kMaximumTokenTextBytes = 4096u;
const std::size_t kMaximumPhases = 64u;
const std::size_t kMaximumDungeons = 512u;
const std::size_t kMaximumRankConditions = 512u;
const std::size_t kMaximumRewards = 512u;
const std::size_t kMaximumOperations = 8192u;
const std::size_t kMaximumOperationArguments = 64u;
const std::size_t kMaximumBlockValues = 4096u;

struct ImportBudget {
    unsigned long long loaded_bytes;
    unsigned long long decoded_text_bytes;
    std::size_t tokens;
    bool failed;

    ImportBudget()
        : loaded_bytes(0u), decoded_text_bytes(0u), tokens(0u), failed(false) {}
};

static __thread ImportBudget* g_active_import_budget = 0;

class ImportBudgetScope {
public:
    explicit ImportBudgetScope(ImportBudget* budget)
        : previous_(g_active_import_budget) {
        g_active_import_budget = budget;
    }

    ~ImportBudgetScope() { g_active_import_budget = previous_; }

private:
    ImportBudget* previous_;

    ImportBudgetScope(const ImportBudgetScope&);
    ImportBudgetScope& operator=(const ImportBudgetScope&);
};

bool LoadRaidStream(const TCHAR* dir,
                    const TCHAR* filename,
                    DNFLex::stream_data_t* stream_data) {
    if (!dir || *dir != '\0' || !filename || !stream_data ||
        !ValidateRaidPvfPath(filename) ||
        !g_active_import_budget || g_active_import_budget->failed) {
        return false;
    }
    if (g_active_import_budget->loaded_bytes >= kMaximumRaidImportBytes) {
        g_active_import_budget->failed = true;
        return false;
    }
    const unsigned long long remaining =
        kMaximumRaidImportBytes - g_active_import_budget->loaded_bytes;
    const uint32_t maximum_stream_size = static_cast<uint32_t>(
        remaining < static_cast<unsigned long long>(kMaximumRaidDocumentBytes)
            ? remaining
            : static_cast<unsigned long long>(kMaximumRaidDocumentBytes));
    const bool loaded =
        UseScriptPack()
            ? LoadStreamFromPackLimited(dir, filename, stream_data,
                                        maximum_stream_size)
            : LoadStreamFromPlain(dir, filename, stream_data);
    if (!loaded) {
        return false;
    }
    if (stream_data->size == 0u ||
        stream_data->size > maximum_stream_size) {
        stream_data->destroy();
        g_active_import_budget->failed = true;
        return false;
    }
    g_active_import_budget->loaded_bytes += stream_data->size;
    return true;
}

struct ScriptToken {
    DNFLEX_TOKEN kind;
    int int_value;
    float float_value;
    std::string text;
    std::string normal_lexer_raw;
};

class TokenReader {
public:
    TokenReader(DNFLexWrapper* lexer, ImportBudget* budget)
        : lexer_(lexer), budget_(budget), has_peek_(false), peek_() {}

    bool Peek(ScriptToken* token) {
        if (!token) {
            return false;
        }
        if (!has_peek_) {
            if (!ReadFromLexer(&peek_)) {
                return false;
            }
            has_peek_ = true;
        }
        *token = peek_;
        return true;
    }

    bool Next(ScriptToken* token) {
        if (!token) {
            return false;
        }
        if (has_peek_) {
            *token = peek_;
            has_peek_ = false;
            return true;
        }
        return ReadFromLexer(token);
    }

private:
    bool ReadFromLexer(ScriptToken* token) {
        if (!lexer_ || !budget_ || budget_->failed ||
            budget_->tokens >= kMaximumRaidTokens) {
            if (budget_) {
                budget_->failed = true;
            }
            return false;
        }
        ++budget_->tokens;
        token->int_value = 0;
        token->float_value = 0.0f;
        token->text.clear();
        token->normal_lexer_raw.clear();
        token->kind = lexer_->getToken();
        const bool normal =
            lexer_->getLexType() == DNFLexWrapper::LEX_TYPE_NORMAL;
        // Read normal-mode integer lexemes before conversion. This avoids the
        // legacy signed decimal accumulator for UINT32_RAW values such as
        // 4294967295. Compiled mode already exposes the stored 32-bit pattern.
        const bool integer_kind = token->kind == DNF_TOK_DECIMAL ||
                                  token->kind == DNF_TOK_HEXADECIMAL;
        if (normal && integer_kind) {
            token->normal_lexer_raw =
                lexer_->getLastTokenDataAsString();
        }
        if (integer_kind) {
            if (!normal) {
                token->int_value = token->kind == DNF_TOK_HEXADECIMAL
                                       ? lexer_->getHexDecimal()
                                       : lexer_->getDecimal();
            }
        } else if (token->kind == DNF_TOK_FLOAT) {
            token->float_value = lexer_->getFloat();
            if (normal) {
                token->normal_lexer_raw =
                    lexer_->getLastTokenDataAsString();
            }
        } else if (token->kind == DNF_TOK_STRING) {
            const char* value = lexer_->getString();
            token->text = value ? value : "";
        } else if (token->kind == DNF_TOK_TYPE) {
            const char* value = lexer_->getType();
            token->text = value ? value : "";
        } else if (token->kind == DNF_TOK_CUSTOM_DATA) {
            const char* value = lexer_->getCustomData();
            token->text = value ? value : "";
        } else if (token->kind != DNF_TOK_EOF &&
                   token->kind != DNF_TOK_ERROR) {
            return false;
        }
        if (token->text.size() > kMaximumTokenTextBytes ||
            token->normal_lexer_raw.size() > kMaximumTokenTextBytes) {
            budget_->failed = true;
            return false;
        }
        const unsigned long long token_text_bytes =
            static_cast<unsigned long long>(token->text.size()) +
            static_cast<unsigned long long>(token->normal_lexer_raw.size());
        if (budget_->decoded_text_bytes >
            kMaximumRaidImportBytes - token_text_bytes) {
            budget_->failed = true;
            return false;
        }
        budget_->decoded_text_bytes += token_text_bytes;
        return true;
    }

    DNFLexWrapper* lexer_;
    ImportBudget* budget_;
    bool has_peek_;
    ScriptToken peek_;

    TokenReader(const TokenReader&);
    TokenReader& operator=(const TokenReader&);
};

class ScriptFileScope {
public:
    ScriptFileScope() : lexer_(), loaded_(false) {
        lexer_.SetHandler(isDbcsLead, LexerOutput, LexerError, LoadRaidStream);
        ScriptStringManager* string_manager =
            g_dnfLex.compiledDnfLex().getStringManager();
        lexer_.compiledDnfLex().destroy();
        lexer_.compiledDnfLex().create(false);
        lexer_.compiledDnfLex().setStringManager(string_manager, false);
    }

    ~ScriptFileScope() {
        if (loaded_) {
            lexer_.closeInputStream();
        }
    }

    bool Load(const char* filename) {
        if (!filename || !g_active_import_budget ||
            g_active_import_budget->failed ||
            !ValidateRaidPvfPath(filename)) {
            return false;
        }
        loaded_ = lexer_.switchInputStream("", filename, 0);
        if (loaded_) {
            const int input_size = lexer_.getInputStreamSize();
            if (input_size <= 0 || input_size > kMaximumRaidDocumentBytes) {
                lexer_.closeInputStream();
                loaded_ = false;
            }
        }
        return loaded_;
    }

    DNFLexWrapper* lexer() { return &lexer_; }

private:
    DNFLexWrapper lexer_;
    bool loaded_;

    ScriptFileScope(const ScriptFileScope&);
    ScriptFileScope& operator=(const ScriptFileScope&);
};

bool IsTagToken(DNFLEX_TOKEN kind) {
    // Grammar structure is expressed only by TYPE. CUSTOM_DATA, CONNECTOR and
    // INCLUDE are not silently promoted into structural or operation tags.
    return kind == DNF_TOK_TYPE;
}

bool IsIntegerToken(DNFLEX_TOKEN kind) {
    return kind == DNF_TOK_DECIMAL || kind == DNF_TOK_HEXADECIMAL;
}

bool ReadTag(TokenReader* reader, std::string* tag) {
    ScriptToken token;
    if (!reader || !tag || !reader->Next(&token) ||
        !IsTagToken(token.kind) || token.text.size() < 2u ||
        token.text[0] != '[' || token.text[token.text.size() - 1u] != ']') {
        return false;
    }
    *tag = token.text;
    return true;
}

bool ParseSignedText(const std::string& text, int base, int32_t* value) {
    if (!value || text.empty()) {
        return false;
    }
    errno = 0;
    char* end = 0;
    const long long parsed = ::strtoll(text.c_str(), &end, base);
    if (errno == ERANGE || end == text.c_str() || !end || *end != '\0' ||
        parsed < std::numeric_limits<int32_t>::min() ||
        parsed > std::numeric_limits<int32_t>::max()) {
        return false;
    }
    *value = static_cast<int32_t>(parsed);
    return true;
}

bool ParseUnsignedText(const std::string& text, int base, uint32_t* value) {
    if (!value || text.empty() || text[0] == '-') {
        return false;
    }
    errno = 0;
    char* end = 0;
    const unsigned long long parsed = ::strtoull(text.c_str(), &end, base);
    if (errno == ERANGE || end == text.c_str() || !end || *end != '\0' ||
        parsed > std::numeric_limits<uint32_t>::max()) {
        return false;
    }
    *value = static_cast<uint32_t>(parsed);
    return true;
}

bool ConvertInt32(const ScriptToken& token, int32_t* value) {
    if (!value || !IsIntegerToken(token.kind)) {
        return false;
    }
    if (!token.normal_lexer_raw.empty()) {
        return ParseSignedText(token.normal_lexer_raw,
                               token.kind == DNF_TOK_HEXADECIMAL ? 16 : 10,
                               value);
    }
    *value = static_cast<int32_t>(token.int_value);
    return true;
}

bool ConvertUInt32(const ScriptToken& token, uint32_t* value) {
    if (!value || !IsIntegerToken(token.kind)) {
        return false;
    }
    if (!token.normal_lexer_raw.empty()) {
        return ParseUnsignedText(token.normal_lexer_raw,
                                 token.kind == DNF_TOK_HEXADECIMAL ? 16 : 10,
                                 value);
    }
    // Compiled PVF represents the complete 32-bit word in the lexer's signed
    // integer slot. The cast is deliberate and preserves values such as
    // 4294967295 without signed arithmetic.
    *value = static_cast<uint32_t>(token.int_value);
    return true;
}

bool ReadInt32(TokenReader* reader, int32_t* value) {
    ScriptToken token;
    return reader && reader->Next(&token) && ConvertInt32(token, value);
}

bool ReadUInt32(TokenReader* reader, uint32_t* value) {
    ScriptToken token;
    return reader && reader->Next(&token) && ConvertUInt32(token, value);
}

bool ReadString(TokenReader* reader, std::string* value) {
    ScriptToken token;
    if (!reader || !value || !reader->Next(&token) ||
        token.kind != DNF_TOK_STRING || token.text.empty()) {
        return false;
    }
    *value = token.text;
    return true;
}

bool ReadStringOrSymbol(TokenReader* reader, std::string* value) {
    ScriptToken token;
    if (!reader || !value || !reader->Next(&token) ||
        (token.kind != DNF_TOK_STRING &&
         token.kind != DNF_TOK_CUSTOM_DATA) ||
        token.text.empty()) {
        return false;
    }
    *value = token.text;
    return true;
}

std::string CanonicalRawArgument(const ScriptToken& token) {
    if (token.kind == DNF_TOK_STRING ||
        token.kind == DNF_TOK_CUSTOM_DATA) {
        return token.text;
    }
    if (!token.normal_lexer_raw.empty()) {
        return token.normal_lexer_raw;
    }
    std::ostringstream stream;
    if (token.kind == DNF_TOK_FLOAT) {
        // max_digits10 was added in C++11.  digits10 + 3 is the established
        // C++98 round-trip precision for the target IEEE-754 float runtime.
        stream << std::setprecision(std::numeric_limits<float>::digits10 + 3)
               << token.float_value;
    } else if (token.kind == DNF_TOK_HEXADECIMAL) {
        stream << "0x" << std::hex << std::uppercase
               << static_cast<uint32_t>(token.int_value);
    } else {
        stream << token.int_value;
    }
    return stream.str();
}

bool IsScalarArgument(const ScriptToken& token) {
    return IsIntegerToken(token.kind) || token.kind == DNF_TOK_FLOAT ||
           token.kind == DNF_TOK_STRING ||
           token.kind == DNF_TOK_CUSTOM_DATA;
}

bool MarkOnce(uint32_t* seen, uint32_t bit) {
    if (!seen || (*seen & bit) != 0u) {
        return false;
    }
    *seen |= bit;
    return true;
}

std::string StripTag(const std::string& tag) {
    if (tag.size() >= 2 && tag[0] == '[' && tag[tag.size() - 1] == ']') {
        return tag.substr(1, tag.size() - 2);
    }
    return tag;
}

bool IsClosingTag(const std::string& tag) {
    return tag.size() >= 3 && tag[0] == '[' && tag[1] == '/';
}

bool IsReservedStructuralTag(const std::string& tag) {
    static const char* const tags[] = {
        "[PHASE MAX]", "[RAID MEMBER MAX]",
        "[RAID START MINIMUM MEMBER]", "[WAITING ROOM]",
        "[WAITING ROOM NPC]", "[DISCONN MEMBER WAIT TIME]",
        "[START DELAY TIME]", "[PHASE TIME OVER]",
        "[PHASE BREAK TIME]", "[ENTRY COST]", "[/ENTRY COST]",
        "[PHASE]", "[/PHASE]", "[WORLD MAP]", "[PHASE NAME]",
        "[TITLE IMG]", "[CONDITION FOR RANK]",
        "[/CONDITION FOR RANK]", "[DEAD COUNT]",
        "[CLEAR REWARD ITEM]", "[/CLEAR REWARD ITEM]",
        "[STATE REWARD]", "[DUNGEON INFO]", "[/DUNGEON INFO]",
        "[INDEX]", "[INIT STATE]", "[PARTY MEMBER MAX]",
        "[PARTY MAX]", "[HP INFO]", "[TRIGGER]", "[/TRIGGER]",
        "[BEHAVIOR]", "[/BEHAVIOR]", "[SCREEN POS]",
        "[VIDEO POS]", "[DUNGEON POS]", "[/DUNGEON POS]",
        "[DUNGEON INDEX]", "[/DUNGEON INDEX]",
    };
    for (std::size_t index = 0; index < sizeof(tags) / sizeof(tags[0]);
         ++index) {
        if (tag == tags[index]) {
            return true;
        }
    }
    return false;
}

struct OperationRule {
    const char* tag;
    bool trigger;
    int minimum_arguments;
    int maximum_arguments;
};

static const OperationRule kOperationRules[] = {
    {"1PHASE FAIL", false, 1, 1},
    {"1PHASE SUCCESS", false, 1, 1},
    {"213 DGN HP", false, 1, 1},
    {"215 DGN HP", false, 1, 1},
    {"218 DGN HP", false, 1, 1},
    {"221 HATCHERY FAIL", false, 1, 1},
    {"222 HATCHERY FAIL", false, 1, 1},
    {"223 HATCHERY FAIL", false, 1, 1},
    {"224 HATCHERY FAIL", false, 1, 1},
    {"2PHASE INIT", false, 1, 1},
    {"BLACK VOLCANO BARRIER", false, 1, 1},
    {"CLEAR PHASE", false, 0, 0},
    {"DGN SMOKE OPEN", false, 1, 1},
    {"KILL ALL CHARACTER", false, 1, 1},
    {"METEO PASSIVE CREATE", false, 1, 1},
    {"MOVIE BARRIER BREAK", false, 1, 1},
    {"MOVIE BARRIER RECOVER", false, 1, 1},
    {"MOVIE HATCHERY OPEN", false, 1, 1},
    {"MOVIE NAVIGUN FAIL", false, 1, 1},
    {"MOVIE NAVIGUN ON", false, 1, 1},
    {"MOVIE NAVIGUN SUCCESS", false, 1, 1},
    {"MOVIE SMOKE IN", false, 1, 1},
    {"MOVIE SMOKE OUT", false, 1, 1},
    {"RESERVE DUNGEON STATE", false, 3, 3},
    {"RESET TIMER", false, 2, 2},
    {"SET", false, 0, 0},
    {"SET DUNGEON STATE", false, 2, 2},
    {"SET TIMER", false, 3, 3},
    {"SMOKE PASSIVE CREATE", false, 1, 1},
    {"1PHASE FAIL", true, 0, 1},
    {"1PHASE SUCCESS", true, 0, 1},
    {"2PHASE INIT", true, 1, 1},
    {"BLACK VOLCANO BARRIER", true, 0, 1},
    {"CHECK DUNGEON STATE", true, 2, 2},
    {"CHECK TIMER END", true, 2, 2},
    {"DGN SMOKE OPEN", true, 1, 1},
    {"IF", true, 0, 0},
    {"MOVIE HATCHERY OPEN", true, 1, 1},
    {"ON CHANGE DUNGEON STATE", true, 1, 1},
    {"ON CHANGE SYMBOL", true, 0, 0},
};

const OperationRule* FindOperationRule(const std::string& tag,
                                       bool trigger) {
    for (std::size_t index = 0;
         index < sizeof(kOperationRules) / sizeof(kOperationRules[0]);
         ++index) {
        if (tag == kOperationRules[index].tag &&
            trigger == kOperationRules[index].trigger) {
            return &kOperationRules[index];
        }
    }
    return 0;
}

bool IsKnownInOtherContainer(const std::string& tag, bool trigger) {
    for (std::size_t index = 0;
         index < sizeof(kOperationRules) / sizeof(kOperationRules[0]);
         ++index) {
        if (tag == kOperationRules[index].tag &&
            trigger != kOperationRules[index].trigger) {
            return true;
        }
    }
    return false;
}

bool ParseOperationBlock(TokenReader* reader,
                         bool trigger,
                         int32_t block_index,
                         std::vector<RaidOperation>* destination) {
    if (!reader || !destination) {
        return false;
    }
    const std::string expected_close =
        trigger ? "[/TRIGGER]" : "[/BEHAVIOR]";
    int32_t ordinal = 0;
    for (;;) {
        std::string tag;
        if (!ReadTag(reader, &tag)) {
            return false;
        }
        if (tag == expected_close) {
            return ordinal > 0;
        }
        if (IsClosingTag(tag) || IsReservedStructuralTag(tag)) {
            return false;
        }

        RaidOperation operation = RaidOperation();
        operation.block_index = block_index;
        operation.operation_ordinal = ordinal;
        operation.operation_tag = StripTag(tag);
        if (operation.operation_tag.empty()) {
            return false;
        }

        for (;;) {
            ScriptToken token;
            if (!reader->Peek(&token)) {
                return false;
            }
            if (token.kind == DNF_TOK_EOF || token.kind == DNF_TOK_ERROR) {
                return false;
            }
            if (IsTagToken(token.kind)) {
                break;
            }
            if (!IsScalarArgument(token) || !reader->Next(&token)) {
                return false;
            }
            if (operation.raw_arguments.size() >=
                kMaximumOperationArguments) {
                return false;
            }
            operation.raw_arguments.push_back(CanonicalRawArgument(token));
        }

        const OperationRule* rule =
            FindOperationRule(operation.operation_tag, trigger);
        if (!rule && IsKnownInOtherContainer(operation.operation_tag,
                                             trigger)) {
            return false;
        }
        if (rule &&
            (static_cast<int>(operation.raw_arguments.size()) <
                 rule->minimum_arguments ||
             static_cast<int>(operation.raw_arguments.size()) >
                 rule->maximum_arguments)) {
            return false;
        }

        if (destination->size() >= kMaximumOperations) {
            return false;
        }
        destination->push_back(operation);
        ++ordinal;
    }
}

bool ParseRankCondition(TokenReader* reader,
                        std::vector<RaidRankCondition>* destination) {
    if (!reader || !destination) {
        return false;
    }
    int count = 0;
    for (;;) {
        std::string tag;
        if (!ReadTag(reader, &tag)) {
            return false;
        }
        if (tag == "[/CONDITION FOR RANK]") {
            return count > 0;
        }
        if (tag != "[DEAD COUNT]") {
            return false;
        }
        RaidRankCondition condition = RaidRankCondition();
        for (int index = 0; index < kRankConditionValueCount; ++index) {
            if (!ReadInt32(reader, &condition.values[index])) {
                return false;
            }
        }
        if (destination->size() >= kMaximumRankConditions) {
            return false;
        }
        destination->push_back(condition);
        ++count;
    }
}

bool ParseClearReward(TokenReader* reader,
                      std::vector<RaidRewardEntry>* destination) {
    if (!reader || !destination) {
        return false;
    }
    int count = 0;
    for (;;) {
        std::string tag;
        if (!ReadTag(reader, &tag)) {
            return false;
        }
        if (tag == "[/CLEAR REWARD ITEM]") {
            return count > 0;
        }
        if (tag != "[STATE REWARD]") {
            return false;
        }
        RaidRewardEntry reward = RaidRewardEntry();
        if (!ReadString(reader, &reward.reward_kind)) {
            return false;
        }
        for (int index = 0; index < kRewardValueCount; ++index) {
            if (!ReadUInt32(reader, &reward.values[index])) {
                return false;
            }
        }
        if (destination->size() >= kMaximumRewards) {
            return false;
        }
        destination->push_back(reward);
        ++count;
    }
}

bool ParseDungeonInfo(TokenReader* reader, RaidDungeonInfo* dungeon) {
    if (!reader || !dungeon) {
        return false;
    }
    *dungeon = RaidDungeonInfo();
    uint32_t seen = 0u;
    enum {
        kSeenIndex = 1u << 0,
        kSeenInitialState = 1u << 1,
        kSeenPartyMemberMax = 1u << 2,
        kSeenPartyMax = 1u << 3,
        kSeenHpInfo = 1u << 4,
    };
    const uint32_t required =
        kSeenIndex | kSeenInitialState | kSeenPartyMax | kSeenHpInfo;

    for (;;) {
        std::string tag;
        if (!ReadTag(reader, &tag)) {
            return false;
        }
        if (tag == "[/DUNGEON INFO]") {
            return (seen & required) == required;
        }
        if (tag == "[INDEX]") {
            if (!MarkOnce(&seen, kSeenIndex) ||
                !ReadInt32(reader, &dungeon->index)) {
                return false;
            }
        } else if (tag == "[INIT STATE]") {
            if (!MarkOnce(&seen, kSeenInitialState) ||
                !ReadStringOrSymbol(reader, &dungeon->initial_state)) {
                return false;
            }
        } else if (tag == "[PARTY MEMBER MAX]") {
            if (!MarkOnce(&seen, kSeenPartyMemberMax) ||
                !ReadInt32(reader, &dungeon->party_member_max.value)) {
                return false;
            }
            dungeon->party_member_max.present = true;
        } else if (tag == "[PARTY MAX]") {
            if (!MarkOnce(&seen, kSeenPartyMax) ||
                !ReadInt32(reader, &dungeon->party_max)) {
                return false;
            }
        } else if (tag == "[HP INFO]") {
            std::string hp_tag;
            if (!MarkOnce(&seen, kSeenHpInfo) ||
                !ReadTag(reader, &hp_tag) || IsClosingTag(hp_tag) ||
                IsReservedStructuralTag(hp_tag) ||
                !ReadInt32(reader, &dungeon->hp_value)) {
                return false;
            }
            dungeon->hp_symbol = StripTag(hp_tag);
            if (dungeon->hp_symbol.empty()) {
                return false;
            }
        } else {
            return false;
        }
    }
}

bool ParsePhase(TokenReader* reader, RaidPhase* phase) {
    if (!reader || !phase) {
        return false;
    }
    *phase = RaidPhase();
    uint32_t seen = 0u;
    enum {
        kSeenWorldMap = 1u << 0,
        kSeenPhaseName = 1u << 1,
        kSeenTitleImage = 1u << 2,
        kSeenRank = 1u << 3,
        kSeenReward = 1u << 4,
    };
    const uint32_t required = kSeenPhaseName | kSeenTitleImage;
    int32_t transition_index = 0;

    for (;;) {
        std::string tag;
        if (!ReadTag(reader, &tag)) {
            return false;
        }
        if (tag == "[/PHASE]") {
            return (seen & required) == required && !phase->dungeons.empty();
        }
        if (tag == "[WORLD MAP]") {
            if (!MarkOnce(&seen, kSeenWorldMap) ||
                !ReadInt32(reader, &phase->world_map.value)) {
                return false;
            }
            phase->world_map.present = true;
        } else if (tag == "[PHASE NAME]") {
            if (!MarkOnce(&seen, kSeenPhaseName) ||
                !ReadString(reader, &phase->phase_name)) {
                return false;
            }
        } else if (tag == "[TITLE IMG]") {
            if (!MarkOnce(&seen, kSeenTitleImage) ||
                !ReadString(reader, &phase->title_image_path) ||
                !ReadInt32(reader, &phase->title_image_value)) {
                return false;
            }
        } else if (tag == "[CONDITION FOR RANK]") {
            if (!MarkOnce(&seen, kSeenRank) ||
                !ParseRankCondition(reader, &phase->rank_conditions)) {
                return false;
            }
        } else if (tag == "[CLEAR REWARD ITEM]") {
            if (!MarkOnce(&seen, kSeenReward) ||
                !ParseClearReward(reader, &phase->clear_reward_entries)) {
                return false;
            }
        } else if (tag == "[DUNGEON INFO]") {
            RaidDungeonInfo dungeon = RaidDungeonInfo();
            if (phase->dungeons.size() >= kMaximumDungeons ||
                !ParseDungeonInfo(reader, &dungeon)) {
                return false;
            }
            phase->dungeons.push_back(dungeon);
        } else if (tag == "[TRIGGER]") {
            if (!ParseOperationBlock(reader,
                                     true,
                                     transition_index,
                                     &phase->triggers)) {
                return false;
            }
            std::string behavior_tag;
            if (!ReadTag(reader, &behavior_tag) ||
                behavior_tag != "[BEHAVIOR]" ||
                !ParseOperationBlock(reader,
                                     false,
                                     transition_index,
                                     &phase->behaviors)) {
                return false;
            }
            ++transition_index;
        } else {
            // A behavior without its immediately preceding trigger, a foreign
            // close and every other unknown structural tag all fail here.
            return false;
        }
    }
}

bool ReadInt32ListUntilTag(TokenReader* reader,
                           std::vector<int32_t>* values) {
    if (!reader || !values) {
        return false;
    }
    int count = 0;
    for (;;) {
        ScriptToken token;
        if (!reader->Peek(&token)) {
            return false;
        }
        if (IsTagToken(token.kind)) {
            return count > 0;
        }
        if (values->size() >= kMaximumBlockValues) {
            return false;
        }
        int32_t value = 0;
        if (!reader->Next(&token) || !ConvertInt32(token, &value)) {
            return false;
        }
        values->push_back(value);
        ++count;
    }
}

bool ParseEntryCost(TokenReader* reader, RaidEntryCost* entry_cost) {
    if (!reader || !entry_cost ||
        !ReadUInt32(reader, &entry_cost->item_id) ||
        !ReadUInt32(reader, &entry_cost->item_count)) {
        return false;
    }
    std::string close;
    return ReadTag(reader, &close) && close == "[/ENTRY COST]";
}

bool ParseRaidScriptDocument(TokenReader* reader, RaidScript* script) {
    if (!reader || !script) {
        return false;
    }
    *script = RaidScript();
    uint32_t seen = 0u;
    enum {
        kSeenPhaseMax = 1u << 0,
        kSeenMemberMax = 1u << 1,
        kSeenMinimumMember = 1u << 2,
        kSeenWaitingRoom = 1u << 3,
        kSeenWaitingRoomNpc = 1u << 4,
        kSeenDisconnectWait = 1u << 5,
        kSeenStartDelay = 1u << 6,
        kSeenPhaseTimeOver = 1u << 7,
        kSeenPhaseBreakTime = 1u << 8,
        kSeenEntryCost = 1u << 9,
    };
    const uint32_t required = (1u << 10) - 1u;

    for (;;) {
        ScriptToken next;
        if (!reader->Peek(&next)) {
            return false;
        }
        if (next.kind == DNF_TOK_ERROR) {
            return false;
        }
        if (next.kind == DNF_TOK_EOF) {
            reader->Next(&next);
            break;
        }

        std::string tag;
        if (!ReadTag(reader, &tag)) {
            return false;
        }
        if (tag == "[PHASE MAX]") {
            if (!MarkOnce(&seen, kSeenPhaseMax) ||
                !ReadInt32(reader, &script->phase_max)) {
                return false;
            }
        } else if (tag == "[RAID MEMBER MAX]") {
            if (!MarkOnce(&seen, kSeenMemberMax) ||
                !ReadInt32(reader, &script->raid_member_max)) {
                return false;
            }
        } else if (tag == "[RAID START MINIMUM MEMBER]") {
            if (!MarkOnce(&seen, kSeenMinimumMember) ||
                !ReadInt32(reader, &script->raid_start_minimum_member)) {
                return false;
            }
        } else if (tag == "[WAITING ROOM]") {
            if (!MarkOnce(&seen, kSeenWaitingRoom) ||
                !ReadInt32(reader, &script->waiting_room_values[0]) ||
                !ReadInt32(reader, &script->waiting_room_values[1])) {
                return false;
            }
        } else if (tag == "[WAITING ROOM NPC]") {
            if (!MarkOnce(&seen, kSeenWaitingRoomNpc) ||
                !ReadInt32(reader, &script->waiting_room_npc_values[0]) ||
                !ReadInt32(reader, &script->waiting_room_npc_values[1])) {
                return false;
            }
        } else if (tag == "[DISCONN MEMBER WAIT TIME]") {
            if (!MarkOnce(&seen, kSeenDisconnectWait) ||
                !ReadInt32(reader,
                           &script->disconnect_member_wait_time)) {
                return false;
            }
        } else if (tag == "[START DELAY TIME]") {
            if (!MarkOnce(&seen, kSeenStartDelay) ||
                !ReadInt32(reader, &script->start_delay_time)) {
                return false;
            }
        } else if (tag == "[PHASE TIME OVER]") {
            if (!MarkOnce(&seen, kSeenPhaseTimeOver) ||
                !ReadInt32ListUntilTag(reader,
                                       &script->phase_time_over_values)) {
                return false;
            }
        } else if (tag == "[PHASE BREAK TIME]") {
            int32_t value = 0;
            if (!MarkOnce(&seen, kSeenPhaseBreakTime) ||
                !ReadInt32(reader, &value)) {
                return false;
            }
            script->phase_break_time_values.push_back(value);
        } else if (tag == "[ENTRY COST]") {
            if (!MarkOnce(&seen, kSeenEntryCost) ||
                !ParseEntryCost(reader, &script->entry_cost)) {
                return false;
            }
        } else if (tag == "[PHASE]") {
            RaidPhase phase = RaidPhase();
            if (script->phases.size() >= kMaximumPhases ||
                !ParsePhase(reader, &phase)) {
                return false;
            }
            script->phases.push_back(phase);
        } else {
            return false;
        }
    }

    return (seen & required) == required &&
           script->phase_max > 0 &&
           static_cast<std::size_t>(script->phase_max) ==
               script->phases.size() &&
           script->phase_time_over_values.size() ==
               script->phases.size();
}

int32_t DecodeSignedCoordinate(uint32_t raw) {
    if (raw <= static_cast<uint32_t>(
                   std::numeric_limits<int32_t>::max())) {
        return static_cast<int32_t>(raw);
    }
    return -1 - static_cast<int32_t>(
                    std::numeric_limits<uint32_t>::max() - raw);
}

bool ParseUInt32Block(TokenReader* reader,
                      const char* expected_close,
                      std::vector<uint32_t>* values) {
    if (!reader || !expected_close || !values) {
        return false;
    }
    for (;;) {
        ScriptToken token;
        if (!reader->Peek(&token)) {
            return false;
        }
        if (token.kind == DNF_TOK_EOF || token.kind == DNF_TOK_ERROR) {
            return false;
        }
        if (IsTagToken(token.kind)) {
            std::string close;
            return !values->empty() && ReadTag(reader, &close) &&
                   close == expected_close;
        }
        uint32_t value = 0;
        if (!ReadUInt32(reader, &value)) {
            return false;
        }
        if (values->size() >= kMaximumBlockValues) {
            return false;
        }
        values->push_back(value);
    }
}

bool ParseInt32Block(TokenReader* reader,
                     const char* expected_close,
                     std::vector<int32_t>* values) {
    if (!reader || !expected_close || !values) {
        return false;
    }
    for (;;) {
        ScriptToken token;
        if (!reader->Peek(&token)) {
            return false;
        }
        if (token.kind == DNF_TOK_EOF || token.kind == DNF_TOK_ERROR) {
            return false;
        }
        if (IsTagToken(token.kind)) {
            std::string close;
            return !values->empty() && ReadTag(reader, &close) &&
                   close == expected_close;
        }
        int32_t value = 0;
        if (!ReadInt32(reader, &value)) {
            return false;
        }
        if (values->size() >= kMaximumBlockValues) {
            return false;
        }
        values->push_back(value);
    }
}

bool ParseStatusBoardDocument(TokenReader* reader, RaidStatusBoard* board) {
    if (!reader || !board) {
        return false;
    }
    *board = RaidStatusBoard();
    uint32_t seen = 0u;
    enum {
        kSeenScreen = 1u << 0,
        kSeenVideo = 1u << 1,
        kSeenPositions = 1u << 2,
        kSeenIndexes = 1u << 3,
    };
    const uint32_t required = (1u << 4) - 1u;
    std::vector<uint32_t> positions;
    std::vector<int32_t> indexes;

    for (;;) {
        ScriptToken next;
        if (!reader->Peek(&next)) {
            return false;
        }
        if (next.kind == DNF_TOK_ERROR) {
            return false;
        }
        if (next.kind == DNF_TOK_EOF) {
            reader->Next(&next);
            break;
        }
        std::string tag;
        if (!ReadTag(reader, &tag)) {
            return false;
        }
        if (tag == "[SCREEN POS]") {
            if (!MarkOnce(&seen, kSeenScreen) ||
                !ReadInt32(reader, &board->screen_position.x) ||
                !ReadInt32(reader, &board->screen_position.y)) {
                return false;
            }
        } else if (tag == "[VIDEO POS]") {
            if (!MarkOnce(&seen, kSeenVideo) ||
                !ReadInt32(reader, &board->video_position.x) ||
                !ReadInt32(reader, &board->video_position.y)) {
                return false;
            }
        } else if (tag == "[DUNGEON POS]") {
            if (!MarkOnce(&seen, kSeenPositions) ||
                !ParseUInt32Block(reader, "[/DUNGEON POS]", &positions)) {
                return false;
            }
        } else if (tag == "[DUNGEON INDEX]") {
            if (!MarkOnce(&seen, kSeenIndexes) ||
                !ParseInt32Block(reader, "[/DUNGEON INDEX]", &indexes)) {
                return false;
            }
        } else {
            return false;
        }
    }

    if ((seen & required) != required || positions.empty() ||
        (positions.size() & 1u) != 0u ||
        positions.size() / 2u != indexes.size()) {
        return false;
    }
    // CLIENT_EA: RaidStatusBoard_LoadAndBindAnton @0x0054589E zips the
    // position and dungeon-index arrays by ordinal before matching each index
    // back to RaidScript dungeon data at 0x00545A26..0x00545AD6.
    for (std::size_t index = 0; index < indexes.size(); ++index) {
        RaidStatusBoardEntry entry = RaidStatusBoardEntry();
        entry.dungeon_index = indexes[index];
        entry.x_raw = positions[index * 2u];
        entry.y_raw = positions[index * 2u + 1u];
        entry.x = DecodeSignedCoordinate(entry.x_raw);
        entry.y = DecodeSignedCoordinate(entry.y_raw);
        board->entries.push_back(entry);
    }
    return true;
}

// The target build still has C++98 consumers.  std::swap on these aggregate
// schema objects therefore performs copy construction/assignment and can
// allocate midway through publication.  Publish only by scalar overwrite and
// standard-allocator string/vector swap after the complete staged object has
// validated.  This also never reads an indeterminate scalar from a caller that
// used `RaidDefinition definition;`.
void PublishRaidScript(RaidScript* destination, RaidScript* staged) {
    if (!destination || !staged || destination == staged) {
        return;
    }
    destination->phase_max = staged->phase_max;
    destination->raid_member_max = staged->raid_member_max;
    destination->raid_start_minimum_member =
        staged->raid_start_minimum_member;
    destination->waiting_room_values[0] = staged->waiting_room_values[0];
    destination->waiting_room_values[1] = staged->waiting_room_values[1];
    destination->waiting_room_npc_values[0] =
        staged->waiting_room_npc_values[0];
    destination->waiting_room_npc_values[1] =
        staged->waiting_room_npc_values[1];
    destination->disconnect_member_wait_time =
        staged->disconnect_member_wait_time;
    destination->start_delay_time = staged->start_delay_time;
    destination->entry_cost.item_id = staged->entry_cost.item_id;
    destination->entry_cost.item_count = staged->entry_cost.item_count;
    destination->phase_time_over_values.swap(
        staged->phase_time_over_values);
    destination->phase_break_time_values.swap(
        staged->phase_break_time_values);
    destination->phases.swap(staged->phases);
}

void PublishRaidStatusBoard(RaidStatusBoard* destination,
                            RaidStatusBoard* staged) {
    if (!destination || !staged || destination == staged) {
        return;
    }
    destination->screen_position.x = staged->screen_position.x;
    destination->screen_position.y = staged->screen_position.y;
    destination->video_position.x = staged->video_position.x;
    destination->video_position.y = staged->video_position.y;
    destination->entries.swap(staged->entries);
}

void PublishRaidDefinition(RaidDefinition* destination,
                           RaidDefinition* staged) {
    if (!destination || !staged || destination == staged) {
        return;
    }
    destination->list_entry.raid_id = staged->list_entry.raid_id;
    destination->list_entry.script_path.swap(
        staged->list_entry.script_path);
    PublishRaidScript(&destination->script, &staged->script);
    PublishRaidStatusBoard(&destination->status_board,
                           &staged->status_board);
    destination->symbol_ids.swap(staged->symbol_ids);
}

// The `<script_path>.symbol` sibling is a flat id/tag pair list:
//   1
//   [SMOKE PASSIVE CREATE]
//   ...
// Id zero is reserved by the target client's (0,0) clear sentinel, so it is
// rejected here together with duplicate ids and duplicate names.
bool ImportRaidSymbolTable(std::map<std::string, int32_t>* destination,
                           const std::string& filename,
                           ImportBudget* budget) {
    if (!destination || !budget || budget->failed ||
        !ValidateRaidPvfPath(filename)) {
        return false;
    }
    ScriptFileScope file;
    if (!file.Load(filename.c_str())) {
        return false;
    }
    TokenReader reader(file.lexer(), budget);
    std::map<std::string, int32_t> parsed;
    std::set<int32_t> used_ids;
    for (;;) {
        ScriptToken token;
        if (!reader.Peek(&token)) {
            return false;
        }
        if (token.kind == DNF_TOK_EOF) {
            break;
        }
        int32_t symbol_id = 0;
        std::string symbol_name;
        if (!ReadInt32(&reader, &symbol_id) ||
            !ReadTag(&reader, &symbol_name) || symbol_id <= 0 ||
            symbol_name.size() < 2u ||
            parsed.size() >= kMaximumBlockValues ||
            !used_ids.insert(symbol_id).second) {
            return false;
        }
        // Runtime symbols are keyed by stripped tag text; keep the same form
        // so snapshot lookups hit this table.
        symbol_name = StripTag(symbol_name);
        if (symbol_name.empty() ||
            !parsed.insert(std::make_pair(symbol_name, symbol_id)).second) {
            return false;
        }
    }
    if (parsed.empty()) {
        return false;
    }
    destination->swap(parsed);
    return true;
}

bool ImportRaidScript(RaidScript* destination,
                      const char* filename,
                      ImportBudget* budget) {
    if (!destination || !budget || budget->failed) {
        return false;
    }
    ScriptFileScope file;
    if (!file.Load(filename)) {
        return false;
    }
    TokenReader reader(file.lexer(), budget);
    RaidScript parsed = RaidScript();
    if (!ParseRaidScriptDocument(&reader, &parsed) ||
        !ValidateRaidScript(parsed)) {
        return false;
    }
    PublishRaidScript(destination, &parsed);
    return true;
}

bool ImportRaidStatusBoard(RaidStatusBoard* destination,
                           const char* filename,
                           ImportBudget* budget) {
    if (!destination || !budget || budget->failed) {
        return false;
    }
    ScriptFileScope file;
    if (!file.Load(filename)) {
        return false;
    }
    TokenReader reader(file.lexer(), budget);
    RaidStatusBoard parsed = RaidStatusBoard();
    if (!ParseStatusBoardDocument(&reader, &parsed) ||
        !ValidateRaidStatusBoard(parsed)) {
        return false;
    }
    PublishRaidStatusBoard(destination, &parsed);
    return true;
}

}  // namespace

bool ImportRaidDefinition(RaidDefinition* destination,
                          const RaidListEntry& list_entry,
                          const char* status_board_filename) {
    if (!destination || !status_board_filename) {
        return false;
    }
    try {
        if (!ValidateRaidListEntry(list_entry) ||
            !ValidateRaidPvfPath(status_board_filename)) {
            return false;
        }
        RaidDefinition parsed = RaidDefinition();
        parsed.list_entry = list_entry;
        ImportBudget budget;
        ImportBudgetScope budget_scope(&budget);
        if (!ImportRaidScript(&parsed.script,
                              parsed.list_entry.script_path.c_str(),
                              &budget) ||
            !ImportRaidStatusBoard(&parsed.status_board,
                                   status_board_filename,
                                   &budget) ||
            !ImportRaidSymbolTable(&parsed.symbol_ids,
                                   parsed.list_entry.script_path + ".symbol",
                                   &budget) ||
            budget.failed ||
            !ValidateRaidDefinition(parsed)) {
            return false;
        }
        PublishRaidDefinition(destination, &parsed);
    } catch (const std::bad_alloc&) {
        return false;
    }
    return true;
}

}  // namespace raid
