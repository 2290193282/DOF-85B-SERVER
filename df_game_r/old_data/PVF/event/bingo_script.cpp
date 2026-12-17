#include "old_data/PVF/event/bingo_script.h"

#include "old_data/PVF/common/datamanager/rdar_script.h"

#include <string>
#include <utility>
#include <vector>


typedef char stBingoScript_Size_Must_Be_0x78[
    (sizeof(stBingoScript) == 0x78) ? 1 : -1];

namespace {

enum BingoImportResult {
    kBingoImportSuccess = 0,
    kBingoArchiveOpenFailure = 1,
    kBingoSchemaFailure = 2
};

enum BingoSectionMask {
    kControlPanelSection = 1 << 0,
    kUseItemSection = 1 << 1,
    kRewardSection = 1 << 2,
    kBingoRewardSection = 1 << 3,
    kBoardSection = 1 << 4,
    kQuizValueSection = 1 << 5,
    kAllBingoSections = kControlPanelSection | kUseItemSection |
                         kRewardSection | kBingoRewardSection |
                         kBoardSection | kQuizValueSection
};

const int kExpectedControlPanelCount = 2;
const int kExpectedUseItemCount = 3;
const int kExpectedLineRewardCount = 7;
const int kExpectedBingoRewardCount = 8;
const int kExpectedBoardCount = 31;
// DNF12's current Bingo board is a 9 x 9 grid.  The legacy importer consumed
// only 25 cells, which shifted every following board id into cell data while
// still returning success.
const int kExpectedBoardCellCount = 81;
const int kExpectedQuizValueCount = 31;

bool IsIntegerToken(DNFLEX_TOKEN token) {
    return token == DNF_TOK_DECIMAL || token == DNF_TOK_HEXADECIMAL;
}

DNFLEX_TOKEN ReadToken(int* integer, std::string* text) {
    float unused_float = 0.0f;
    return ScanAll(integer, &unused_float, text);
}

bool ReadInteger(int* value) {
    std::string unused_text;
    return value != 0 && IsIntegerToken(ReadToken(value, &unused_text));
}

bool ReadType(const char* expected) {
    int unused_integer = 0;
    std::string text;
    return expected != 0 &&
           ReadToken(&unused_integer, &text) == DNF_TOK_TYPE &&
           text == expected;
}

bool ParseControlPanel(stBingoScript* script) {
    if (!script) return false;
    while (1) {
        int first = 0;
        std::string tag;
        const DNFLEX_TOKEN token = ReadToken(&first, &tag);
        if (token == DNF_TOK_TYPE) {
            return tag == "[/control panel]" &&
                   script->control_panel_entries.size() ==
                       static_cast<size_t>(kExpectedControlPanelCount);
        }
        if (!IsIntegerToken(token)) return false;

        ControlPanelEntry entry;
        entry.panel_index = first;
        if (!ReadInteger(&entry.reward_index) ||
            !ReadInteger(&entry.weight) || entry.panel_index <= 0 ||
            entry.reward_index <= 0 || entry.weight <= 0) {
            return false;
        }
        script->control_panel_entries.push_back(entry);
    }
}

bool ParseUseItems(stBingoScript* script) {
    if (!script) return false;
    while (1) {
        int item_id = 0;
        std::string tag;
        const DNFLEX_TOKEN token = ReadToken(&item_id, &tag);
        if (token == DNF_TOK_TYPE) {
            return tag == "[/use item]" &&
                   script->use_items.size() ==
                       static_cast<size_t>(kExpectedUseItemCount);
        }
        if (!IsIntegerToken(token) || item_id <= 0) return false;
        script->use_items.push_back(item_id);
    }
}

bool ParseLineRewards(stBingoScript* script) {
    if (!script) return false;
    int row_count = 0;
    if (!ReadInteger(&row_count) || row_count != kExpectedLineRewardCount) {
        return false;
    }
    for (int row = 0; row < row_count; ++row) {
        int key = 0;
        std::pair<int, int> reward;
        if (!ReadInteger(&key) || !ReadInteger(&reward.first) ||
            !ReadInteger(&reward.second) || key <= 0 ||
            reward.first <= 0 || reward.second <= 0 ||
            !script->rewards.insert(std::make_pair(key, reward)).second) {
            return false;
        }
    }
    return ReadType("[/reward]");
}

bool ParseBingoRewards(stBingoScript* script) {
    if (!script) return false;
    int row_count = 0;
    if (!ReadInteger(&row_count) || row_count != kExpectedBingoRewardCount) {
        return false;
    }
    for (int row = 0; row < row_count; ++row) {
        int key = 0;
        BingoRewardEntry reward;
        if (!ReadInteger(&key) || !ReadInteger(&reward.item_id) ||
            !ReadInteger(&reward.item_count) || key <= 0 ||
            reward.item_id <= 0 || reward.item_count <= 0 ||
            !script->bingo_rewards.insert(std::make_pair(key, reward)).second) {
            return false;
        }
    }
    return ReadType("[/bingo_reward]");
}

bool ParseBoards(stBingoScript* script) {
    if (!script) return false;
    int row_count = 0;
    if (!ReadInteger(&row_count) || row_count != kExpectedBoardCount) {
        return false;
    }
    for (int row = 0; row < row_count; ++row) {
        int board_id = 0;
        if (!ReadInteger(&board_id) || board_id <= 0) return false;
        std::vector<int> cells;
        cells.reserve(kExpectedBoardCellCount);
        for (int index = 0; index < kExpectedBoardCellCount; ++index) {
            int value = 0;
            if (!ReadInteger(&value) || value < 0 || value > 50) {
                return false;
            }
            cells.push_back(value);
        }
        if (!script->boards.insert(std::make_pair(board_id, cells)).second) {
            return false;
        }
    }
    return ReadType("[/board]");
}

bool ParseQuizValues(stBingoScript* script) {
    if (!script) return false;
    int row_count = 0;
    if (!ReadInteger(&row_count) || row_count != kExpectedQuizValueCount) {
        return false;
    }
    for (int row = 0; row < row_count; ++row) {
        int key = 0;
        int value = 0;
        if (!ReadInteger(&key) || !ReadInteger(&value) || key <= 0 ||
            value <= 0 ||
            !script->quiz_values.insert(std::make_pair(key, value)).second) {
            return false;
        }
    }
    return ReadType("[/quiz value]");
}

bool BoardAndQuizKeysMatch(const stBingoScript& script) {
    if (script.boards.size() != script.quiz_values.size()) return false;
    for (std::map<int, std::vector<int> >::const_iterator board =
             script.boards.begin();
         board != script.boards.end(); ++board) {
        if (script.quiz_values.find(board->first) ==
            script.quiz_values.end()) {
            return false;
        }
    }
    return true;
}

}  // namespace

// IDA_EA: 0x83715B6
// IDA_NAME: _ZN13stBingoScriptC2Ev
// DEMANGLED: stBingoScript::stBingoScript(void)
stBingoScript::stBingoScript()
    : quiz_values(),
      boards(),
      rewards(),
      use_items(),
      control_panel_entries(),
      bingo_rewards() {
    quiz_values.clear();
    boards.clear();
    rewards.clear();
    use_items.clear();
    control_panel_entries.clear();
    bingo_rewards.clear();
}

// IDA_EA: 0x837DDFC
// IDA_NAME: _ZN13stBingoScriptD2Ev
// DEMANGLED: stBingoScript::~stBingoScript()
stBingoScript::~stBingoScript() {}

// IDA_EA: 0x89187B9
// IDA_NAME: _Z17ImportBingoScriptPKcR13stBingoScript
// DEMANGLED: ImportBingoScript(char const*,stBingoScript &)
int ImportBingoScript(const char* filename, stBingoScript& script) {
    if (!loadRDARScriptFile("", filename)) {
        return kBingoArchiveOpenFailure;
    }

    script.quiz_values.clear();
    script.boards.clear();
    script.rewards.clear();
    script.use_items.clear();
    script.control_panel_entries.clear();
    script.bingo_rewards.clear();

    unsigned int seen_sections = 0u;
    while (1) {
        int unused_integer = 0;
        std::string tag;
        const DNFLEX_TOKEN token = ReadToken(&unused_integer, &tag);
        if (token == DNF_TOK_EOF) break;
        if (token != DNF_TOK_TYPE) return kBingoSchemaFailure;

        unsigned int section = 0u;
        bool parsed = false;
        if (tag == "[control panel]") {
            section = kControlPanelSection;
            parsed = ParseControlPanel(&script);
        } else if (tag == "[use item]") {
            section = kUseItemSection;
            parsed = ParseUseItems(&script);
        } else if (tag == "[reward]") {
            section = kRewardSection;
            parsed = ParseLineRewards(&script);
        } else if (tag == "[bingo_reward]") {
            section = kBingoRewardSection;
            parsed = ParseBingoRewards(&script);
        } else if (tag == "[board]") {
            section = kBoardSection;
            parsed = ParseBoards(&script);
        } else if (tag == "[quiz value]") {
            section = kQuizValueSection;
            parsed = ParseQuizValues(&script);
        } else {
            return kBingoSchemaFailure;
        }

        if ((seen_sections & section) != 0u || !parsed) {
            return kBingoSchemaFailure;
        }
        seen_sections |= section;
    }

    return seen_sections == static_cast<unsigned int>(kAllBingoSections) &&
                   BoardAndQuizKeysMatch(script)
               ? kBingoImportSuccess
               : kBingoSchemaFailure;
}
