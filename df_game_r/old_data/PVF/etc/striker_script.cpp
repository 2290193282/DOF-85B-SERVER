#include "old_data/PVF/etc/striker_script.h"

#include "old_data/PVF/common/rdar_script.h"
#include "old_data/PVF/common/script_file_list.h"
#include "common/manager/global_tools.h"

#include <new>
#include <stdint.h>
#include <string>

namespace {

enum StrikerTokenKind {
    STRIKER_TOKEN_INVALID = 0,
    STRIKER_TOKEN_INTEGER,
    STRIKER_TOKEN_NUMBER,
    STRIKER_TOKEN_STRING,
    STRIKER_TOKEN_TYPE,
    STRIKER_TOKEN_EOF
};

struct StrikerToken {
    StrikerToken()
        : kind(STRIKER_TOKEN_INVALID), integer(0), number(0.0f), text() {}

    StrikerTokenKind kind;
    int integer;
    float number;
    std::string text;
};

StrikerToken ReadStrikerToken() {
    StrikerToken result;
    DNFLEX_TOKEN token = g_dnfLex.getToken();
    switch (token) {
        case DNF_TOK_EOF:
            result.kind = STRIKER_TOKEN_EOF;
            break;
        case DNF_TOK_DECIMAL:
            result.kind = STRIKER_TOKEN_INTEGER;
            result.integer = g_dnfLex.getDecimal();
            result.number = static_cast<float>(result.integer);
            break;
        case DNF_TOK_HEXADECIMAL:
            result.kind = STRIKER_TOKEN_INTEGER;
            result.integer = g_dnfLex.getHexDecimal();
            result.number = static_cast<float>(result.integer);
            break;
        case DNF_TOK_FLOAT:
            result.kind = STRIKER_TOKEN_NUMBER;
            result.number = g_dnfLex.getFloat();
            break;
        case DNF_TOK_STRING:
            result.kind = STRIKER_TOKEN_STRING;
            result.text = g_dnfLex.getString();
            break;
        case DNF_TOK_TYPE:
            result.kind = STRIKER_TOKEN_TYPE;
            result.text = g_dnfLex.getType();
            break;
        case DNF_TOK_PAIR_INT: {
            const int file_index = g_dnfLex.getPairInt();
            if (g_dnfLex.getToken() == DNF_TOK_PAIR_STR) {
                result.kind = STRIKER_TOKEN_STRING;
                result.text = g_scriptStringManager_.findString(
                    file_index, g_dnfLex.getPairStr(), 0);
            }
            break;
        }
        default:
            break;
    }
    return result;
}

bool ReadInteger(int* value) {
    const StrikerToken token = ReadStrikerToken();
    if (token.kind != STRIKER_TOKEN_INTEGER) {
        return false;
    }
    if (value) {
        *value = token.integer;
    }
    return true;
}

bool ReadNumber(float* value) {
    const StrikerToken token = ReadStrikerToken();
    if (token.kind != STRIKER_TOKEN_INTEGER &&
        token.kind != STRIKER_TOKEN_NUMBER) {
        return false;
    }
    if (value) {
        *value = token.number;
    }
    return true;
}

bool ReadString(std::string* value) {
    const StrikerToken token = ReadStrikerToken();
    if (token.kind != STRIKER_TOKEN_STRING) {
        return false;
    }
    if (value) {
        *value = token.text;
    }
    return true;
}

bool DecodeSkillDataUpType(const std::string& tag,
                           int* type,
                           bool* keep_scanned_value) {
    struct Entry {
        const char* tag;
        int type;
        bool keep_scanned_value;
    };
    static const Entry entries[] = {
        {"[static]", 0, true},
        {"[level]", 1, true},
        {"[cooltime]", 2, false},
        {"[mp]", 3, false},
        {"[maintain mp]", 4, false},
        {"[skill consume item]", 5, true},
        {"[casting time]", 6, false},
    };
    for (std::size_t index = 0;
         index < sizeof(entries) / sizeof(entries[0]); ++index) {
        if (tag == entries[index].tag) {
            *type = entries[index].type;
            *keep_scanned_value = entries[index].keep_scanned_value;
            return true;
        }
    }
    return false;
}

bool ReadSkillDataUpSection(StrikerScript* script) {
    bool saw_level = false;
    while (1) {
        const StrikerToken token = ReadStrikerToken();
        if (token.kind != STRIKER_TOKEN_TYPE) {
            return false;
        }
        if (token.text == "[/striker skill data up]") {
            return saw_level;
        }
        if (token.text != "[level]") {
            return false;
        }

        StrikerSkillDataUp level;
        if (!ReadInteger(&level.min_level) || !ReadInteger(&level.max_level) ||
            level.min_level <= 0 || level.min_level > level.max_level) {
            return false;
        }

        while (1) {
            const StrikerToken job_token = ReadStrikerToken();
            if (job_token.kind == STRIKER_TOKEN_TYPE &&
                job_token.text == "[/level]") {
                break;
            }
            if (job_token.kind != STRIKER_TOKEN_STRING) {
                return false;
            }

            EquipmentSkillDataUp row;
            row.character_job = getCharacterJob(job_token.text.c_str());
            std::string module_name;
            std::string data_tag;
            std::string operation;
            int scanned_value = 0;
            bool keep_scanned_value = false;
            if (row.character_job < 0 || !ReadInteger(&row.skill_index) ||
                row.skill_index <= 0 || !ReadString(&module_name) ||
                !ReadString(&data_tag) || !ReadInteger(&scanned_value) ||
                !ReadString(&operation) || !ReadInteger(&row.value_10) ||
                !DecodeSkillDataUpType(data_tag,
                                       &row.data_up_type,
                                       &keep_scanned_value) ||
                (operation != "+" && operation != "%" &&
                 operation != "-")) {
                return false;
            }
            row.module_type = getModuleType(module_name.c_str());
            row.value_08 = keep_scanned_value ? scanned_value : 0;
            row.sign_is_not_plus = operation == "+" ? 0 : 1;
            level.skill_data_up.push_back(row);
        }

        if (level.skill_data_up.empty()) {
            return false;
        }
        script->skill_data_up_.push_back(level);
        saw_level = true;
    }
}

bool ReadParentLevelPenaltySection(StrikerScript* script) {
    while (1) {
        const StrikerToken token = ReadStrikerToken();
        if (token.kind == STRIKER_TOKEN_TYPE &&
            token.text == "[/striker level penalty]") {
            return !script->parent_level_penalties_.empty();
        }
        if (token.kind != STRIKER_TOKEN_INTEGER) {
            return false;
        }

        ParentLevelPenalty row;
        row.parent_level = token.integer;
        if (!ReadInteger(&row.penalty_level) || !ReadNumber(&row.value_08) ||
            !ReadNumber(&row.value_0C) || row.parent_level <= 0 ||
            row.penalty_level <= 0) {
            return false;
        }
        script->parent_level_penalties_.push_back(row);
    }
}

bool ReadSkillPenaltySection(const char* closing_tag,
                             std::vector<TagSkillPenalty>* penalties) {
    while (1) {
        const StrikerToken token = ReadStrikerToken();
        if (token.kind == STRIKER_TOKEN_TYPE && token.text == closing_tag) {
            return penalties && !penalties->empty();
        }
        if (!penalties || token.kind != STRIKER_TOKEN_INTEGER) {
            return false;
        }

        TagSkillPenalty row;
        row.min_level = token.integer;
        std::string operation;
        if (!ReadInteger(&row.max_level) || !ReadString(&operation) ||
            !ReadInteger(&row.value) || row.min_level <= 0 ||
            row.min_level > row.max_level ||
            (operation != "+" && operation != "%" &&
             operation != "-")) {
            return false;
        }
        row.percent = operation == "%" ? 1 : 0;
        penalties->push_back(row);
    }
}

bool ReadContentsRevisionSection(StrikerScript* script) {
    while (1) {
        const StrikerToken token = ReadStrikerToken();
        if (token.kind == STRIKER_TOKEN_TYPE &&
            token.text == "[/contents revision]") {
            return !script->contents_revisions_.empty();
        }
        if (token.kind != STRIKER_TOKEN_STRING) {
            return false;
        }

        ContentsRevision row;
        row.contents_type = ContentsType::getType(token.text.c_str());
        if (row.contents_type == ContentsType::CONTENTS_NONE ||
            !ReadInteger(&row.value_04) || !ReadInteger(&row.value_08) ||
            !ReadInteger(&row.value_0C)) {
            return false;
        }
        script->contents_revisions_.push_back(row);
    }
}

bool ReadImpossibleModuleSection(StrikerScript* script) {
    while (1) {
        const StrikerToken token = ReadStrikerToken();
        if (token.kind == STRIKER_TOKEN_TYPE &&
            token.text == "[/striker module impossible]") {
            return !script->impossible_modules_.empty();
        }
        if (token.kind != STRIKER_TOKEN_STRING) {
            return false;
        }
        const ContentsType::T type = ContentsType::getType(token.text.c_str());
        if (type == ContentsType::CONTENTS_NONE) {
            return false;
        }
        script->impossible_modules_.push_back(type);
    }
}

bool ReadImpossibleIndexSection(const char* closing_tag,
                                std::vector<int>* indexes) {
    while (1) {
        const StrikerToken token = ReadStrikerToken();
        if (token.kind == STRIKER_TOKEN_TYPE && token.text == closing_tag) {
            return indexes && !indexes->empty();
        }
        if (!indexes || token.kind != STRIKER_TOKEN_INTEGER ||
            token.integer <= 0) {
            return false;
        }
        indexes->push_back(token.integer);
    }
}

bool ReadSkillMacroSection(StrikerScript* script) {
    while (1) {
        const StrikerToken token = ReadStrikerToken();
        if (token.kind == STRIKER_TOKEN_TYPE &&
            token.text == "[/striker skill macro]") {
            return !script->add_commands_.empty();
        }
        if (token.kind != STRIKER_TOKEN_INTEGER) {
            return false;
        }

        StrikerSkillAddCommand row;
        row.skill_index = token.integer;
        row.type = -1;
        int command_type = -1;
        if (!ReadInteger(&row.value_04) || !ReadInteger(&command_type) ||
            row.skill_index < 0 || row.value_04 < 0 || command_type < 0 ||
            command_type > 9) {
            return false;
        }
        row.setType(command_type);
        if (row.type != command_type) {
            return false;
        }
        script->add_commands_.push_back(row);
    }
}

bool ReadStrikerSkillSection(StrikerScript* script) {
    int skill_count = 0;
    while (1) {
        const StrikerToken token = ReadStrikerToken();
        if (token.kind == STRIKER_TOKEN_TYPE &&
            token.text == "[/striker skill]") {
            return skill_count > 0;
        }
        if (token.kind != STRIKER_TOKEN_INTEGER) {
            return false;
        }

        const int job = token.integer;
        int grow_type = 0;
        StrikerSkill row;
        int component_count = 0;
        if (!ReadInteger(&grow_type) || !ReadInteger(&row.skill_index) ||
            !ReadInteger(&row.combo_index) ||
            !ReadInteger(&row.precede_skill_index) ||
            !ReadString(&row.command) || !ReadInteger(&component_count) ||
            job < 0 || job > 255 || grow_type < 0 || grow_type > 15 ||
            row.skill_index <= 0 || row.command.empty() ||
            component_count < 0 || component_count > 128) {
            return false;
        }
        for (int index = 0; index < component_count; ++index) {
            int component_skill_index = 0;
            if (!ReadInteger(&component_skill_index) ||
                component_skill_index <= 0) {
                return false;
            }
            row.component_skill_indices.push_back(component_skill_index);
        }

        const int key = static_cast<int>(
            static_cast<uint16_t>(job) |
            (static_cast<uint32_t>(static_cast<uint16_t>(grow_type)) << 16));
        std::vector<StrikerSkill>*& rows = script->striker_skills_[key];
        if (!rows) {
            rows = new std::vector<StrikerSkill>();
        }
        for (std::vector<StrikerSkill>::const_iterator it = rows->begin();
             it != rows->end(); ++it) {
            if (it->skill_index == row.skill_index) {
                return false;
            }
        }
        rows->push_back(row);
        ++skill_count;
    }
}

}  // namespace


StrikerScript* StrikerScript::instance_ = 0;

// IDA_EA: 0x8A9D836
// IDA_NAME: _ZN13StrikerScript10getInsanceEv
// DEMANGLED: StrikerScript::getInsance(void)
StrikerScript* StrikerScript::getInsance() {
    if (!instance_) {
        instance_ = new StrikerScript();
    }
    return instance_;
}

// IDA_EA: 0x8A9D88E
// IDA_NAME: _ZN13StrikerScriptC2Ev
// DEMANGLED: StrikerScript::StrikerScript(void)
StrikerScript::StrikerScript()
    : tag_cost_time_(0),
      tag_character_setting_(0),
      striker_combo_(0),
      striker_start_time_(0),
      striker_end_time_(0),
      impossible_modules_(),
      impossible_dungeons_(),
      impossible_maps_(),
      contents_revisions_(),
      position_x_(0),
      position_y_(0),
      skill_data_up_(),
      attack_penalties_(),
      cooltime_penalties_(),
      striker_level_penalty_min_(0),
      striker_level_penalty_max_(0),
      parent_level_penalties_(),
      striker_skills_(),
      script_file_list_(0),
      add_commands_(),
      imported_(0),
      imported_alignment_(),
      common_cool_time_(0),
      direction_(),
      position_type_(0),
      upgrade_revision_(0) {
    clear();
    create();
}

// IDA_EA: 0x8A9DA28
// IDA_NAME: _ZN13StrikerScriptD2Ev
// DEMANGLED: StrikerScript::~StrikerScript()
StrikerScript::~StrikerScript() {
    destory();
}

// IDA_EA: 0x8A9DBB4
// IDA_NAME: _ZN13StrikerScript5clearEv
// DEMANGLED: StrikerScript::clear(void)
StrikerScript* StrikerScript::clear() {
    tag_cost_time_ = 0;
    tag_character_setting_ = 0;
    striker_combo_ = 0;
    striker_start_time_ = 0;
    striker_end_time_ = 500;
    for (std::map<int, std::vector<StrikerSkill>* >::iterator it =
             striker_skills_.begin();
         it != striker_skills_.end(); ++it) {
        delete it->second;
        it->second = 0;
    }
    striker_skills_.clear();
    impossible_modules_.clear();
    impossible_dungeons_.clear();
    impossible_maps_.clear();
    contents_revisions_.clear();
    skill_data_up_.clear();
    attack_penalties_.clear();
    cooltime_penalties_.clear();
    parent_level_penalties_.clear();
    add_commands_.clear();
    position_x_ = 0;
    position_y_ = 0;
    imported_ = 0;
    imported_alignment_[0] = 0;
    imported_alignment_[1] = 0;
    imported_alignment_[2] = 0;
    striker_level_penalty_min_ = 0;
    striker_level_penalty_max_ = 0;
    common_cool_time_ = 0;
    position_type_ = 0;
    upgrade_revision_ = 99;
    direction_.setType(0);
    return this;
}

// IDA_EA: 0x8A9DC70
// IDA_NAME: _ZN13StrikerScript6createEv
// DEMANGLED: StrikerScript::create(void)
StrikerScript* StrikerScript::create() {
    if (!script_file_list_) {
        script_file_list_ = new STScriptFileList();
    }
    return this;
}

// IDA_EA: 0x8A9DCBE
// IDA_NAME: _ZN13StrikerScript7destoryEv
// DEMANGLED: StrikerScript::destory(void)
int StrikerScript::destory() {
    if (script_file_list_) {
        delete script_file_list_;
    }
    script_file_list_ = 0;

    for (std::map<int, std::vector<StrikerSkill>* >::iterator it =
             striker_skills_.begin();
         it != striker_skills_.end(); ++it) {
        if (it->second) {
            delete it->second;
            it->second = 0;
        }
    }
    striker_skills_.clear();
    return 0;
}

// IDA_EA: 0x8A9DDB2
// IDA_NAME: _ZN13StrikerScript12importScriptEPKc
// DEMANGLED: StrikerScript::importScript(char const*)
int StrikerScript::importScript(const char* filename) {
    if (!loadRDARScriptFile("", filename)) {
        return 0;
    }

    clear();
    bool saw_combo = false;
    bool saw_cost_time = false;
    bool saw_direction = false;
    bool saw_end_time = false;
    bool saw_common_cool_time = false;
    bool saw_position = false;
    bool saw_upgrade_revision = false;
    bool saw_skill_data_up = false;
    bool saw_level_penalty = false;
    bool saw_attack_penalty = false;
    bool saw_cooltime_penalty = false;
    bool saw_contents_revision = false;
    bool saw_impossible_modules = false;
    bool saw_impossible_dungeons = false;
    bool saw_impossible_maps = false;
    bool saw_skill_macro = false;
    bool saw_skills = false;

    while (1) {
        const StrikerToken token = ReadStrikerToken();
        if (token.kind == STRIKER_TOKEN_EOF) {
            break;
        }
        if (token.kind != STRIKER_TOKEN_TYPE) {
            return 0;
        }

        int value = 0;
        if (token.text == "[tag mode]") {
            if (!ReadInteger(&value)) {
                return 0;
            }
        } else if (token.text == "[tag cost time]" && !saw_cost_time) {
            saw_cost_time = ReadInteger(&tag_cost_time_);
            if (!saw_cost_time || tag_cost_time_ < 0) {
                return 0;
            }
        } else if (token.text == "[tag character setting]") {
            if (!ReadInteger(&tag_character_setting_)) {
                return 0;
            }
        } else if (token.text == "[striker combo]" && !saw_combo) {
            saw_combo = ReadInteger(&striker_combo_);
            if (!saw_combo || striker_combo_ <= 0) {
                return 0;
            }
        } else if (token.text == "[striker start time]") {
            if (!ReadInteger(&striker_start_time_) || striker_start_time_ < 0) {
                return 0;
            }
        } else if (token.text == "[direction type]" && !saw_direction) {
            saw_direction = ReadInteger(&value);
            if (!saw_direction || value < 0 || value > 1) {
                return 0;
            }
            direction_.setType(value);
        } else if (token.text == "[striker end time]" && !saw_end_time) {
            saw_end_time = ReadInteger(&striker_end_time_);
            if (!saw_end_time || striker_end_time_ < 0) {
                return 0;
            }
        } else if (token.text == "[common cool time]" &&
                   !saw_common_cool_time) {
            saw_common_cool_time = ReadInteger(&common_cool_time_);
            if (!saw_common_cool_time || common_cool_time_ < 0) {
                return 0;
            }
        } else if (token.text == "[position]" && !saw_position) {
            saw_position = ReadInteger(&position_type_) &&
                           ReadInteger(&position_x_) &&
                           ReadInteger(&position_y_);
            if (!saw_position) {
                return 0;
            }
        } else if (token.text == "[upgrade revision]" &&
                   !saw_upgrade_revision) {
            saw_upgrade_revision = ReadInteger(&upgrade_revision_);
            if (!saw_upgrade_revision || upgrade_revision_ < 0) {
                return 0;
            }
        } else if (token.text == "[striker skill data up]" &&
                   !saw_skill_data_up) {
            saw_skill_data_up = ReadSkillDataUpSection(this);
            if (!saw_skill_data_up) {
                return 0;
            }
        } else if (token.text == "[striker level penalty]" &&
                   !saw_level_penalty) {
            saw_level_penalty = ReadParentLevelPenaltySection(this);
            if (!saw_level_penalty) {
                return 0;
            }
        } else if (token.text == "[striker skill attack penalty]" &&
                   !saw_attack_penalty) {
            saw_attack_penalty = ReadSkillPenaltySection(
                "[/striker skill attack penalty]", &attack_penalties_);
            if (!saw_attack_penalty) {
                return 0;
            }
        } else if (token.text == "[striker skill cooltime penalty]" &&
                   !saw_cooltime_penalty) {
            saw_cooltime_penalty = ReadSkillPenaltySection(
                "[/striker skill cooltime penalty]", &cooltime_penalties_);
            if (!saw_cooltime_penalty) {
                return 0;
            }
        } else if (token.text == "[contents revision]" &&
                   !saw_contents_revision) {
            saw_contents_revision = ReadContentsRevisionSection(this);
            if (!saw_contents_revision) {
                return 0;
            }
        } else if (token.text == "[striker module impossible]" &&
                   !saw_impossible_modules) {
            saw_impossible_modules = ReadImpossibleModuleSection(this);
            if (!saw_impossible_modules) {
                return 0;
            }
        } else if (token.text == "[striker dungeon impossible]" &&
                   !saw_impossible_dungeons) {
            saw_impossible_dungeons = ReadImpossibleIndexSection(
                "[/striker dungeon impossible]", &impossible_dungeons_);
            if (!saw_impossible_dungeons) {
                return 0;
            }
        } else if (token.text == "[striker map impossible]" &&
                   !saw_impossible_maps) {
            saw_impossible_maps = ReadImpossibleIndexSection(
                "[/striker map impossible]", &impossible_maps_);
            if (!saw_impossible_maps) {
                return 0;
            }
        } else if (token.text == "[striker skill macro]" &&
                   !saw_skill_macro) {
            saw_skill_macro = ReadSkillMacroSection(this);
            if (!saw_skill_macro) {
                return 0;
            }
        } else if (token.text == "[striker skill]" && !saw_skills) {
            saw_skills = ReadStrikerSkillSection(this);
            if (!saw_skills) {
                return 0;
            }
        } else {
            return 0;
        }
    }

    if (!saw_combo || !saw_cost_time || !saw_direction || !saw_end_time ||
        !saw_common_cool_time || !saw_position || !saw_upgrade_revision ||
        !saw_skill_data_up || !saw_level_penalty || !saw_attack_penalty ||
        !saw_cooltime_penalty || !saw_contents_revision ||
        !saw_impossible_modules || !saw_impossible_dungeons ||
        !saw_impossible_maps || !saw_skill_macro || !saw_skills) {
        return 0;
    }
    imported_ = 1;
    return 1;
}

// IDA_EA: 0x8A9E4D6
// IDA_NAME: _ZN13StrikerScript23importSkillDataUpVectorEv
// DEMANGLED: StrikerScript::importSkillDataUpVector(void)
void StrikerScript::importSkillDataUpVector() {
    std::string tag;
    skill_data_up_.clear();
    while (ScanType(tag, true) == 1 && tag == "[level]") {
        StrikerSkillDataUp row;
        row.min_level = ScanInt(static_cast<bool*>(0));
        row.max_level = ScanInt(static_cast<bool*>(0));
        importSkillDataUp(row.skill_data_up);
        skill_data_up_.push_back(row);
    }
}

// IDA_EA: 0x8A9E5D0
// IDA_NAME: _ZN13StrikerScript24importSkillAttackPenaltyEv
// DEMANGLED: StrikerScript::importSkillAttackPenalty(void)
int StrikerScript::importSkillAttackPenalty() {
    attack_penalties_.clear();
    return readSkillPenalty(attack_penalties_);
}

// IDA_EA: 0x8A9E5FC
// IDA_NAME: _ZN13StrikerScript26importSkillCoolTimePenaltyEv
// DEMANGLED: StrikerScript::importSkillCoolTimePenalty(void)
int StrikerScript::importSkillCoolTimePenalty() {
    cooltime_penalties_.clear();
    return readSkillPenalty(cooltime_penalties_);
}

// IDA_EA: 0x8A9E628
// IDA_NAME: _ZN13StrikerScript25importStrikerLevelPenaltyEv
// DEMANGLED: StrikerScript::importStrikerLevelPenalty(void)
int StrikerScript::importStrikerLevelPenalty() {
    striker_level_penalty_min_ = ScanInt(static_cast<bool*>(0));
    striker_level_penalty_max_ = ScanInt(static_cast<bool*>(0));
    return striker_level_penalty_max_;
}

// IDA_EA: 0x8A9E654
// IDA_NAME: _ZN13StrikerScript24importParentLevelPenlatyEv
// DEMANGLED: StrikerScript::importParentLevelPenlaty(void)
bool StrikerScript::importParentLevelPenlaty() {
    parent_level_penalties_.clear();
    bool success = true;
    while (1) {
        ParentLevelPenalty row;
        row.parent_level = ScanInt(&success);
        if (!success) {
            break;
        }
        row.penalty_level = ScanInt(static_cast<bool*>(0));
        row.value_08 = ScanFloat(static_cast<bool*>(0));
        row.value_0C = ScanFloat(static_cast<bool*>(0));
        parent_level_penalties_.push_back(row);
    }
    return !success;
}

// IDA_EA: 0x8A9E6CC
// IDA_NAME: _ZN13StrikerScript16readSkillPenaltyERSt6vectorI15TagSkillPenaltySaIS1_EE
// DEMANGLED: StrikerScript::readSkillPenalty(std::vector<TagSkillPenalty,std::allocator<TagSkillPenalty>> &)
bool StrikerScript::readSkillPenalty(std::vector<TagSkillPenalty>& penalties) {
    while (1) {
        bool success = true;
        TagSkillPenalty row;
        row.min_level = ScanInt(&success);
        if (!success) {
            break;
        }
        row.max_level = ScanInt(static_cast<bool*>(0));

        std::string text;
        ScanStr(&text);
        row.percent = text == "%" ? 1 : 0;
        row.value = ScanInt(static_cast<bool*>(0));
        penalties.push_back(row);
    }
    return true;
}

// IDA_EA: 0x8A9E79C
// IDA_NAME: _ZN13StrikerScript15importComboListEv
// DEMANGLED: StrikerScript::importComboList(void)
bool StrikerScript::importComboList() {
    return loadRDARScriptListFile(script_file_list_,
                                  "",
                                  "etc/LinkSystem/strikercombo.lst") == 1;
}

// IDA_EA: 0x8A9E7E0
// IDA_NAME: _ZN13StrikerScript21getStrikerSkillVectorEss
// DEMANGLED: StrikerScript::getStrikerSkillVector(short,short)
std::vector<StrikerSkill>* StrikerScript::getStrikerSkillVector(
    short job,
    short grow_type) {
    const int key = static_cast<int>(
        static_cast<uint16_t>(job) |
        (static_cast<uint32_t>(static_cast<uint16_t>(grow_type)) << 16));
    std::map<int, std::vector<StrikerSkill>* >::iterator found =
        striker_skills_.find(key);
    if (found != striker_skills_.end()) {
        return found->second;
    }
    return 0;
}

// IDA_EA: 0x8A9E868
// IDA_NAME: _ZN13StrikerScript15checkSkillIndexEssi
// DEMANGLED: StrikerScript::checkSkillIndex(short,short,int)
int StrikerScript::checkSkillIndex(short job,
                                   short grow_type,
                                   int skill_index) {
    for (int index = 0; index <= 1; ++index) {
        std::vector<StrikerSkill>* rows =
            index ? getStrikerSkillVector(job, 0)
                  : getStrikerSkillVector(job, grow_type);
        if (!rows) {
            return 0;
        }
        for (std::vector<StrikerSkill>::iterator it = rows->begin();
             it != rows->end(); ++it) {
            if (it->skill_index == skill_index) {
                return 1;
            }
        }
    }
    return 0;
}

// IDA_EA: 0x8A9E97A
// IDA_NAME: _ZN13StrikerScript13getComboIndexEssi
// DEMANGLED: StrikerScript::getComboIndex(short,short,int)
int StrikerScript::getComboIndex(short job,
                                 short grow_type,
                                 int skill_index) {
    for (int index = 0; index <= 1; ++index) {
        std::vector<StrikerSkill>* rows =
            index ? getStrikerSkillVector(job, 0)
                  : getStrikerSkillVector(job, grow_type);
        if (!rows) {
            return 0;
        }
        for (std::vector<StrikerSkill>::iterator it = rows->begin();
             it != rows->end(); ++it) {
            if (it->skill_index == skill_index) {
                return it->combo_index;
            }
        }
    }
    return 0;
}

// IDA_EA: 0x8A9EA96
// IDA_NAME: _ZN13StrikerScript20getPrecedeSkillIndexEssi
// DEMANGLED: StrikerScript::getPrecedeSkillIndex(short,short,int)
int StrikerScript::getPrecedeSkillIndex(short job,
                                        short grow_type,
                                        int skill_index) {
    std::vector<StrikerSkill>* rows = getStrikerSkillVector(job, grow_type);
    if (!rows) {
        return 0;
    }
    for (std::vector<StrikerSkill>::size_type index = 0;
         index < rows->size(); ++index) {
        if ((*rows)[index].skill_index == skill_index) {
            return (*rows)[index].precede_skill_index;
        }
    }
    return 0;
}

// IDA_EA: 0x8A9EB3A
// IDA_NAME: _ZN13StrikerScript13getAddCommandEsi
// DEMANGLED: StrikerScript::getAddCommand(short,int)
int StrikerScript::getAddCommand(short skill_index, int command_index) {
    for (std::vector<StrikerSkillAddCommand>::size_type index = 0;
         index < add_commands_.size(); ++index) {
        if (add_commands_[index].skill_index == skill_index &&
            add_commands_[index].value_04 == command_index) {
            return add_commands_[index].type;
        }
    }
    return 0;
}

// IDA_EA: 0x8A9EBEE
// IDA_NAME: _ZN13StrikerScript13isCommonSkillEsi
// DEMANGLED: StrikerScript::isCommonSkill(short,int)
int StrikerScript::isCommonSkill(short job, int skill_index) {
    std::vector<StrikerSkill>* rows = getStrikerSkillVector(job, 0);
    if (!rows) {
        return 0;
    }
    for (std::vector<StrikerSkill>::iterator it = rows->begin();
         it != rows->end(); ++it) {
        if (it->skill_index == skill_index) {
            return 1;
        }
    }
    return 0;
}
