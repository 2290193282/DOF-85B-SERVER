#include "old_data/PVF/event/minority_event_script.h"

#include <limits.h>
#include <stdio.h>

#include <algorithm>
#include <string>
#include <vector>

#include "old_data/PVF/common/datamanager/rdar_script.h"

namespace pvf {
namespace minority {
namespace {

enum { kMaximumTokenCount = 4096 };

MinorityEventScript g_minority_event_script;
bool g_minority_event_script_initialized = false;

struct ScriptToken {
    ScriptToken() : type(DNF_TOK_ERROR), integer(0), text() {}

    DNFLEX_TOKEN type;
    int integer;
    std::string text;
};

class RdarUnloadGuard {
public:
    RdarUnloadGuard() {}
    ~RdarUnloadGuard() { unloadRDARScriptFile(); }

private:
    RdarUnloadGuard(const RdarUnloadGuard&);
    RdarUnloadGuard& operator=(const RdarUnloadGuard&);
};

bool IsIntegerToken(DNFLEX_TOKEN token) {
    return token == DNF_TOK_DECIMAL || token == DNF_TOK_HEXADECIMAL;
}

bool IsTextToken(DNFLEX_TOKEN token) {
    // NKPI keeps unquoted symbolic keys as CUSTOM_DATA and quoted text as
    // STRING.  MinorityEvent uses the former for question, word and selection
    // localization keys, so both lexer forms are text-bearing schema values.
    return token == DNF_TOK_CUSTOM_DATA || token == DNF_TOK_STRING;
}

bool IsValidKey(const std::string& value) {
    return !value.empty() &&
           value.size() <= MINORITY_EVENT_MAX_KEY_LENGTH;
}

bool IsValidOptionalKey(const std::string& value) {
    return value.size() <= MINORITY_EVENT_MAX_KEY_LENGTH;
}

bool ReadAllTokens(std::vector<ScriptToken>* output) {
    if (!output) {
        return false;
    }

    std::vector<ScriptToken> tokens;
    for (int count = 0; count < kMaximumTokenCount; ++count) {
        ScriptToken token;
        float float_value = 0.0f;
        token.type = ScanAll(&token.integer, &float_value, &token.text);
        if (token.type == DNF_TOK_EOF) {
            output->swap(tokens);
            return true;
        }
        if (!IsIntegerToken(token.type) && token.type != DNF_TOK_TYPE &&
            !IsTextToken(token.type)) {
            fprintf(stderr,
                    "[PVF][MinorityEvent] unsupported token=%d at index=%d "
                    "int=%d text=%s\n",
                    static_cast<int>(token.type), count, token.integer,
                    token.text.c_str());
            return false;
        }
        tokens.push_back(token);
    }
    fprintf(stderr,
            "[PVF][MinorityEvent] token limit exceeded: maximum=%d\n",
            kMaximumTokenCount);
    return false;
}

class TokenCursor {
public:
    explicit TokenCursor(const std::vector<ScriptToken>& tokens)
        : tokens_(tokens), index_(0) {}

    bool AtEnd() const { return index_ == tokens_.size(); }

    size_t Index() const { return index_; }

    DNFLEX_TOKEN CurrentType() const {
        return index_ < tokens_.size() ? tokens_[index_].type : DNF_TOK_EOF;
    }

    int CurrentInteger() const {
        return index_ < tokens_.size() ? tokens_[index_].integer : 0;
    }

    const char* CurrentText() const {
        return index_ < tokens_.size() ? tokens_[index_].text.c_str() : "<EOF>";
    }

    bool IsType(const char* expected) const {
        return index_ < tokens_.size() &&
               tokens_[index_].type == DNF_TOK_TYPE &&
               tokens_[index_].text == expected;
    }

    bool TakeType(const char* expected) {
        if (!IsType(expected)) {
            return false;
        }
        ++index_;
        return true;
    }

    bool TakeInteger(int* value) {
        if (!value || index_ >= tokens_.size() ||
            !IsIntegerToken(tokens_[index_].type)) {
            return false;
        }
        *value = tokens_[index_].integer;
        ++index_;
        return true;
    }

    bool TakeString(std::string* value) {
        if (!value || index_ >= tokens_.size() ||
            !IsTextToken(tokens_[index_].type)) {
            return false;
        }
        *value = tokens_[index_].text;
        ++index_;
        return true;
    }

private:
    const std::vector<ScriptToken>& tokens_;
    size_t index_;

    TokenCursor(const TokenCursor&);
    TokenCursor& operator=(const TokenCursor&);
};

bool ReportCursorFailure(const char* stage, const TokenCursor& cursor) {
    fprintf(stderr,
            "[PVF][MinorityEvent] %s at token=%u type=%d int=%d text=%s\n",
            stage ? stage : "parse failure",
            static_cast<unsigned int>(cursor.Index()),
            static_cast<int>(cursor.CurrentType()), cursor.CurrentInteger(),
            cursor.CurrentText());
    return false;
}

bool ParseRewardItem(TokenCursor* cursor, RewardDefinition* reward) {
    int item_id = 0;
    int item_count = 0;
    if (!cursor || !reward || !cursor->TakeInteger(&item_id) ||
        !cursor->TakeInteger(&item_count) || item_id <= 0 ||
        item_count <= 0) {
        return false;
    }
    reward->item_id = static_cast<uint32_t>(item_id);
    reward->item_count = static_cast<uint32_t>(item_count);
    return true;
}

bool ParseQuestionTable(TokenCursor* cursor,
                        std::vector<QuestionDefinition>* questions) {
    if (!cursor || !questions || !questions->empty()) {
        return false;
    }
    while (!cursor->IsType("[/question]")) {
        if (questions->size() >= MINORITY_EVENT_MAX_QUESTIONS) {
            return false;
        }
        int question_index = -1;
        std::string script_name;
        if (!cursor->TakeInteger(&question_index)) {
            return ReportCursorFailure("question index", *cursor);
        }
        if (!cursor->TakeString(&script_name)) {
            return ReportCursorFailure("question script name", *cursor);
        }
        if (question_index != static_cast<int>(questions->size()) ||
            !IsValidKey(script_name)) {
            return ReportCursorFailure("question row value", *cursor);
        }
        QuestionDefinition question;
        question.question_index = static_cast<uint16_t>(question_index);
        question.script_name = script_name;
        questions->push_back(question);
    }
    if (questions->empty() || !cursor->TakeType("[/question]")) {
        return ReportCursorFailure("question close", *cursor);
    }
    return true;
}

bool ParseSubQuestion(TokenCursor* cursor,
                      const std::vector<QuestionDefinition>& questions,
                      std::vector<SubQuestionDefinition>* sub_questions) {
    if (!cursor || !sub_questions) {
        return false;
    }
    if (sub_questions->size() >= MINORITY_EVENT_MAX_SUB_QUESTIONS) {
        return ReportCursorFailure("sub-question capacity", *cursor);
    }
    if (!cursor->TakeType("[word]")) {
        return ReportCursorFailure("sub-question word tag", *cursor);
    }

    SubQuestionDefinition sub_question;
    int question_index = -1;
    if (!cursor->TakeString(&sub_question.word_key)) {
        return ReportCursorFailure("sub-question word value", *cursor);
    }
    // The CN script uses string-table entry 2480 (the empty string) for the
    // question-only rows 4..41.  Empty is meaningful for this field: it tells
    // the client to render the question resource without a separate word
    // prompt.  Selection and question-script keys remain non-empty below.
    if (!IsValidOptionalKey(sub_question.word_key)) {
        return ReportCursorFailure("sub-question word key", *cursor);
    }
    if (!cursor->TakeType("[question index]")) {
        return ReportCursorFailure("sub-question index tag", *cursor);
    }
    if (!cursor->TakeInteger(&question_index)) {
        return ReportCursorFailure("sub-question index value", *cursor);
    }
    if (question_index < 0 ||
        static_cast<size_t>(question_index) >= questions.size()) {
        return ReportCursorFailure("sub-question index range", *cursor);
    }
    if (!cursor->TakeType("[selection list]")) {
        return ReportCursorFailure("selection-list open", *cursor);
    }

    while (!cursor->IsType("[/selection list]")) {
        if (sub_question.selection_keys.size() >=
            MINORITY_EVENT_MAX_SELECTIONS) {
            return false;
        }
        std::string selection;
        if (!cursor->TakeString(&selection) || !IsValidKey(selection)) {
            return ReportCursorFailure("selection value", *cursor);
        }
        // Entries are answer slots, not a set of localization keys.  The
        // DNF12 CN script intentionally gives minority_word_29 two distinct
        // slots backed by minority_example_29_2.  Preserve both positions so
        // the client choice index continues to address the original slot.
        sub_question.selection_keys.push_back(selection);
    }

    if (sub_question.selection_keys.size() <
            MINORITY_EVENT_MIN_SELECTIONS ||
        !cursor->TakeType("[/selection list]")) {
        return ReportCursorFailure("selection-list close/count", *cursor);
    }
    if (!cursor->TakeType("[/sub]")) {
        return ReportCursorFailure("sub-question close", *cursor);
    }
    sub_question.sub_question_id =
        static_cast<uint16_t>(sub_questions->size());
    sub_question.question_index = static_cast<uint16_t>(question_index);
    sub_questions->push_back(sub_question);
    return true;
}

bool ParseScript(const std::vector<ScriptToken>& tokens,
                 MinorityEventScript* output) {
    if (!output) {
        return false;
    }

    TokenCursor cursor(tokens);
    MinorityEventScript candidate;
    bool has_reward_item = false;
    bool has_reward_stipulation = false;
    bool has_question_table = false;
    if (!cursor.TakeType("[minority event]")) {
        return ReportCursorFailure("root open", cursor);
    }

    while (!cursor.IsType("[/minority event]")) {
        if (cursor.AtEnd()) {
            return false;
        }
        if (cursor.TakeType("[rewardItem]")) {
            if (has_reward_item ||
                !ParseRewardItem(&cursor, &candidate.reward)) {
                return false;
            }
            has_reward_item = true;
        } else if (cursor.TakeType("[rewardStipulation]")) {
            int stipulation = 0;
            if (has_reward_stipulation ||
                !cursor.TakeInteger(&stipulation) || stipulation <= 0) {
                return false;
            }
            candidate.reward.stipulation =
                static_cast<uint32_t>(stipulation);
            has_reward_stipulation = true;
        } else if (cursor.TakeType("[question]")) {
            if (has_question_table ||
                !ParseQuestionTable(&cursor, &candidate.questions)) {
                return false;
            }
            has_question_table = true;
        } else if (cursor.TakeType("[sub]")) {
            if (!has_question_table ||
                !ParseSubQuestion(&cursor, candidate.questions,
                                  &candidate.sub_questions)) {
                return false;
            }
        } else {
            // Unknown target-version tags are a schema change, not a field to
            // silently ignore.  Keep the importer fail-closed for migration.
            return ReportCursorFailure("unknown root field", cursor);
        }
    }

    if (!cursor.TakeType("[/minority event]") || !cursor.AtEnd() ||
        !has_reward_item || !has_reward_stipulation ||
        !has_question_table || candidate.sub_questions.empty()) {
        return ReportCursorFailure("root close/required fields", cursor);
    }
    output->swap(candidate);
    return true;
}

}  // namespace

RewardDefinition::RewardDefinition()
    : item_id(0), item_count(0), stipulation(0) {}

QuestionDefinition::QuestionDefinition()
    : question_index(0), script_name() {}

SubQuestionDefinition::SubQuestionDefinition()
    : sub_question_id(0), word_key(), question_index(0), selection_keys() {}

MinorityEventScript::MinorityEventScript()
    : reward(), questions(), sub_questions() {}

void MinorityEventScript::clear() {
    MinorityEventScript empty;
    swap(empty);
}

void MinorityEventScript::swap(MinorityEventScript& other) {
    std::swap(reward, other.reward);
    questions.swap(other.questions);
    sub_questions.swap(other.sub_questions);
}

const QuestionDefinition* MinorityEventScript::FindQuestion(
    uint16_t question_index) const {
    const size_t index = static_cast<size_t>(question_index);
    return index < questions.size() ? &questions[index] : 0;
}

const SubQuestionDefinition* MinorityEventScript::FindSubQuestion(
    uint16_t sub_question_id) const {
    const size_t index = static_cast<size_t>(sub_question_id);
    return index < sub_questions.size() ? &sub_questions[index] : 0;
}

bool ImportMinorityEventScript(const char* directory,
                               const char* filename,
                               MinorityEventScript* output) {
    if (!filename || !output ||
        loadRDARScriptFile(directory ? directory : "", filename) != 1) {
        fprintf(stderr,
                "[PVF][MinorityEvent] load failed: directory=%s file=%s\n",
                directory ? directory : "", filename ? filename : "<null>");
        return false;
    }
    RdarUnloadGuard unload;

    std::vector<ScriptToken> tokens;
    if (!ReadAllTokens(&tokens)) {
        fprintf(stderr, "[PVF][MinorityEvent] token stream rejected\n");
        return false;
    }
    return ParseScript(tokens, output);
}

bool InitializeMinorityEventScript(const char* directory,
                                   const char* filename) {
    MinorityEventScript candidate;
    if (!ImportMinorityEventScript(directory, filename, &candidate)) {
        return false;
    }
    g_minority_event_script.swap(candidate);
    g_minority_event_script_initialized = true;
    return true;
}

const MinorityEventScript* GetMinorityEventScript() {
    return g_minority_event_script_initialized
               ? &g_minority_event_script
               : 0;
}

}  // namespace minority
}  // namespace pvf
