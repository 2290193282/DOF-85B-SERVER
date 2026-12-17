#ifndef OLDSRV_OLD_DATA_PVF_N_QUEST_QUEST_SKILL_SCRIPT_H_
#define OLDSRV_OLD_DATA_PVF_N_QUEST_QUEST_SKILL_SCRIPT_H_

#include <stddef.h>
#include <stdint.h>

#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "common/config.h"
#include "old_game/player/core/character_misc_data.h"
#include "old_game/world/region/world_area_types.h"
#include "old_game/dungeon/instance/dungeon_pvp_value_types.h"
#include "old_game/activity/schedule/event_value_types.h"
#include "old_data/PVF/npc/interactive_dialog_script.h"
#include "infra/concurrent/timer/daily_schedule_manager.h"
#include "common/manager/global_tools.h"

#include "old_data/PVF/skill/skill_script.h"

// IDA unit: 99_misc_global/MonsterKillItem.
// The eight signed dwords and their clear defaults are recovered from
// 0x869383A; this is a real quest parser value, not opaque storage.
struct MonsterKillItem {
    MonsterKillItem();
    ~MonsterKillItem();

    MonsterKillItem* clear();

    int target_type;
    int monster_index;
    int required_count;
    int current_count;
    int map_index;
    int difficulty;
    int value_18;
    int value_1c;
};

// IDA unit: 08_quest_skill_growth/QuestScript exception-quest list.
// The original reader currently emits the urgent exception value (0); the
// enum remains typed so vector element width and parser ownership are explicit.
enum ENUM_QUEST_EXCEPTION_TYPE {
    QUEST_EXCEPTION_URGENT = 0
};

// DNF quest trigger values published by the client quest importer.  The
// sparse values are intentional: intermediate client conditions are not part
// of this PVF revision and must not be renumbered to make the enum contiguous.
enum ENUM_QUEST_CONDITION_TYPE {
    QUEST_CONDITION_SEEKING = 0,
    QUEST_CONDITION_UNDER_CLEAR = 1,
    QUEST_CONDITION_HUNT_MONSTER = 2,
    QUEST_CONDITION_CLEAR_MAP = 3,
    QUEST_CONDITION_MEET_NPC = 4,
    QUEST_CONDITION_PVP_RANK = 5,
    QUEST_CONDITION_HUNT_ENEMY = 6,
    QUEST_CONDITION_POWERWAR_WIN = 7,
    QUEST_CONDITION_POWERWAR_POINT = 8,
    QUEST_CONDITION_MOBILE = 9,
    QUEST_CONDITION_USE_ITEM = 10,
    QUEST_CONDITION_GET_SCORE = 11,
    QUEST_CONDITION_CLEAR_QUEST = 12,
    QUEST_CONDITION_CHECK_TIME = 13,
    QUEST_CONDITION_CHECK_LIFE = 14,
    QUEST_CONDITION_AMPLIFY_ITEM = 15,
    QUEST_CONDITION_DISJOINT_ITEM = 16,
    QUEST_CONDITION_EQUIPPED_ITEM = 17,
    QUEST_CONDITION_GET_ITEM = 18,
    QUEST_CONDITION_CUSTOM_QUEST = 19,
    QUEST_CONDITION_SEND_CHATTING = 20,
    QUEST_CONDITION_TURN_GOLD_CARD = 21,
    QUEST_CONDITION_USE_FORTUNE_COIN = 22,
    QUEST_CONDITION_MEET_SECRET_NPC = 23,
    QUEST_CONDITION_UI_EVENT = 24,
    QUEST_CONDITION_SEEK_AND_MEET_NPC = 25,
    QUEST_CONDITION_ASSAULT_COUNT = 26,
    QUEST_CONDITION_LEVEL_UP = 31,
    QUEST_CONDITION_MEET_APC = 35,
    QUEST_CONDITION_QUEST_ACCEPT = 38,
    QUEST_CONDITION_FIRST_GROW = 40,
    QUEST_CONDITION_AWAKENING = 41,
    QUEST_CONDITION_RAID_PHASE_CLEAR = 42
};

enum ENUM_QUEST_ADDITIONAL_ACCEPT_CONDITION {
    QUEST_ADDITIONAL_ACCEPT_DECIDE_LEVEL_EVENT = 0
};

enum ENUM_QUEST_NPC_VISIBILITY_CONDITION {
    QUEST_NPC_VISIBILITY_ON_ACCEPT = 0,
    QUEST_NPC_VISIBILITY_ON_CLEAR = 1
};

// One [npc visibility] record.  The official client stores an ordered unique
// NPC set plus the quest transition and requested visible state.
struct QuestNpcVisibility {
    QuestNpcVisibility();

    bool visible;
    ENUM_QUEST_NPC_VISIBILITY_CONDITION condition;
    std::set<int> npc_indices;
};

// IDA unit: 08_quest_skill_growth/QuestScript.
// Layout is reconstructed from the constructor/destructor/copy body at
// 0x836DEBA/0x836E4E2/0x836EAF0/0x837ADC8 and checked on the old i386 ABI.
class QuestScript {
public:
    QuestScript();
    QuestScript(const QuestScript& other);
    ~QuestScript();

    QuestScript* clear();
    std::string* getName(ENUM_CHARACTERJOB job);
    std::string* getRequestMessage(ENUM_CHARACTERJOB job);
    std::string* getConditionMessage(ENUM_CHARACTERJOB job);
    std::string* getSolveMessage(ENUM_CHARACTERJOB job);
    bool destroy();

    int quest_index;
    std::string name;
    std::string request_message;
    std::string condition_message;
    std::string solve_message;
    int job_message_enabled;
    std::string* job_names[oldsrv::config::kCharacterJobCount];
    std::string* job_request_messages[oldsrv::config::kCharacterJobCount];
    std::string* job_condition_messages[oldsrv::config::kCharacterJobCount];
    std::string* job_solve_messages[oldsrv::config::kCharacterJobCount];
    std::vector<std::string> substitutive_names;
    int quest_grade;
    int quest_type;
    int value_0fc;
    int value_100;
    int value_104;
    int value_108;
    int value_10c;
    int value_110;
    std::vector<stQuestTargetCharacter_t> target_characters;
    int value_120;
    int value_124;
    bool value_128;
    std::vector<std::vector<int> > conditions;
    std::vector<int> condition_values;
    int value_144;
    int value_148;
    int value_14c;
    bool value_150;
    int value_154;
    std::vector<DungeonClearItem> dungeon_clear_items;
    std::vector<MonsterKillItem> monster_kill_items;
    AppearMap appear_map;
    std::vector<std::pair<int, int> > depend_give_items;
    std::vector<AdditionalDungeonInfo> additional_dungeon_info;
    int value_198;
    int value_19c;
    std::vector<int> limit_dungeon_indices;
    std::vector<std::string> value_1ac;
    std::map<int, std::pair<std::string, std::string> > value_1b8;
    std::vector<int> value_1d0;
    bool value_1dc;
    int value_1e0;
    int value_1e4;
    std::vector<int> value_1e8;
    int value_1f4;
    std::vector<RewardItemInfo> reward_items;
    int value_204;
    std::vector<RewardItemInfo> light_reward_items;
    std::vector<InteractiveDialogScript> interactive_dialogs;
    std::vector<dungeonEventHanaseStruct> dungeon_event_dialogs;
    std::vector<int> clear_reward_items;
    int value_238;
    std::vector<int> relation_quest_indices;
    int value_248;
    bool value_24c;
    bool exposed_by_npc;
    bool event;
    int auto_display[3];
    bool has_substitutive_names;
    uint8_t difficulty;
    int gold_multiple;
    std::string mail_sender;
    int mail_value_268;
    int mail_value_26c;
    int mail_value_270;
    int mail_value_274;
    // IDA importQuestScript @0x8A61813 stores the raw ScanInt byte at
    // 13-job +0x278; the clear body writes -1 there.  This is a signed sentinel,
    // not a C++ bool (which would collapse -1 to true).
    int8_t mail_time;
    std::string mail_title;
    std::string mail_contents;
    std::vector<int> mail_enclose;
    bool cant_giveup;
    bool searching_information;
    // The 13-job layout writes 0xFF at +0x292. Values 0/1
    // select a PowerWar side rule; 0xFF means this quest has no side rule.
    uint8_t belong_to_winning_power;
    int grow_number;
    bool value_298;
    int online;
    uint16_t quest_point;
    uint16_t quest_piece;
    int go_guide[4];
    std::string go_guide_message;
    PostalReward postal_reward;
    int expert_job_level;
    int expert_job_level_max;
    std::map<int, std::pair<int, int> > change_dungeon_info;
    bool has_change_dungeon_info_message;
    std::string change_dungeon_info_message;
    std::vector<ENUM_QUEST_EXCEPTION_TYPE> exception_quest_types;
    std::vector<_DailySchedule> schedules;
    std::string value_308;
    bool value_30c;
    std::vector<int> hide_npc_on_clear;
    std::vector<int> show_npc_on_clear;
    bool show_click_on_complete_npc;
    // Preserve the complete 0x32c-byte legacy object prefix.  Without this
    // explicit tail, C++ places the first extension byte into the old class's
    // three bytes of trailing alignment padding at +0x329.
    uint8_t reserved_329[3];

    // DNF quest importer extension.  This is an append-only ABI region; the
    // complete 0x32c-byte legacy prefix above remains byte-for-byte stable.
    bool account_quest;
    std::set<int> account_collision_quest_indices;
    std::vector<QuestNpcVisibility> npc_visibility_rules;
    std::set<ENUM_QUEST_ADDITIONAL_ACCEPT_CONDITION>
        additional_accept_conditions;
    bool is_not_clear_level_up_system;
    int no_dungeon_name;
    std::string before_request_message;
    int show_quest_on_event;
};

// IDA_EA: 0x8A6143F
// IDA_NAME: _Z10ScanJobStrPSsPS_
// DEMANGLED: ScanJobStr(std::string *,std::string **)
int ScanJobStr(std::string* output, std::string** job_strings);

// IDA_EA: 0x8A61813
// IDA_NAME: _Z17importQuestScriptP11QuestScriptPKc
// DEMANGLED: importQuestScript(QuestScript *,char const*)
int importQuestScript(QuestScript* script, const char* filename);

// IDA_EA: 0x8A65DA5
// IDA_NAME: _Z15ScanRewardItemsRSt6vectorI14RewardItemInfoSaIS0_EESs
// DEMANGLED: ScanRewardItems(std::vector<RewardItemInfo,...> &,std::string)
bool ScanRewardItems(std::vector<RewardItemInfo>& output,
                     std::string closing_tag);

static_assert(sizeof(MonsterKillItem) == 0x20u,
              "MonsterKillItem IDA ABI size must stay 0x20");
static_assert(offsetof(QuestNpcVisibility, visible) == 0x00u &&
                  offsetof(QuestNpcVisibility, condition) == 0x04u &&
                  offsetof(QuestNpcVisibility, npc_indices) == 0x08u &&
                  sizeof(QuestNpcVisibility) == 0x20u,
              "QuestNpcVisibility i386 ABI mismatch");
static_assert(offsetof(QuestScript, value_0fc) == 0x0fcu &&
                  offsetof(QuestScript, value_120) == 0x120u &&
                  offsetof(QuestScript, value_198) == 0x198u &&
                  offsetof(QuestScript, mail_time) == 0x278u &&
                  offsetof(QuestScript, value_308) == 0x308u,
              "QuestScript offset-named fields must match the 13-job layout");
static_assert(
    offsetof(QuestScript, belong_to_winning_power) ==
        0x282u + 4u * sizeof(std::string*) *
                     (oldsrv::config::kCharacterJobCount - 12),
    "QuestScript trailing fields must follow all per-job message pointers");
static_assert(
    sizeof(QuestScript) ==
        0x36cu + 4u * sizeof(std::string*) *
                     (oldsrv::config::kCharacterJobCount - 12),
    "QuestScript size must follow the configured job count");
static_assert(offsetof(QuestScript, belong_to_winning_power) == 0x292u &&
                  offsetof(QuestScript, show_click_on_complete_npc) == 0x328u &&
                  offsetof(QuestScript, account_quest) == 0x32cu &&
                  offsetof(QuestScript, account_collision_quest_indices) ==
                      0x330u &&
                  offsetof(QuestScript, npc_visibility_rules) == 0x348u &&
                  offsetof(QuestScript, additional_accept_conditions) ==
                      0x354u &&
                  offsetof(QuestScript, is_not_clear_level_up_system) ==
                      0x36cu &&
                  offsetof(QuestScript, no_dungeon_name) == 0x370u &&
                  offsetof(QuestScript, before_request_message) == 0x374u &&
                  offsetof(QuestScript, show_quest_on_event) == 0x378u &&
                  sizeof(QuestScript) == 0x37cu,
              "DNF12 13-job QuestScript layout mismatch");

#endif  // OLDSRV_OLD_DATA_PVF_N_QUEST_QUEST_SKILL_SCRIPT_H_
