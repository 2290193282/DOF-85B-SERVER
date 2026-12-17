#include "old_data/PVF/event/event_etc_script.h"

#include "old_data/PVF/common/datamanager/rdar_script.h"
#include "old_data/PVF/common/strict_rdar_reader.h"

#include <cstdio>
#include <set>
#include <string>
#include <utility>

namespace {

int RejectEventEtc(const char* filename,
                   const char* section,
                   const char* reason) {
    std::fprintf(stderr,
                 "[PVF][EventEtc] import rejected file=%s section=%s "
                 "reason=%s line=%d token-kind=%d token=%s\n",
                 filename ? filename : "<null>",
                 section ? section : "<none>",
                 reason ? reason : "invalid-script",
                 g_dnfLex.getLastLineNo(),
                 static_cast<int>(g_dnfLex.getLastToken()),
                 g_dnfLex.getLastTokenDataAsString().c_str());
    std::fflush(stderr);
    return 0;
}

bool IsEventEtcClosingTag(const strict_rdar::Token& token,
                          const char* expected) {
    return expected && token.type == DNF_TOK_TYPE &&
           token.text == expected;
}

bool ReadUniqueIntList(std::vector<int>* values,
                       const char* closing_tag) {
    if (!values || !closing_tag) {
        return false;
    }
    std::set<int> unique;
    while (true) {
        const strict_rdar::Token token = strict_rdar::ReadToken();
        if (IsEventEtcClosingTag(token, closing_tag)) {
            return !values->empty();
        }
        if (!strict_rdar::IsInteger(token) || token.integer_value <= 0 ||
            !unique.insert(token.integer_value).second) {
            return false;
        }
        values->push_back(token.integer_value);
    }
}

bool ReadOrdinalItemMap(std::map<unsigned int, unsigned int>* values,
                        const char* closing_tag) {
    if (!values || !closing_tag) {
        return false;
    }
    unsigned int ordinal = 0u;
    while (true) {
        const strict_rdar::Token token = strict_rdar::ReadToken();
        if (IsEventEtcClosingTag(token, closing_tag)) {
            return !values->empty();
        }
        if (!strict_rdar::IsInteger(token) || token.integer_value <= 0 ||
            !values->insert(std::make_pair(
                static_cast<unsigned int>(token.integer_value),
                ordinal)).second) {
            return false;
        }
        ++ordinal;
    }
}

bool ValidateUniqueIntPairs(const char* closing_tag,
                            bool allow_zero_key) {
    if (!closing_tag) {
        return false;
    }
    std::set<int> keys;
    std::set<int> values;
    while (true) {
        const strict_rdar::Token key = strict_rdar::ReadToken();
        if (IsEventEtcClosingTag(key, closing_tag)) {
            return !keys.empty();
        }
        int value = 0;
        if (!strict_rdar::IsInteger(key) ||
            key.integer_value < (allow_zero_key ? 0 : 1) ||
            !strict_rdar::ReadInteger(&value) || value <= 0 ||
            !keys.insert(key.integer_value).second ||
            !values.insert(value).second) {
            return false;
        }
    }
}

bool ValidateAnimationSection(const char* closing_tag) {
    if (!closing_tag) {
        return false;
    }
    int entry_count = 0;
    while (true) {
        const strict_rdar::Token index = strict_rdar::ReadToken();
        if (IsEventEtcClosingTag(index, closing_tag)) {
            return entry_count > 0;
        }
        std::string animation_path;
        if (!strict_rdar::IsInteger(index) || index.integer_value < 0 ||
            index.integer_value > 0xff ||
            !strict_rdar::ReadString(&animation_path) ||
            animation_path.empty()) {
            return false;
        }
        ++entry_count;
    }
}

}  // namespace

// IDA_EA: 0x8372E66
// IDA_NAME: _ZN14EventEtcScriptC2Ev
// DEMANGLED: EventEtcScript::EventEtcScript(void)
EventEtcScript::EventEtcScript() {
    clear();
}

// IDA_EA: 0x8372ECE
// IDA_NAME: _ZN14EventEtcScript5clearEv
// DEMANGLED: EventEtcScript::clear(void)
void EventEtcScript::clear() {
    event_ids.clear();
    event_ids.reserve(7u);
    values.clear();
}

// IDA_EA: 0x837DDA0
// IDA_NAME: _ZN14EventEtcScriptD2Ev
// DEMANGLED: EventEtcScript::~EventEtcScript()
EventEtcScript::~EventEtcScript() {}

// IDA_EA: 0x895E30F
// IDA_NAME: _Z20importEventEtcScriptP14EventEtcScriptPKc
// DEMANGLED: importEventEtcScript(EventEtcScript *,char const*)
int importEventEtcScript(EventEtcScript* script,
                         const char* filename) {
    if (!script || !filename || !loadRDARScriptFile("", filename)) {
        return 0;
    }

    EventEtcScript candidate;
    static const char* const kTopLevelTags[] = {
        "[christmas event start]",
        "[seria room tree material list]",
        "[seria room deco material list]",
        "[each npc deco index matching]",
        "[npc deco material list]",
        "[deco animation list]",
        "[christmas event end]",
    };
    int stage = 0;
    while (stage < 7) {
        const strict_rdar::Token token = strict_rdar::ReadToken();
        if (token.type != DNF_TOK_TYPE ||
            token.text != kTopLevelTags[stage]) {
            return RejectEventEtc(filename,
                                  kTopLevelTags[stage],
                                  "unexpected-top-level-tag");
        }
        bool section_ok = true;
        if (stage == 1) {
            section_ok = ReadUniqueIntList(
                &candidate.event_ids,
                "[/seria room tree material list]");
        } else if (stage == 2) {
            section_ok = ReadOrdinalItemMap(
                &candidate.values,
                "[/seria room deco material list]");
        } else if (stage == 3) {
            section_ok = ValidateUniqueIntPairs(
                "[/each npc deco index matching]", true);
        } else if (stage == 4) {
            section_ok = ValidateUniqueIntPairs(
                "[/npc deco material list]", false);
        } else if (stage == 5) {
            section_ok = ValidateAnimationSection(
                "[/deco animation list]");
        }
        if (!section_ok) {
            return RejectEventEtc(filename,
                                  kTopLevelTags[stage],
                                  "invalid-section-payload");
        }
        ++stage;
    }

    if (strict_rdar::ReadToken().type != DNF_TOK_EOF) {
        return RejectEventEtc(filename, "<eof>", "trailing-token");
    }
    script->event_ids.swap(candidate.event_ids);
    script->values.swap(candidate.values);
    return 1;
}
