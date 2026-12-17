#ifndef OLDSRV_OLD_DATA_PVF_EVENT_MINORITY_EVENT_SCRIPT_H_
#define OLDSRV_OLD_DATA_PVF_EVENT_MINORITY_EVENT_SCRIPT_H_

#include <stddef.h>
#include <stdint.h>

#include <string>
#include <vector>

namespace pvf {
namespace minority {

enum {
    MINORITY_EVENT_MAX_QUESTIONS = 42,
    MINORITY_EVENT_MAX_SUB_QUESTIONS = 256,
    MINORITY_EVENT_MIN_SELECTIONS = 3,
    MINORITY_EVENT_MAX_SELECTIONS = 13,
    MINORITY_EVENT_MAX_KEY_LENGTH = 255,
};

struct RewardDefinition {
    RewardDefinition();

    uint32_t item_id;
    uint32_t item_count;
    uint32_t stipulation;
};

struct QuestionDefinition {
    QuestionDefinition();

    uint16_t question_index;
    std::string script_name;
};

struct SubQuestionDefinition {
    SubQuestionDefinition();

    // The client uses this vector position as the u16 question_id carried by
    // CMD565/CMD564.  It is assigned from source order, not from a guessed
    // string-key hash.
    uint16_t sub_question_id;
    // Empty is valid for question-only entries (CN string-table id 2480).
    std::string word_key;
    uint16_t question_index;
    std::vector<std::string> selection_keys;
};

class MinorityEventScript {
public:
    MinorityEventScript();

    void clear();
    void swap(MinorityEventScript& other);

    const QuestionDefinition* FindQuestion(uint16_t question_index) const;
    const SubQuestionDefinition* FindSubQuestion(
        uint16_t sub_question_id) const;

    RewardDefinition reward;
    std::vector<QuestionDefinition> questions;
    std::vector<SubQuestionDefinition> sub_questions;
};

// Parses event/minorityevent.evt through the official RDAR lexer.  Parsing is
// fail-closed and transactional: on any malformed/oversized/unknown field,
// output remains unchanged and the lexer stream is still unloaded.
bool ImportMinorityEventScript(const char* directory,
                               const char* filename,
                               MinorityEventScript* output);

// Startup owner used by CDataManager::init.  Publication code only reads this
// immutable snapshot; a later PVF import cannot rewrite an already-published
// database round because the DB owner verifies every snapshot field.
bool InitializeMinorityEventScript(const char* directory,
                                   const char* filename);
const MinorityEventScript* GetMinorityEventScript();

}  // namespace minority
}  // namespace pvf

#endif  // OLDSRV_OLD_DATA_PVF_EVENT_MINORITY_EVENT_SCRIPT_H_
