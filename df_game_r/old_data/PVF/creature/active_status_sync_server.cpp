#include "old_data/PVF/creature/active_status_sync_server.h"
#include "common/types/code_page.h"
#include "old_data/PVF/common/datamanager/rdar_script.h"
#include "old_data/PVF/common/script_value.h"
#include "old_data/PVF/common/strict_rdar_reader.h"
#include "old_data/PVF/common/startup_schema_gate.h"
#include "old_data/PVF/data/datamanager/module_tag_table.h"
#include "infra/log/format/trace.h"

#include <string.h>

// IDA unit: 99_misc_global/SDCActiveStatusSyncCommon,
//           99_misc_global/SDCActiveStatusSyncServer,
//           99_misc_global/Global importActiveStatusTable.
// Restored in B because this is the DataManager/PVF active-status script load
// boundary used by CDataManager::init.

int ACTIVESTATUS_MAXLEVEL = 0;
int ACTIVESTATUS_DURATION[18] = {};
float ACTIVESTATUS_POWER1[36] = {};
float ACTIVESTATUS_POWER2[36] = {};
float ACTIVESTATUS_ETC_PARAMETERS[144] = {};
float ACTIVESTATUS_LEVEL_RATE_FOR_PROB = 0.0f;
float ACTIVESTATUS_LEVEL_RATE_FOR_POWER = 0.0f;
float ACTIVESTATUS_LEVEL_ABSOLUTE_RATE = 0.0f;
int LIGHTNING_TIME_PER_NUMBER = 0;
float ACTIVESTATUS_USER_TO_USER_DAMAGE_RATE = 0.0f;
float ACTIVESTATUS_USER_TO_USER_DAMAGE_RATE_DEATH_TOWER = 0.0f;
ActiveStatusLevelCorrectionData
    ACTIVESTATUS_LEVEL_CORRECTION_BY_STATUS[18] = {};

float g_physicalDamageRateConst_ = 0.0f;
float g_physicalDamageAddConst_ = 0.0f;
float g_physicalReduceRateConst_ = 0.0f;
float g_physicalReduceAddConst_ = 0.0f;
float g_physicalRandomBaseConst_ = 0.0f;
float g_physicalRandomRateConst_ = 0.0f;
float g_magicalDamageRateConst_ = 0.0f;
float g_magicalDamageAddConst_ = 0.0f;
float g_magicalReduceRateConst_ = 0.0f;
float g_magicalReduceAddConst_ = 0.0f;
float g_magicalRandomBaseConst_ = 0.0f;
float g_magicalRandomRateConst_ = 0.0f;
float g_commonElementBaseConst_ = 0.0f;
float g_commonElementRateConst_ = 0.0f;
float g_commonElementRateConstInPVP_ = 0.0f;
float g_commonElementRateConstInLadderPVP_ = 0.0f;
float g_hpIncreaseRateConst_ = 0.0f;
float g_hpRegenRateConst_ = 0.0f;
float g_mpIncreaseRateConst_ = 0.0f;
float g_mpRegenRateConst_ = 0.0f;
float g_activeStatusDamageRateConst_ = 0.0f;
float g_activeStatusDefenseRateConst_ = 0.0f;
float g_physicalDefenseAddConst_ = 0.0f;
float g_magicalDefenseAddConst_ = 0.0f;
float g_hpRegenRateAddRateConst_ = 0.0f;
float g_mpRegenRateAddRateConst_ = 0.0f;

EtcParameterServerTail::EtcParameterServerTail()
    : nation_code(0),
      has_nation_code(0),
      damage_formula_value_count(0),
      inventory_expansion_value_count(0),
      weakness_level_rate_for_prob(0),
      has_dnf12_tail(0),
      equipment_rank_apply_values(),
      equipment_rarity_apply_values() {
    memset(padding_05, 0, sizeof(padding_05));
    memset(damage_formula_tail, 0, sizeof(damage_formula_tail));
    memset(inventory_expansion, 0, sizeof(inventory_expansion));
    memset(padding_25, 0, sizeof(padding_25));
}

EtcParameterServerTail g_etcParameterServerTail;

std::vector<int> g_creature_damage_vector_;
std::map<int, float> g_creatureModuleDamageRateMap;
std::map<int, float> g_creatureIndexDamageRateMap;


extern const char* const g_module_type_start_tags[17] = {
    "[dungeon]", "[dungeon]", "[dungeon]", "[dungeon]",
    "[pvp]", "[pvp]", "[dungeon]", "[warroom]", "[dungeon]",
    "[assault]", "[death tower]", "[dungeon]", "[dungeon]",
    "[dungeon]", "[dungeon]", "[boss tower]", ""
};

extern const char* const g_module_type_end_tags[17] = {
    "[/dungeon]", "[/dungeon]", "[/dungeon]", "[/dungeon]",
    "[/pvp]", "[/pvp]", "[/dungeon]", "[/warroom]", "[/dungeon]",
    "[/assault]", "[/death tower]", "[/dungeon]", "[/dungeon]",
    "[/dungeon]", "[/dungeon]", "[/boss tower]", ""
};

extern char g_creatureScriptBaseDirectory[256];

namespace {

class ActiveStatusRdarUnloadGuard {
public:
    ActiveStatusRdarUnloadGuard() {}
    ~ActiveStatusRdarUnloadGuard() { unloadRDARScriptFile(); }

private:
    ActiveStatusRdarUnloadGuard(const ActiveStatusRdarUnloadGuard&);
    ActiveStatusRdarUnloadGuard& operator=(
        const ActiveStatusRdarUnloadGuard&);
};

bool ReadFloatValues(float* values, int count) {
    if (values == 0 || count < 0) {
        return false;
    }
    for (int index = 0; index < count; ++index) {
        if (!strict_rdar::ReadNumber(&values[index])) {
            return false;
        }
    }
    return true;
}

bool ReadIntegerValues(int* values, int count) {
    if (values == 0 || count < 0) {
        return false;
    }
    for (int index = 0; index < count; ++index) {
        if (!strict_rdar::ReadInteger(&values[index])) {
            return false;
        }
    }
    return true;
}

bool ReadStringIntegerMap(std::map<std::string, int>* output,
                          int expected_count,
                          const char* closing_tag) {
    if (output == 0 || expected_count < 0 || closing_tag == 0) {
        return false;
    }
    for (int index = 0; index < expected_count; ++index) {
        std::string name;
        int value = 0;
        if (!strict_rdar::ReadString(&name) || name.empty() ||
            !strict_rdar::ReadInteger(&value) ||
            !output->insert(std::make_pair(name, value)).second) {
            return false;
        }
    }
    return strict_rdar::ReadType(closing_tag);
}

struct ParsedActiveStatusTable {
    ParsedActiveStatusTable()
        : max_level(0),
          level_rate_for_prob(0.0f),
          level_rate_for_power(0.0f),
          level_absolute_rate(0.0f),
          lightning_time_per_number(0),
          user_to_user_damage_rate(0.0f),
          death_tower_user_to_user_damage_rate(0.0f),
          correction_count(0) {
        memset(duration, 0, sizeof(duration));
        memset(power1, 0, sizeof(power1));
        memset(power2, 0, sizeof(power2));
        memset(etc_parameters, 0, sizeof(etc_parameters));
        memset(corrections, 0, sizeof(corrections));
        memset(seen, 0, sizeof(seen));
    }

    int max_level;
    int duration[18];
    float power1[36];
    float power2[36];
    float etc_parameters[144];
    float level_rate_for_prob;
    float level_rate_for_power;
    float level_absolute_rate;
    int lightning_time_per_number;
    float user_to_user_damage_rate;
    float death_tower_user_to_user_damage_rate;
    ActiveStatusLevelCorrectionData corrections[18];
    int correction_count;
    bool seen[11];
};

void CommitDamageFormula(const float* values) {
    g_physicalDamageRateConst_ = values[0];
    g_physicalDamageAddConst_ = values[1];
    g_physicalReduceRateConst_ = values[2];
    g_physicalReduceAddConst_ = values[3];
    g_physicalRandomBaseConst_ = values[4];
    g_physicalRandomRateConst_ = values[5];
    g_magicalDamageRateConst_ = values[6];
    g_magicalDamageAddConst_ = values[7];
    g_magicalReduceRateConst_ = values[8];
    g_magicalReduceAddConst_ = values[9];
    g_magicalRandomBaseConst_ = values[10];
    g_magicalRandomRateConst_ = values[11];
    g_commonElementBaseConst_ = values[12];
    g_commonElementRateConst_ = values[13];
    g_commonElementRateConstInPVP_ = values[14];
    g_commonElementRateConstInLadderPVP_ = values[15];
    g_hpIncreaseRateConst_ = values[16];
    g_hpRegenRateConst_ = values[17];
    g_mpIncreaseRateConst_ = values[18];
    g_mpRegenRateConst_ = values[19];
    g_activeStatusDamageRateConst_ = values[20];
    g_activeStatusDefenseRateConst_ = values[21];
    g_physicalDefenseAddConst_ = values[22];
    g_magicalDefenseAddConst_ = values[23];
    g_hpRegenRateAddRateConst_ = values[24];
    g_mpRegenRateAddRateConst_ = values[25];
}

}  // namespace

// IDA_EA: 0x8096A2C
// IDA_NAME: _ZN20CreatureCommonScript5clearEv
// DEMANGLED: CreatureCommonScript::clear(void)
CreatureCommonScript* CreatureCommonScript::clear() {
    attack_constant = 0.0f;
    response_delay = 0;
    evolution_fade_in_delay = 0;
    evolution_fade_out_delay = 0;
    evolution_delay = 0;
    dying_delay = 0;
    damage.clear();
    mana.clear();
    second_per_fill_point_spend = 1;
    second_per_fill_point_charge = 1;
    max_fill_point = 100;
    fill_point_to_eat_feed = 0;
    ambient_in_room_list[0] = 0;
    ambient_in_room_list[1] = 0;
    ambient_in_main_game[0] = 0;
    ambient_in_main_game[1] = 0;
    ambient_in_pvp[0] = 0;
    ambient_in_pvp[1] = 0;
    ambient_in_room_list_time_term = 0;
    ambient_in_room_list_force_delay = 0;
    ambient_in_main_game_time_term = 0;
    ambient_in_main_game_force_delay = 0;
    ambient_in_pvp_time_term = 0;
    ambient_in_pvp_force_delay = 0;
    return this;
}

// IDA_EA: 0x8096AB4
// IDA_NAME: _ZN20CreatureCommonScriptC2Ev
// DEMANGLED: CreatureCommonScript::CreatureCommonScript(void)
CreatureCommonScript::CreatureCommonScript() : damage(), mana() {
    clear();
}

// IDA_EA: 0x8096B22
// IDA_NAME: _ZN20CreatureCommonScriptD2Ev
// DEMANGLED: CreatureCommonScript::~CreatureCommonScript()
CreatureCommonScript::~CreatureCommonScript() {}

// IDA_EA: 0x88C2233
// IDA_NAME: _Z20getModuleTypeFromTagRSs
// DEMANGLED: getModuleTypeFromTag(std::string &)
int getModuleTypeFromTag(std::string& tag) {
    for (int index = 0; index <= 16; ++index) {
        if (tag == g_module_type_start_tags[index]) {
            return index;
        }
    }
    return -1;
}

// IDA_EA: 0x8A38A08
// IDA_NAME: _Z21addCreatureModuleRate16ENUM_MODULE_TYPEf
// DEMANGLED: addCreatureModuleRate(ENUM_MODULE_TYPE,float)
float* addCreatureModuleRate(ENUM_MODULE_TYPE module_type, float rate) {
    const int module_value = static_cast<int>(module_type);
    std::map<int, float>::iterator it =
        g_creatureModuleDamageRateMap.find(module_value);
    if (it != g_creatureModuleDamageRateMap.end()) {
        rate *= it->second;
    }

    g_creatureModuleDamageRateMap[module_value] = rate;
    return &g_creatureModuleDamageRateMap[module_value];
}

// IDA_EA: 0x809510E
// IDA_NAME: _Z29prepareServerDelayCheckDamagev
// DEMANGLED: prepareServerDelayCheckDamage(void)
int prepareServerDelayCheckDamage();

// IDA_EA: 0x80966FA
// IDA_NAME: _Z33importEtcParameterScriptForServerv
// DEMANGLED: importEtcParameterScriptForServer(void)
int importEtcParameterScriptForServer();

// IDA_EA: 0x8A383F6
// IDA_NAME: _Z26importCreatureCommonScriptP20CreatureCommonScriptPKcPSt6vectorIiSaIiEE
// DEMANGLED: importCreatureCommonScript(CreatureCommonScript *,char const*,std::vector<int,std::allocator<int>> *)
int importCreatureCommonScript(CreatureCommonScript* script,
                               const char* filename,
                               std::vector<int>* damage_vector);

int prepareServerDelayCheckDamage() {
    CreatureCommonScript script;
    return importCreatureCommonScript(
               &script,
               "Creature/Common/creatureCommon.cre",
               &g_creature_damage_vector_) == 1 &&
           importEtcParameterScriptForServer() == 1;
}

int importEtcParameterScriptForServer() {
    if (loadRDARScriptFile("", "Etc/EtcParameter.etc") != 1) {
        return 0;
    }
    ActiveStatusRdarUnloadGuard unload_guard;

    const bool nkpi_schema = IsNkpiScriptPack();
    EtcParameterServerTail parsed_tail;
    bool found_formula = false;
    int script_version = -1;
    strict_rdar::Token boundary;
    while (!found_formula) {
        const strict_rdar::Token token = strict_rdar::ReadToken();
        if (token.type == DNF_TOK_EOF) {
            return 0;
        }
        if (token.type == DNF_TOK_TYPE && token.text == "[nation code]") {
            if (parsed_tail.has_nation_code != 0 ||
                !strict_rdar::ReadInteger(&parsed_tail.nation_code)) {
                return 0;
            }
            parsed_tail.has_nation_code = 1;
        } else if (token.type == DNF_TOK_TYPE &&
                   token.text == "[script version]") {
            if (script_version != -1 ||
                !strict_rdar::ReadInteger(&script_version)) {
                return 0;
            }
        }
        found_formula = token.type == DNF_TOK_TYPE &&
                        token.text == "[damage fomula constant]";
    }

    float source_values[29] = {};
    int source_count = 0;
    while (1) {
        boundary = strict_rdar::ReadToken();
        if (boundary.type == DNF_TOK_TYPE) {
            break;
        }
        if (!strict_rdar::IsNumber(boundary) || source_count >= 29) {
            return 0;
        }
        source_values[source_count++] = strict_rdar::NumberAsFloat(boundary);
    }
    if (boundary.text != "[summoned monster status up rate]") {
        return 0;
    }
    if (nkpi_schema) {
        if (source_count != 29) {
            return 0;
        }
    } else if ((script_version == 20130314 && source_count != 29) ||
               (script_version == 20120927 && source_count != 27) ||
               (script_version != 20130314 && script_version != 20120927)) {
        return 0;
    }

    float owned_values[26] = {};
    parsed_tail.damage_formula_value_count = source_count;
    if (source_count == 29) {
        memcpy(owned_values, source_values, sizeof(owned_values));
        memcpy(parsed_tail.damage_formula_tail,
               source_values + 26,
               sizeof(parsed_tail.damage_formula_tail));
    } else {
        // The 0627 layout predates the two regen-rate values introduced by
        // 0828.  Preserve its proven 24-value owner mapping and leave only
        // those two absent fields at their zero defaults.
        memcpy(owned_values, source_values, 17u * sizeof(float));
        owned_values[18] = source_values[17];
        owned_values[20] = source_values[18];
        owned_values[21] = source_values[19];
        owned_values[22] = source_values[20];
        owned_values[23] = source_values[21];
        owned_values[24] = source_values[22];
        owned_values[25] = source_values[23];
        memcpy(parsed_tail.damage_formula_tail,
               source_values + 24,
               sizeof(parsed_tail.damage_formula_tail));
    }

    bool found_inventory = false;
    while (!found_inventory) {
        const strict_rdar::Token token = strict_rdar::ReadToken();
        if (token.type == DNF_TOK_EOF) {
            return 0;
        }
        if (token.type == DNF_TOK_TYPE &&
            token.text == "[damage fomula constant]") {
            return 0;
        }
        found_inventory = token.type == DNF_TOK_TYPE &&
                          token.text == "[inventory expansion]";
    }

    if (!strict_rdar::ReadInteger(&parsed_tail.inventory_expansion[0]) ||
        !strict_rdar::ReadInteger(&parsed_tail.inventory_expansion[1])) {
        return 0;
    }
    parsed_tail.inventory_expansion_value_count = 2;
    const strict_rdar::Token inventory_tail = strict_rdar::ReadToken();
    if (inventory_tail.type == DNF_TOK_EOF) {
        if (!startup_schema_gate::ValidateEtcParameter(
                startup_schema_gate::FromNkpi(nkpi_schema),
                script_version,
                source_count,
                false) ||
            !startup_schema_gate::ValidateEtcParameterNation(
                startup_schema_gate::FromNkpi(nkpi_schema),
                parsed_tail.has_nation_code != 0,
                parsed_tail.nation_code,
                CodePage::expectedEtcParameterNationCode())) {
            return 0;
        }
        CommitDamageFormula(owned_values);
        g_etcParameterServerTail = parsed_tail;
        return 1;
    }
    if (!strict_rdar::IsInteger(inventory_tail)) {
        return 0;
    }
    parsed_tail.inventory_expansion[2] = inventory_tail.integer_value;
    parsed_tail.inventory_expansion_value_count = 3;
    if (!strict_rdar::ReadType("[/inventory expansion]") ||
        !strict_rdar::ReadType("[weakness level rate for prob]") ||
        !strict_rdar::ReadInteger(
            &parsed_tail.weakness_level_rate_for_prob) ||
        !strict_rdar::ReadType("[check equipment rank apply value]") ||
        !ReadStringIntegerMap(&parsed_tail.equipment_rank_apply_values,
                              5,
                              "[/check equipment rank apply value]") ||
        !strict_rdar::ReadType("[check equipment rarity apply value]") ||
        !ReadStringIntegerMap(&parsed_tail.equipment_rarity_apply_values,
                              7,
                              "[/check equipment rarity apply value]") ||
        !strict_rdar::ReadEndOfFile()) {
        return 0;
    }
    parsed_tail.has_dnf12_tail = 1;
    if (!startup_schema_gate::ValidateEtcParameter(
            startup_schema_gate::FromNkpi(nkpi_schema),
            script_version,
            source_count,
            true) ||
        !startup_schema_gate::ValidateEtcParameterNation(
            startup_schema_gate::FromNkpi(nkpi_schema),
            parsed_tail.has_nation_code != 0,
            parsed_tail.nation_code,
            CodePage::expectedEtcParameterNationCode()) ||
        parsed_tail.inventory_expansion[0] != 10 ||
        parsed_tail.inventory_expansion[1] != 10 ||
        parsed_tail.inventory_expansion[2] != 10 ||
        parsed_tail.weakness_level_rate_for_prob != 500) {
        return 0;
    }

    static const char* const expected_rank_names[5] = {
        "very poor", "poor", "normal", "good", "very good"};
    static const int expected_rank_values[5] = {0, 1, 2, 3, 4};
    static const char* const expected_rarity_names[7] = {
        "common", "uncommon", "rare", "unique", "epic", "chronicle",
        "legendary"};
    static const int expected_rarity_values[7] = {0, 1, 2, 3, 5, 3, 4};
    for (int index = 0; index < 5; ++index) {
        const std::map<std::string, int>::const_iterator found =
            parsed_tail.equipment_rank_apply_values.find(
                expected_rank_names[index]);
        if (found == parsed_tail.equipment_rank_apply_values.end() ||
            found->second != expected_rank_values[index]) {
            return 0;
        }
    }
    for (int index = 0; index < 7; ++index) {
        const std::map<std::string, int>::const_iterator found =
            parsed_tail.equipment_rarity_apply_values.find(
                expected_rarity_names[index]);
        if (found == parsed_tail.equipment_rarity_apply_values.end() ||
            found->second != expected_rarity_values[index]) {
            return 0;
        }
    }

    CommitDamageFormula(owned_values);
    g_etcParameterServerTail = parsed_tail;
    return 1;
}

int importCreatureCommonScript(CreatureCommonScript* script,
                               const char* filename,
                               std::vector<int>* damage_vector) {
    if (!loadRDARScriptFile(g_creatureScriptBaseDirectory, filename)) {
        return 0;
    }

    script->clear();
    damage_vector->clear();

    std::string tag;
    std::string module_tag;
    bool success = true;

    while (ScanType(tag, true) == 1) {
        if (tag == "[attack constant]") {
            script->attack_constant = ScanFloat(static_cast<bool*>(0));
        } else if (tag == "[response delay]") {
            script->response_delay = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[second per fill point spend]") {
            script->second_per_fill_point_spend =
                ScanInt(static_cast<bool*>(0));
        } else if (tag == "[second per fill point charge]") {
            script->second_per_fill_point_charge =
                ScanInt(static_cast<bool*>(0));
        } else if (tag == "[MAX fill point]") {
            script->max_fill_point = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[fill point to eat feed]") {
            script->fill_point_to_eat_feed =
                ScanInt(static_cast<bool*>(0));
        } else if (tag == "[evolution fade in delay]") {
            script->evolution_fade_in_delay =
                ScanInt(static_cast<bool*>(0));
        } else if (tag == "[evolution fade out delay]") {
            script->evolution_fade_out_delay =
                ScanInt(static_cast<bool*>(0));
        } else if (tag == "[evolution delay]") {
            script->evolution_delay = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[dying delay]") {
            script->dying_delay = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[ambient in room list]") {
            script->ambient_in_room_list[0] =
                ScanInt(static_cast<bool*>(0));
            script->ambient_in_room_list[1] =
                ScanInt(static_cast<bool*>(0));
        } else if (tag == "[ambient in room list time term]") {
            script->ambient_in_room_list_time_term = ScanInt(&success);
            if (!success || script->ambient_in_room_list_time_term < 0) {
                return 0;
            }
        } else if (tag == "[ambient in room list force delay]") {
            script->ambient_in_room_list_force_delay = ScanInt(&success);
            if (!success || script->ambient_in_room_list_force_delay < 0) {
                return 0;
            }
        } else if (tag == "[ambient in main game]") {
            script->ambient_in_main_game[0] =
                ScanInt(static_cast<bool*>(0));
            script->ambient_in_main_game[1] =
                ScanInt(static_cast<bool*>(0));
        } else if (tag == "[ambient in main game time term]") {
            script->ambient_in_main_game_time_term = ScanInt(&success);
            if (!success || script->ambient_in_main_game_time_term < 0) {
                return 0;
            }
        } else if (tag == "[ambient in main game force delay]") {
            script->ambient_in_main_game_force_delay = ScanInt(&success);
            if (!success || script->ambient_in_main_game_force_delay < 0) {
                return 0;
            }
        } else if (tag == "[ambient in pvp]") {
            script->ambient_in_pvp[0] =
                ScanInt(static_cast<bool*>(0));
            script->ambient_in_pvp[1] =
                ScanInt(static_cast<bool*>(0));
        } else if (tag == "[ambient in pvp time term]") {
            script->ambient_in_pvp_time_term = ScanInt(&success);
            if (!success || script->ambient_in_pvp_time_term < 0) {
                return 0;
            }
        } else if (tag == "[ambient in pvp force delay]") {
            script->ambient_in_pvp_force_delay = ScanInt(&success);
            if (!success || script->ambient_in_pvp_force_delay < 0) {
                return 0;
            }
        } else if (tag == "[damage]") {
            script->damage.clear();
            while (1) {
                const int value = ScanInt(&success);
                if (!success) {
                    break;
                }
                script->damage.push_back(value);
                damage_vector->push_back(value);
            }
        } else if (tag == "[mana]") {
            script->mana.clear();
            while (1) {
                const int value = ScanInt(&success);
                if (!success) {
                    break;
                }
                script->mana.push_back(value);
            }
        } else if (tag == "[module damage percent]") {
            g_creatureModuleDamageRateMap.clear();
            while (ScanStr(&module_tag) == 1) {
                const int value = ScanInt(&success);
                if (!success) {
                    break;
                }
                const int module_type = getModuleTypeFromTag(module_tag);
                addCreatureModuleRate(static_cast<ENUM_MODULE_TYPE>(module_type),
                                      static_cast<float>(value) / 100.0f);
            }
        } else if (tag == "[assault creature damage penalty]") {
            g_creatureIndexDamageRateMap.clear();
            while (1) {
                const int index = ScanInt(&success);
                if (!success) {
                    break;
                }
                const int value = ScanInt(&success);
                if (!success) {
                    break;
                }
                g_creatureIndexDamageRateMap[index] =
                    static_cast<float>(value) / 100.0f;
            }
        } else {
            LogManager::logFormat(
                0,
                "../RDARScriptObject.cpp",
                "importCreatureCommonScript",
                0x2701,
                "script loading failed. | file <%s> tag <%s>",
                filename,
                tag.c_str());
            return 0;
        }
    }

    return 1;
}

// IDA_EA: 0x8906F88
// IDA_NAME: _Z23importActiveStatusTablePKc
// DEMANGLED: importActiveStatusTable(char const*)
int importActiveStatusTable(const char* filename) {
    if (!loadRDARScriptFile("", filename)) {
        LogManager::logFormat(0,
                                      "../RDARScriptEtcParameter.cpp",
                                      "importActiveStatusTable",
                                      0x162B,
                                      "ERROR : %s",
                                      filename);
        return 0;
    }
    ActiveStatusRdarUnloadGuard unload_guard;
    ParsedActiveStatusTable parsed;

    while (1) {
        const strict_rdar::Token tag = strict_rdar::ReadToken();
        if (tag.type == DNF_TOK_EOF) {
            break;
        }
        if (tag.type != DNF_TOK_TYPE) {
            return 0;
        }

        int section = -1;
        if (tag.text == "[active status max level]") {
            section = 0;
            if (parsed.seen[section] ||
                !strict_rdar::ReadInteger(&parsed.max_level)) {
                return 0;
            }
        } else if (tag.text == "[active status duration]") {
            section = 1;
            if (parsed.seen[section] ||
                !ReadIntegerValues(parsed.duration, 18)) {
                return 0;
            }
        } else if (tag.text == "[active status power 1]") {
            section = 2;
            if (parsed.seen[section] || !ReadFloatValues(parsed.power1, 36)) {
                return 0;
            }
        } else if (tag.text == "[active status power 2]") {
            section = 3;
            if (parsed.seen[section] || !ReadFloatValues(parsed.power2, 36)) {
                return 0;
            }
        } else if (tag.text == "[active status etc parameters]") {
            section = 4;
            if (parsed.seen[section] ||
                !ReadFloatValues(parsed.etc_parameters, 144)) {
                return 0;
            }
        } else if (tag.text == "[active status level rate for prob]") {
            section = 5;
            int value = 0;
            if (parsed.seen[section] || !strict_rdar::ReadInteger(&value)) {
                return 0;
            }
            parsed.level_rate_for_prob = static_cast<float>(value) * 0.01f;
        } else if (tag.text == "[active status level rate for power]") {
            section = 6;
            int value = 0;
            if (parsed.seen[section] || !strict_rdar::ReadInteger(&value)) {
                return 0;
            }
            parsed.level_rate_for_power = static_cast<float>(value) * 0.01f;
        } else if (tag.text == "[active status level absolute rate]") {
            section = 7;
            int value = 0;
            if (parsed.seen[section] || !strict_rdar::ReadInteger(&value)) {
                return 0;
            }
            parsed.level_absolute_rate = static_cast<float>(value) * 0.01f;
        } else if (tag.text == "[lightning time per number]") {
            section = 8;
            if (parsed.seen[section] ||
                !strict_rdar::ReadInteger(
                    &parsed.lightning_time_per_number)) {
                return 0;
            }
        } else if (tag.text ==
                   "[active status user to user damage rate]") {
            section = 9;
            if (parsed.seen[section] ||
                !strict_rdar::ReadNumber(&parsed.user_to_user_damage_rate)) {
                return 0;
            }
        } else if (tag.text ==
                   "[dead tower active status user to user damage rate]") {
            section = 10;
            if (parsed.seen[section] ||
                !strict_rdar::ReadNumber(
                    &parsed.death_tower_user_to_user_damage_rate)) {
                return 0;
            }
        } else if (tag.text ==
                   "[conrection active status rate follow level]") {
            std::string status_name;
            int rate = 0;
            if (!strict_rdar::ReadString(&status_name) ||
                !strict_rdar::ReadInteger(&rate)) {
                return 0;
            }
            const int status = getActiveStatusToEnumValue(status_name);
            if (status < 0 || status >= 18 ||
                parsed.corrections[status].present != 0) {
                return 0;
            }
            parsed.corrections[status].rate = rate;
            parsed.corrections[status].present = 1;
            ++parsed.correction_count;
            continue;
        } else {
            return 0;
        }
        parsed.seen[section] = true;
    }

    for (int section = 0; section < 11; ++section) {
        if (!parsed.seen[section]) {
            return 0;
        }
    }
    if (!startup_schema_gate::ValidateActiveStatus(
            startup_schema_gate::FromNkpi(IsNkpiScriptPack()),
            parsed.correction_count,
            parsed.corrections[10].present != 0,
            parsed.corrections[10].rate,
            parsed.corrections[17].present != 0,
            parsed.corrections[17].rate)) {
        return 0;
    }

    ACTIVESTATUS_MAXLEVEL = parsed.max_level;
    memcpy(ACTIVESTATUS_DURATION, parsed.duration, sizeof(parsed.duration));
    memcpy(ACTIVESTATUS_POWER1, parsed.power1, sizeof(parsed.power1));
    memcpy(ACTIVESTATUS_POWER2, parsed.power2, sizeof(parsed.power2));
    memcpy(ACTIVESTATUS_ETC_PARAMETERS,
           parsed.etc_parameters,
           sizeof(parsed.etc_parameters));
    ACTIVESTATUS_LEVEL_RATE_FOR_PROB = parsed.level_rate_for_prob;
    ACTIVESTATUS_LEVEL_RATE_FOR_POWER = parsed.level_rate_for_power;
    ACTIVESTATUS_LEVEL_ABSOLUTE_RATE = parsed.level_absolute_rate;
    LIGHTNING_TIME_PER_NUMBER = parsed.lightning_time_per_number;
    ACTIVESTATUS_USER_TO_USER_DAMAGE_RATE =
        parsed.user_to_user_damage_rate;
    ACTIVESTATUS_USER_TO_USER_DAMAGE_RATE_DEATH_TOWER =
        parsed.death_tower_user_to_user_damage_rate;
    memcpy(ACTIVESTATUS_LEVEL_CORRECTION_BY_STATUS,
           parsed.corrections,
           sizeof(parsed.corrections));
    return 1;
}

// IDA_EA: 0x8234870
// IDA_NAME: _ZN25SDCActiveStatusSyncCommonC2Ev
// DEMANGLED: SDCActiveStatusSyncCommon::SDCActiveStatusSyncCommon(void)
SDCActiveStatusSyncCommon::SDCActiveStatusSyncCommon() {}

// IDA_EA: 0x8234876
// IDA_NAME: _ZN25SDCActiveStatusSyncCommonD2Ev
// DEMANGLED: SDCActiveStatusSyncCommon::~SDCActiveStatusSyncCommon()
SDCActiveStatusSyncCommon::~SDCActiveStatusSyncCommon() {}

// IDA_EA: 0x808E13C
// IDA_NAME: _ZN25SDCActiveStatusSyncServer22loadActiveStatusScriptEv
// DEMANGLED: SDCActiveStatusSyncServer::loadActiveStatusScript(void)
int SDCActiveStatusSyncServer::loadActiveStatusScript() {
    return importActiveStatusTable("Etc/ActiveStatusTable_ex.etc");
}

// IDA_EA: 0x823487C
// IDA_NAME: _ZN25SDCActiveStatusSyncServerC2Ev
// DEMANGLED: SDCActiveStatusSyncServer::SDCActiveStatusSyncServer(void)
SDCActiveStatusSyncServer::SDCActiveStatusSyncServer()
    : SDCActiveStatusSyncCommon() {}

// IDA_EA: 0x8234890
// IDA_NAME: _ZN25SDCActiveStatusSyncServerD2Ev
// DEMANGLED: SDCActiveStatusSyncServer::~SDCActiveStatusSyncServer()
SDCActiveStatusSyncServer::~SDCActiveStatusSyncServer() {}
