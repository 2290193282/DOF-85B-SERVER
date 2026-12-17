#include "common/types/compiler_symbol.h"
#ifndef DNF_DATAMANAGER_MAP_RUNTIME_H_
#define DNF_DATAMANAGER_MAP_RUNTIME_H_

#include <stddef.h>
#include <stdint.h>
#include <ext/hash_map>
#include <list>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "old_data/PVF/aicharacter/datamanager/ai_character_script.h"
#include "old_data/PVF/data/datamanager/required_item.h"
#include "old_game/world/region/world_area_types.h"
#include "old_game/world/region/world_value_types.h"
#include "old_game/economy/shop/npc_dialog_value_types.h"
#include "old_game/dungeon/instance/dungeon_pvp_value_types.h"
#include "old_game/social/party/hell_party_group_types.h"
#include "old_game/activity/schedule/event_value_types.h"
#include "old_data/PVF/map/back_ani_script.h"
#include "old_data/PVF/map/map_script_types.h"
#include "old_data/PVF/map/map_extension_script.h"
#include "old_data/PVF/dungeon/dungeon_script_value_types.h"
#include "old_data/PVF/dungeon/dungeon_exp_bonus_monster.h"
#include "old_data/PVF/dungeon/linked_dungeon_script.h"
#include "old_data/PVF/dungeon/maze_script.h"
#include "infra/concurrent/timer/daily_schedule_manager.h"
#include "old_game/activity/reward/advance_altar_timeline_parameter.h"

namespace advancealtar {
class ProcStage;
}

namespace WongWork {
class CBossTower;
}

HellPartyGroupOrderMapPool* Get_instance_groupOrder_map_pool()
    __asm__(DNF_COMPILER_SYMBOL("_Z32Get_instance_groupOrder_map_poolv"));

void procSpecialPassiveObject(SPOBJ_ACTION_DATAS& action,
                              STAssignSpecialPassiveObj& object,
                              int map_index);

// IDA unit: 12_pvf_datamanager_scripts/STMapScript.
// IDA_EA: 0x836CC94, 0x836C688, 0x89DCF54.
struct STMapScript {
    STMapScript();
    STMapScript(const STMapScript& rhs);
    ~STMapScript();
    STMapScript* Clear();

    int32_t map_index;
    std::list<int> dungeon_indices;
    int32_t map_type;
    std::vector<std::pair<int, int> > greed_cells;
    std::list<STAssignAnimation> animations;
    std::list<STQuestAnimation> quest_animations;
    std::list<STAssignPassiveObject> passive_objects;
    std::vector<STAssignMonster> monsters;
    std::vector<STAssignMonster> additional_monsters;
    int32_t champion;
    std::list<STAssignItem> items;
    std::list<STAssignSpecialPassiveObj> special_passive_objects;
    std::vector<AssignNpc> npcs;
    int32_t elemental_property;
    std::vector<std::string> tiles;
    std::vector<std::string> extended_tiles;
    int32_t far_sight_scroll;
    int32_t middle_sight_scroll;
    int32_t near_sight_scroll;
    int32_t value_094;
    int32_t value_098;
    int32_t value_09c;
    std::vector<BackAniScript> background_animations;
    std::vector<BackGroundEffect> background_effects;
    std::vector<BackGroundEffectBlock> background_effect_blocks;
    std::vector<STDialog> dialogs;
    int32_t absolute_start_path;
    uint8_t block_path_0;
    uint8_t block_path_1;
    uint8_t block_path_2;
    uint8_t block_path_3;
    uint8_t tile_upper;
    uint8_t reserved_0d9;
    uint8_t reserved_0da;
    uint8_t reserved_0db;
    std::vector<TownPath> town_paths;
    std::vector<MapArea> map_areas;
    std::vector<TownPath> town_path_links;
    // [pathgate pos] and [pathgate recognize range].  CMap::set_map copies
    // these two 4x2 integer grids verbatim into its +0x2c/+0x4c members.
    int32_t pathgate_positions[4][2];        // +0x100
    int32_t pathgate_recognize_ranges[4][2]; // +0x120
    MapArea dungeon_start_area;
    MapArea value_15c_area;
    int32_t value_178;
    int32_t value_17c;
    std::vector<std::pair<int, int> > camera_recovery_objects;
    std::string opening_bgm;
    int32_t opening_bgm_index;
    std::vector<std::string> sound_files;
    std::string directory;
    std::string show_dust_left;
    std::string show_dust_right;
    uint8_t sort_bottom;
    uint8_t reserved_1ad;
    uint8_t reserved_1ae;
    uint8_t reserved_1af;
    std::string map_name;
    int32_t player_number_min;
    int32_t player_number_max;
    MapArea pvp_start_area_0;
    MapArea pvp_start_area_1;
    MapArea pvp_start_area_2;
    MapArea pvp_start_area_3;
    MapArea pvp_start_area_4;
    uint8_t pvp_start_area_by_party_slot;
    uint8_t map_move_keep_state_axis_x;
    uint8_t map_move_keep_state_axis_y;
    uint8_t map_move_keep_state_axis_z;
    int32_t shadow_type;
    std::vector<STRivalMapData> rival_positions;
    std::vector<STAICharacterMapArrangeData> apc_arrangements;
    int32_t apc_random_point;
    std::string map_loading_image_path;
    int32_t value_270;
    int32_t value_274;
    std::vector<STRivalMapData> event_monster_positions;
    int32_t heroes_mode_map_index;
    std::vector<STAssignBloodSystem> blood_systems;
    std::vector<STAssignBloodPhaseTime> blood_phase_times;
    std::vector<STAssignDefenseSystem> defense_systems;
    std::vector<STAssignDefensePhaseTime> defense_phase_times;
    std::map<char, std::vector<TournamentMonster> > tournament_monsters;
    std::vector<TournamentStartPos> tournament_start_area_1;
    std::vector<TournamentStartPos> tournament_start_area_2;
    std::vector<StaticStartPos> static_player_start_positions;
    std::vector<StaticStartPos> static_player_start_positions_alt;
    std::map<int, MapArea> limit_player_move_areas;
    std::vector<STAttackedMonster> attacked_monsters;
    int32_t max_monster_drop_exception;
    int32_t max_monster_count_exception;
    int32_t background_pos;
    advancealtar::TimeLine advance_altar_timeline;
    std::string map_dialog;
    int32_t value_350;
    int32_t value_354;
    uint8_t value_358;
    // 0828 [tournament enemies] retains whether each party-size table owns
    // monster definitions (role 0) or APC definitions (role 5).  Reuse the
    // two existing padding bytes so the restored STMapScript ABI stays fixed.
    uint8_t tournament_enemy_role_bases[2];
    uint8_t reserved_35b;
    int32_t customized_screen_edge_left;
    int32_t customized_screen_edge_right;
    int32_t customized_screen_edge_top;
    int32_t customized_screen_edge_bottom;
    uint8_t value_36c;
    uint8_t value_36d;
    uint8_t value_36e;
    uint8_t reserved_36f;
    std::string value_370;
    int32_t value_374;
    int32_t value_378;
    // Official DNF12 schema tail.  The recovered 0x37c prefix above is
    // immutable; later map semantics are owned directly by this script.
    MapExtensionScript extension;                         // +0x37c
};

#if defined(__i386__)
static_assert(offsetof(STMapScript, extension) == 0x37cu,
              "STMapScript legacy prefix size drift");
static_assert(sizeof(STMapScript) == 0x5d4u,
              "STMapScript DNF12 i386 size drift");
static_assert(offsetof(STMapScript, dungeon_indices) == 0x04u,
              "STMapScript dungeon-index list offset drift");
static_assert(offsetof(STMapScript, greed_cells) == 0x10u,
              "STMapScript greed-cell vector offset drift");
static_assert(offsetof(STMapScript, dungeon_start_area) == 0x140u,
              "STMapScript dungeon-start area offset drift");
static_assert(offsetof(STMapScript, dungeon_start_area) +
                      offsetof(MapArea, width) == 0x148u,
              "STMapScript dungeon-start width offset drift");
#endif

struct CMapLayoutChecks;

// IDA unit: 05_world_enter_village/CMap.
// IDA_EA: C2 0x834DCDA, D2 0x834DEF6, destroy 0x834E13E,
// set_map 0x834E18A.
class CMap {
public:
    CMap();
    ~CMap();
    void destroy();
    int set_map(STMapScript script);
    int get_index() const;
    int get_map_type() const;
    bool canUseCoin() const;
    bool canUseStackableItem(int item_id) const;
    int getTournamentEnemyRoleBase(int party_member_count) const;
    // RECONSTRUCTED_0828: [combo training] is stored in the first byte of
    // the legacy CMap tail padding.  This preserves sizeof(CMap)==0x130
    // while giving CMD577/578 a map-owned authorization boundary.
    bool isComboTraining() const;
    // IDA_EA: 0x8134796 / 0x81508C6 / 0x81508F0 / 0x81508FC.
    std::list<_mapMonster> get_monster_list() const;
    std::list<_mapItem> get_item_list() const;
    // IDA_EA: 0x8373F08.  The original 0x0b-byte body returns the embedded
    // +0x24 dungeon list by reference; callers retain CMap ownership.
    const std::list<int>& getDungeonLists() const;
    bool HasPassiveObject(int object_id) const;
    int getAPCRandomPoint() const;
    const std::vector<STAICharacterMapArrangeData>& getAICharacters() const;
    int getAssignedNPCCount() const;
    int GetBossCount() const;
    std::list<_mapMonster> get_condition_monster_list() const;
    // IDA_EA: 0x834ECAA
    // IDA_NAME: _ZNK4CMap13CheckEntranceEi
    // DEMANGLED: CMap::CheckEntrance(int)const
    int CheckEntrance(int entrance) const;

    int insert_monster(STAssignMonster monster, int special_passive_index);
    void insert_condition_monster(STAssignMonster monster);
    int insert_item(int item_id,
                    int item_count,
                    int drop_id,
                    int special_passive_index);

    // IDA_EA: 0x834EBDA
    // IDA_NAME: _ZNK4CMap14box_item_indexESt4listISt4pairIiiESaIS2_EE
    // DEMANGLED: CMap::box_item_index(std::list<std::pair<int,int>,std::allocator<std::pair<int,int>>>)const
    int box_item_index(std::list<std::pair<int, int> > item_boxes) const;

    // IDA_EA: 0x834E9A6
    // IDA_NAME: _ZNK4CMap20checkFitInPathObjectEii
    // DEMANGLED: CMap::checkFitInPathObject(int,int)const
    int checkFitInPathObject(int pos_x, int pos_y) const;

    // IDA_EA: 0x834ED1E
    // IDA_NAME: _ZN4CMap7destoryEv
    // The misspelling is part of the original exported ABI.
    void destory();
private:
    friend struct CMapLayoutChecks;
    friend class WarField;
    // ProcStage's start path retains the CMap-owned advance-altar timeline
    // pointer at +0x0f4.  Keep the original owner relation explicit.
    friend class advancealtar::ProcStage;
    // CBattle_Field's original map assembly reads the concrete script values
    // below directly.  Grant the recovered owner class access to the named
    // fields instead of recreating their layout in gameplay code.
    friend class CBattle_Field;
    // CParty::kill_monster @0x85A27E8 reads the original CMap +0x0f0
    // override while maintaining BattleData's per-map kill/drop counters.
    friend class CParty;
    // Village::set_village records every town unlocked by this dungeon in
    // the original vector at +0x6d4.  Keep the direct owner relation rather
    // than exposing a fabricated dungeon-list accessor.
    friend class Village;

    int32_t boss_count_;                         // +0x000
    int32_t map_index_;                          // +0x004
    int32_t map_type_;                           // +0x008
    std::list<_mapMonster> monsters_;            // +0x00c
    std::list<_mapMonster> condition_monsters_;  // +0x014
    std::list<_mapItem> items_;                  // +0x01c
    std::list<int> dungeon_lists_;               // +0x024
    int pathgate_positions_[4][2];               // +0x02c
    int pathgate_recognize_ranges_[4][2];        // +0x04c
    std::vector<STAICharacterMapArrangeData> ai_characters_;  // +0x06c
    int32_t apc_random_point_;                   // +0x078
    int32_t assigned_npc_count_;                 // +0x07c
    int32_t champion_;                           // +0x080
    std::vector<std::pair<int, int> > greed_cells_;           // +0x084
    std::vector<STRivalMapData> rival_positions_;             // +0x090
    std::vector<STRivalMapData> event_monster_positions_;     // +0x09c
    std::vector<int> passive_object_ids_;                       // +0x0a8
    int32_t heroes_mode_map_index_;             // +0x0b4
    std::vector<STAssignBloodSystem> blood_systems_;           // +0x0b8
    std::vector<STAssignBloodPhaseTime> blood_phase_times_;   // +0x0c4

    // C2/D2 perform no nested-object construction/destruction over this
    // interval.  They are seven physical dwords in the original CMap, kept
    // as scalar members rather than a byte-layout facade.
    int32_t runtime_value_d0_;                   // +0x0d0
    int32_t runtime_value_d4_;                   // +0x0d4
    int32_t runtime_value_d8_;                   // +0x0d8
    int32_t runtime_value_dc_;                   // +0x0dc
    int32_t runtime_value_e0_;                   // +0x0e0
    int32_t runtime_value_e4_;                   // +0x0e4
    int32_t runtime_value_e8_;                   // +0x0e8
    int32_t max_monster_drop_exception_;         // +0x0ec
    int32_t max_monster_count_exception_;        // +0x0f0
    advancealtar::TimeLine advance_altar_timeline_;            // +0x0f4
    int32_t script_value_178_;                   // +0x110
    std::map<char, std::vector<TournamentMonster> >
        tournament_monsters_;                    // +0x114
    uint8_t script_value_36e_;                   // +0x12c
    // +0x12d: [0]=combo training, [1]/[2]=one-/two-member tournament role.
    uint8_t reserved_12d_[3];
    // Runtime copy of the formal script tail.  Server-authoritative map
    // rules are consumed from this owner; no map-index side lookup exists.
    MapExtensionScript extension_;                        // +0x130
};

// IDA_EA: 0x8891C18
// IDA_NAME: _Z12makePathAreaP7MapAreaPA2_KiS3_
// DEMANGLED: makePathArea(MapArea *,int const(*)[2],int const(*)[2])
bool makePathArea(MapArea* areas,
                  const int (*positions)[2],
                  const int (*sizes)[2]);

// IDA_EA: 0x8891F20
// IDA_NAME: _Z12isInPathAreaiiPA2_KiS1_
// DEMANGLED: isInPathArea(int,int,int const(*)[2],int const(*)[2])
int isInPathArea(int pos_x,
                 int pos_y,
                 const int (*positions)[2],
                 const int (*sizes)[2]);

// IDA_EA: 0x889203B
// IDA_NAME: _Z8isInAreaiiP7MapArea
// DEMANGLED: isInArea(int,int,MapArea *)
bool isInArea(int pos_x, int pos_y, MapArea* area);

struct DimensionPartyCount;
class CUser;
namespace advancealtar {
class ProcStage;
}
struct CDungeonLayoutChecks;

// IDA unit: 99_misc_global/STMonsterTypeSpawnProb.
struct STMonsterTypeSpawnProb {
    STMonsterTypeSpawnProb();
    ~STMonsterTypeSpawnProb();
    STMonsterTypeSpawnProb* clear();

    // [monster type spawn prob] owns repeated 0x10-byte records.  The four
    // fields are the weights for common, common-champion, super-champion and
    // boss groups in that order.
    int32_t monster_type_weights_[4];
};

// IDA unit: 09_dungeon_pvp_party/STWarRoomData.
// Its nested vectors are material CDungeon subobjects, not scratch storage.
struct STWarRoomData {
    STWarRoomData();
    ~STWarRoomData();
    STWarRoomData* clear();
    STWarRoomData* copy(STWarRoomData* destination);

    int32_t point_by_type_[3];                       // +0x000
    // No target tag writes this dword.  Preserve the observed default zero;
    // do not infer a presence/mode bit from optional [point by type].
    int32_t reserved_mode_;                          // +0x00c
    int32_t warroom_map_index_;                      // +0x010
    std::vector<int> spawn_monster_ids_[4];          // +0x014
    std::vector<int> spawn_step_resource_pool_;      // +0x044
    int32_t spawn_step_max_;                         // +0x050
    int32_t join_cost_gold_;                         // +0x054
    int32_t gold_drop_probability_;                  // +0x058
    int32_t item_drop_probabilities_[4];             // +0x05c
    std::vector<int> item_drop_ids_[4];              // +0x06c
    int32_t monster_exp_constants_[4];               // +0x09c
    float kill_count_constant_;                      // +0x0ac
    std::vector<STMonsterTypeSpawnProb>
        monster_type_spawn_probabilities_;           // +0x0b0
    float monster_exp_bonus_per_user_decrease_;      // +0x0bc
    float result_exp_bonus_per_user_decrease_;       // +0x0c0
    int32_t monster_type_spawn_costs_[4];             // +0x0c4
    int32_t player_kc_;                               // +0x0d4
    int32_t max_monster_count_;                       // +0x0d8
    float monster_type_spawn_interval_rates_[4];      // +0x0dc
    int32_t monster_spawn_base_interval_ms_;          // +0x0ec
    int32_t monster_spawn_random_interval_ms_;        // +0x0f0
    int32_t fatigue_cost_;                            // +0x0f4
    int32_t fatigue_result_cost_;                     // +0x0f8
    int32_t battle_spawn_time_ms_;                    // +0x0fc
};

#if defined(__SIZEOF_POINTER__) && __SIZEOF_POINTER__ == 4
static_assert(offsetof(STWarRoomData, point_by_type_) == 0x000u,
              "STWarRoomData point-by-type offset mismatch");
static_assert(offsetof(STWarRoomData, reserved_mode_) == 0x00cu,
              "STWarRoomData reserved mode offset mismatch");
static_assert(offsetof(STWarRoomData, warroom_map_index_) == 0x010u,
              "STWarRoomData map-index offset mismatch");
static_assert(offsetof(STWarRoomData, spawn_monster_ids_) == 0x014u,
              "STWarRoomData spawn-monster vector offset mismatch");
static_assert(offsetof(STWarRoomData, spawn_step_resource_pool_) == 0x044u,
              "STWarRoomData resource-pool offset mismatch");
static_assert(offsetof(STWarRoomData, spawn_step_max_) == 0x050u,
              "STWarRoomData spawn-step offset mismatch");
static_assert(offsetof(STWarRoomData, join_cost_gold_) == 0x054u,
              "STWarRoomData join-cost offset mismatch");
static_assert(offsetof(STWarRoomData, gold_drop_probability_) == 0x058u,
              "STWarRoomData gold-drop offset mismatch");
static_assert(offsetof(STWarRoomData, item_drop_probabilities_) == 0x05cu,
              "STWarRoomData item-drop probability offset mismatch");
static_assert(offsetof(STWarRoomData, item_drop_ids_) == 0x06cu,
              "STWarRoomData item-drop list offset mismatch");
static_assert(offsetof(STWarRoomData, monster_exp_constants_) == 0x09cu,
              "STWarRoomData monster-exp offset mismatch");
static_assert(offsetof(STWarRoomData,
                       monster_type_spawn_probabilities_) == 0x0b0u,
              "STWarRoomData spawn probability vector offset mismatch");
static_assert(offsetof(STWarRoomData,
                       monster_exp_bonus_per_user_decrease_) == 0x0bcu,
              "STWarRoomData monster user-decrease offset mismatch");
static_assert(offsetof(STWarRoomData, kill_count_constant_) == 0x0acu,
              "STWarRoomData kill-count factor offset mismatch");
static_assert(offsetof(STWarRoomData, monster_type_spawn_costs_) == 0x0c4u,
              "STWarRoomData spawn-cost offset mismatch");
static_assert(offsetof(STWarRoomData, player_kc_) == 0x0d4u,
              "STWarRoomData player-kc offset mismatch");
static_assert(offsetof(STWarRoomData, max_monster_count_) == 0x0d8u,
              "STWarRoomData max-monster offset mismatch");
static_assert(offsetof(STWarRoomData,
                       monster_type_spawn_interval_rates_) == 0x0dcu,
              "STWarRoomData spawn-interval rate offset mismatch");
static_assert(offsetof(STWarRoomData,
                       monster_spawn_base_interval_ms_) == 0x0ecu,
              "STWarRoomData base-interval offset mismatch");
static_assert(offsetof(STWarRoomData,
                       monster_spawn_random_interval_ms_) == 0x0f0u,
              "STWarRoomData random-interval offset mismatch");
static_assert(offsetof(STWarRoomData, fatigue_cost_) == 0x0f4u,
              "STWarRoomData fatigue offset mismatch");
static_assert(offsetof(STWarRoomData, fatigue_result_cost_) == 0x0f8u,
              "STWarRoomData fatigue-result offset mismatch");
static_assert(offsetof(STWarRoomData, battle_spawn_time_ms_) == 0x0fcu,
              "STWarRoomData battle-time offset mismatch");
static_assert(sizeof(STWarRoomData) == 0x100u,
              "STWarRoomData IDA ABI size must stay 0x100");
#endif

// IDA unit: 99_misc_global/RandomList.
// The stage selector at 0x814F4FC reads these two physical dwords as the
// map index and its cumulative-selection weight.
struct RandomList {
    int map_index;
    int weight;

    // IDA_EA: 0x88F8AE6
    // IDA_NAME: _ZN10RandomListD2Ev
    // DEMANGLED: RandomList::~RandomList(void)
    ~RandomList();
};

typedef std::map<int, std::vector<RandomList> > RandomTowerMapIndexTable;

enum DungeonMinimapIconRuleKind {
    // Legacy top-level [minimap icon].  The DNF12 client appends this variant
    // to the same +0x978 vector with kind zero.
    DUNGEON_MINIMAP_ICON_LEGACY = 0,
    DUNGEON_MINIMAP_ICON_WITH_MONSTER = 1,
    DUNGEON_MINIMAP_ICON_GRID = 2,
    DUNGEON_MINIMAP_ICON_HIDE_GRID = 3,
    DUNGEON_MINIMAP_ICON_BOSS_MARK_DISABLE = 4
};

// One discriminated child of [dungeon minimap icon setting].  The DNF12
// client uses a 0x60-byte presentation record; this server ABI retains every
// PVF-owned value under its gameplay meaning and omits client-only render
// caches.  rule_index is the first integer in grid/monster/hide variants.
struct DungeonMinimapIconRule {
    DungeonMinimapIconRule();

    int32_t kind;                                           // +0x00
    int32_t rule_index;                                     // +0x04
    int32_t maze_index;                                     // +0x08
    int32_t grid_x;                                         // +0x0c
    int32_t grid_y;                                         // +0x10
    int32_t monster_code;                                   // +0x14
    std::string animation_path;                             // +0x18
    uint8_t icon_enabled;                                   // +0x1c
    uint8_t reserved_1d[3];                                // +0x1d
};

#if defined(__SIZEOF_POINTER__) && __SIZEOF_POINTER__ == 4
static_assert(sizeof(DungeonMinimapIconRule) == 0x20,
              "DungeonMinimapIconRule semantic ABI size mismatch");
#endif

struct DungeonWarpMapCondition {
    int32_t source_x;
    int32_t source_y;
    int32_t destination_x;
    int32_t destination_y;
};

struct DungeonCommonTimerConfig {
    DungeonCommonTimerConfig();
    void clear();

    std::string ui_path;                                  // +0x00
    int32_t control_id;                                   // +0x04
    int32_t position_x;                                   // +0x08
    int32_t position_y;                                   // +0x0c
};

enum DungeonBossRoomEntryConditionType {
    DUNGEON_BOSS_ENTRY_CONDITION_NONE = 0,
    DUNGEON_BOSS_ENTRY_CONDITION_SUMMON_MONSTER = 1,
    DUNGEON_BOSS_ENTRY_CONDITION_TIME = 2
};

enum DungeonBossRoomClearConditionType {
    DUNGEON_BOSS_CLEAR_CONDITION_NONE = 0,
    DUNGEON_BOSS_CLEAR_CONDITION_HUNT_MONSTER = 1,
    DUNGEON_BOSS_CLEAR_CONDITION_SEEKING = 2,
    DUNGEON_BOSS_CLEAR_CONDITION_DESTROY_PASSIVE_OBJECT = 3
};

struct DungeonBossRoomEntryCondition {
    DungeonBossRoomEntryCondition();
    void clear();

    int32_t condition_type;                              // +0x00
    std::vector<int32_t> summon_monster_ids;             // +0x04
    std::vector<int32_t> time_condition_parameters;      // +0x10
};

struct DungeonBossRoomHuntMonsterCondition {
    int32_t monster_id;
    int32_t condition_count;
    int32_t condition_status;
};

struct DungeonBossRoomSeekingCondition {
    int32_t seek_target_id;
    int32_t required_count;
};

struct DungeonBossRoomDestroyPassiveObjectCondition {
    int32_t passive_object_id;
    int32_t required_count;
};

struct DungeonBossRoomClearCondition {
    DungeonBossRoomClearCondition();
    void clear();

    int32_t condition_type;                              // +0x00
    std::vector<DungeonBossRoomHuntMonsterCondition>
        hunt_monsters;                                   // +0x04
    std::vector<DungeonBossRoomSeekingCondition>
        seeking_targets;                                 // +0x10
    std::vector<DungeonBossRoomDestroyPassiveObjectCondition>
        passive_objects;                                 // +0x1c
};

struct DungeonBossRoomEntranceConfig {
    DungeonBossRoomEntranceConfig();
    void clear();

    uint8_t present;                                     // +0x00
    uint8_t no_check_enter_boss_room;                    // +0x01
    uint8_t reserved_02[2];                              // +0x02
    DungeonBossRoomEntryCondition entry_condition;       // +0x04
    DungeonBossRoomClearCondition clear_condition;       // +0x20
};

struct DungeonForceRevivalConfig {
    DungeonForceRevivalConfig();
    void clear();

    int32_t revival_count;                               // +0x00
    std::vector<int32_t> map_ids;                        // +0x04
};

struct DungeonAppendageDestroyObjectConfig {
    DungeonAppendageDestroyObjectConfig();
    void clear();

    std::vector<int32_t> object_indices;                  // +0x00
    std::vector<int32_t> monster_indices;                 // +0x0c
    uint8_t object_count;                                 // +0x18
    uint8_t gold_count;                                   // +0x19
    uint8_t independent_drop_weight;                      // +0x1a
    uint8_t reserved_1b;                                  // +0x1b
};

struct DungeonLostLandConfig {
    DungeonLostLandConfig();
    void clear();

    int32_t entry_time_limit_ms;                          // +0x00
    int32_t battle_time_limit_ms;                         // +0x04
    int32_t monster_level_revision;                       // +0x08
    int32_t summon_monster_max_limit;                     // +0x0c
    uint8_t movable_even_boss_die;                        // +0x10
    uint8_t ignore_clear_effect_and_sound;                // +0x11
    uint8_t keep_mobs_when_boss_dies;                     // +0x12
    uint8_t remove_dungeon_score_and_rank;                // +0x13
    int32_t fever_time_parameters[8];                     // +0x14
};

struct DungeonMonsterRandomAppearEntry {
    int32_t monster_id;
    int32_t probability;
    int32_t maximum_count;
};

struct DungeonMonsterRandomAppearConfig {
    DungeonMonsterRandomAppearConfig();
    void clear();

    int32_t selection_count;                              // +0x00
    std::vector<DungeonMonsterRandomAppearEntry> entries; // +0x04
};

struct DungeonClearPartyBuffCardEntry {
    int32_t card_id;
    int32_t weight;
    int32_t cumulative_weight;
};

struct DungeonClearPartyBuffCardConfig {
    DungeonClearPartyBuffCardConfig();
    void clear();

    std::vector<DungeonClearPartyBuffCardEntry> entries;  // +0x00
    int32_t total_weight;                                 // +0x0c
};

struct DungeonNateramTimeAttackConfig {
    DungeonNateramTimeAttackConfig();
    void clear();

    int32_t rule_id;                                      // +0x00
    int32_t target_time_ms;                               // +0x04
    int32_t limit_time_ms;                                // +0x08
};

struct DungeonCommonPassiveObjectEntry {
    int32_t passive_object_id;
    int32_t position_x;
    int32_t position_y;
    int32_t spawn_option;
};

struct DungeonRaidConfig {
    DungeonRaidConfig();
    void clear();

    uint8_t raid_dungeon;                                 // +0x00
    uint8_t reserved_01[3];                               // +0x01
    std::vector<DungeonCommonPassiveObjectEntry>
        common_passive_objects;                           // +0x04
};

struct DungeonRandomAppearRateEntry {
    int32_t condition_id;
    int32_t probability;
};

struct DungeonBonusBossMapEntry {
    int32_t grid_x;
    int32_t grid_y;
    std::vector<int32_t> map_indices;
};

#if defined(__SIZEOF_POINTER__) && __SIZEOF_POINTER__ == 4
static_assert(sizeof(DungeonWarpMapCondition) == 0x10,
              "Dungeon warp condition ABI size mismatch");
static_assert(sizeof(DungeonCommonTimerConfig) == 0x10,
              "Dungeon common timer ABI size mismatch");
static_assert(sizeof(DungeonBossRoomEntryCondition) == 0x1c,
              "Dungeon boss entry condition ABI size mismatch");
static_assert(sizeof(DungeonBossRoomHuntMonsterCondition) == 0x0c,
              "Dungeon boss hunt condition ABI size mismatch");
static_assert(sizeof(DungeonBossRoomSeekingCondition) == 0x08,
              "Dungeon boss seeking condition ABI size mismatch");
static_assert(sizeof(DungeonBossRoomDestroyPassiveObjectCondition) == 0x08,
              "Dungeon boss passive condition ABI size mismatch");
static_assert(sizeof(DungeonBossRoomClearCondition) == 0x28,
              "Dungeon boss clear condition ABI size mismatch");
static_assert(sizeof(DungeonBossRoomEntranceConfig) == 0x48,
              "Dungeon boss entrance ABI size mismatch");
static_assert(sizeof(DungeonForceRevivalConfig) == 0x10,
              "Dungeon force revival ABI size mismatch");
static_assert(sizeof(DungeonAppendageDestroyObjectConfig) == 0x1c,
              "Dungeon appendage-destroy ABI size mismatch");
static_assert(sizeof(DungeonLostLandConfig) == 0x34,
              "Dungeon lost-land ABI size mismatch");
static_assert(sizeof(DungeonMonsterRandomAppearEntry) == 0x0c,
              "Dungeon monster-random entry ABI size mismatch");
static_assert(sizeof(DungeonMonsterRandomAppearConfig) == 0x10,
              "Dungeon monster-random config ABI size mismatch");
static_assert(sizeof(DungeonClearPartyBuffCardEntry) == 0x0c,
              "Dungeon clear-party-card entry ABI size mismatch");
static_assert(sizeof(DungeonClearPartyBuffCardConfig) == 0x10,
              "Dungeon clear-party-card config ABI size mismatch");
static_assert(sizeof(DungeonNateramTimeAttackConfig) == 0x0c,
              "Dungeon Nateram time-attack ABI size mismatch");
static_assert(sizeof(DungeonCommonPassiveObjectEntry) == 0x10,
              "Dungeon common-passive entry ABI size mismatch");
static_assert(sizeof(DungeonRaidConfig) == 0x10,
              "Dungeon raid config ABI size mismatch");
static_assert(sizeof(DungeonRandomAppearRateEntry) == 0x08,
              "Dungeon random-appear entry ABI size mismatch");
static_assert(sizeof(DungeonBonusBossMapEntry) == 0x14,
              "Dungeon bonus-boss-map entry ABI size mismatch");
#endif

// IDA unit: 12_pvf_datamanager_scripts/STDungeonScript.
// IDA_EA: C2 0x836B5E2, D2 0x836BD5C, Clear 0x836ABC6.
// The physical order mirrors the original C2 exactly.  Fundamental fields
// deliberately have no in-class initializers: Clear controls which bytes are
// reset and which values survive a subsequent script import.
struct STDungeonScript {
    STDungeonScript();
    ~STDungeonScript();
    STDungeonScript* Clear();

    int32_t value_000;                                      // +0x000
    int32_t value_004;                                      // +0x004
    int32_t value_008;                                      // +0x008
    uint8_t value_00c;                                     // +0x00c
    std::string value_010;                                 // +0x010
    int32_t heroes_required_quest;                          // +0x014
    int32_t dungeon_index;                                 // +0x018
    std::string name;                                      // +0x01c
    std::string value_020;                                 // +0x020
    std::string value_024;                                 // +0x024
    std::string value_028;                                 // +0x028
    int32_t value_02c;                                     // +0x02c
    std::string value_030;                                 // +0x030
    int32_t value_034;                                     // +0x034
    std::vector<std::string> value_038;                    // +0x038
    int32_t value_044;                                     // +0x044
    std::vector<std::string> value_048;                    // +0x048
    std::string value_054;                                 // +0x054
    std::string value_058;                                 // +0x058
    int32_t value_05c[6];                                  // +0x05c
    std::string value_074;                                 // +0x074
    int32_t min_required_level;                            // +0x078
    RequiredItem required_item;                            // +0x07c
    // [event dungeon].  This byte is copied to CDungeon+0x85c and gates
    // event-dungeon map routing, give-up penalties, and pickup broadcasts.
    uint8_t event_dungeon;                                 // +0x088
    // CLIENT_EA: DNF12 ImportDungeonScript 0x0212CCCF/0x0212F1AD and
    // 0x0212CD2F/0x0212F1CD normalize one int32 payload into these bytes.
    // They formalize the legacy alignment gap without moving later fields.
    uint8_t event_dungeon_difficulty;                      // +0x089
    uint8_t event_dungeon_cof;                             // +0x08a
    // CLIENT_EA: tag id 0x226/case 550 reads int32!=0 to client +0x1db.
    uint8_t event_dungeon_block_item_use;                  // +0x08b
    // CLIENT_EA: tag id 0x259/case 601 dispatches to 0x0212F0C7.
    // Three int32 values land at client +0x1ac/+0x1b0/+0x1b4 as the
    // event-alternative item, count and normalized consume flag.
    RequiredItem event_required_item;                      // +0x08c
    std::vector<std::pair<int, int> > clear_reward_items;  // +0x098
    int32_t coin_limit;                                    // +0x0a4
    int32_t value_0a8;                                     // +0x0a8
    int32_t basis_level;                                   // +0x0ac
    float exp_weight;                                      // +0x0b0
    int32_t value_0b4[5];                                  // +0x0b4
    std::vector<std::pair<int, int> > dungeon_drop_items;  // +0x0c8
    std::vector<std::pair<int, int> > dungeon_object_drop_items; // +0x0d4
    std::vector<std::pair<int, int> > value_0e0;           // +0x0e0
    std::vector<stDungeonAssignItem_t> special_passive_object_items; // +0x0ec
    int32_t value_0f8[12];                                 // +0x0f8
    int32_t value_128[5];                                  // +0x128
    int32_t value_13c;                                     // +0x13c
    uint8_t value_140;                                     // +0x140
    uint8_t value_141;                                     // +0x141
    uint8_t value_142;                                     // +0x142
    std::vector<std::pair<int, int> > value_144;           // +0x144
    uint8_t value_150;                                     // +0x150
    // CLIENT_EA: tag id 0x1F6/case 502 stores the complete int32 at
    // client STDungeonScript+0x1a4.  This is a mode, not a bool flag.
    int32_t mob_level_character_level_replace_mode;        // +0x154
    uint8_t value_158;                                     // +0x158
    uint8_t value_159;                                     // +0x159
    std::vector<int> value_15c;                            // +0x15c
    int32_t value_168;                                     // +0x168
    int32_t value_16c;                                     // +0x16c
    std::vector<MazeScript> maze_scripts;                  // +0x170
    std::string directory;                                 // +0x17c
    STDeadTowerData dead_tower_data;                        // +0x180
    STWarRoomData war_room_data;                            // +0x18c
    uint8_t ancient_dungeon;                               // +0x28c
    uint8_t value_28d;                                     // +0x28d
    uint8_t value_28e;                                     // +0x28e
    uint8_t value_28f;                                     // +0x28f
    std::map<AbsoluteChangeStat::T, float> absolute_change_stats; // +0x290
    uint8_t value_2a8;                                     // +0x2a8
    // [tower of despair].  CDungeonList::load_list selects the
    // CDungeon_TowerOfDespair vtable when this marker is set.
    uint8_t tower_of_despair;                               // +0x2a9
    uint8_t value_2aa;                                     // +0x2aa
    uint8_t defense_dungeon;                               // +0x2ab
    int32_t value_2ac;                                     // +0x2ac
    int32_t value_2b0[3];                                  // +0x2b0
    int32_t value_2bc[3];                                  // +0x2bc
    std::vector<int> value_2c8;                            // +0x2c8
    advancealtar::ClearRewardData clear_reward_data;       // +0x2d4
    advancealtar::SurvivalRewardData survival_reward_data; // +0x2f8
    uint8_t dimension_possible;                            // +0x304
    int8_t dimension_inout_count;                          // +0x305
    uint8_t dimension_min_party_members;                   // +0x306
    std::vector<DimensionPartyCount> dimension_party_counts; // +0x308
    int8_t revenge_dungeon_min_party_members;              // +0x314
    int8_t revenge_dungeon_max_party_members;              // +0x315
    uint8_t village_attack_revenge_dungeon;                // +0x316
    uint8_t revenge_dungeon_entry_limit;                   // +0x317
    std::vector<_DailySchedule> daily_schedules;           // +0x318
    uint8_t limit_party_count;                             // +0x324
    uint8_t limit_inout_count;                             // +0x325
    stConditionEnterBossRoom_t enter_boss_room_condition;  // +0x328
    int32_t value_338;                                     // +0x338
    int32_t random_tower_max_stage;                        // +0x33c
    RandomTowerMapIndexTable random_tower_map_indexes;     // +0x340
    int32_t dungeon_kind;                                  // +0x358
    std::vector<std::pair<int, int> > value_35c;           // +0x35c
    uint8_t value_368;                                     // +0x368
    int32_t value_36c;                                     // +0x36c
    int32_t value_370;                                     // +0x370
    float value_374;                                       // +0x374
    float value_378;                                       // +0x378
    int32_t value_37c;                                     // +0x37c
    int32_t limit_stackable_item_in_tower;                  // +0x380
    std::vector<RecoveryStairInfo> recovery_stairs;        // +0x384
    STTowerFullDialog tower_dialogs;                        // +0x390
    int32_t tower_item_drop;                               // +0x3b4
    int32_t tower_max_clear_item_num;                       // +0x3b8
    int32_t value_3bc;                                     // +0x3bc
    int32_t value_3c0;                                     // +0x3c0
    int32_t value_3c4;                                     // +0x3c4
    std::vector<STNamedMonsterMapPos> named_monster_positions; // +0x3c8
    int32_t try_gen_event_monster_count;                    // +0x3d4
    int32_t try_gen_event_monster_probability;              // +0x3d8
    int32_t event_monster_total_probability;                // +0x3dc
    std::vector<stEventMonster_t> event_monsters;           // +0x3e0
    int32_t try_gen_second_event_monster_count;             // +0x3ec
    int32_t try_gen_second_event_monster_probability;       // +0x3f0
    int32_t second_event_monster_total_probability;         // +0x3f4
    std::vector<stSecondEventMonster_t> second_event_monsters; // +0x3f8
    std::vector<std::vector<float> > monster_difficulty_bonus; // +0x404
    int32_t value_410[5];                                  // +0x410
    int32_t value_424[5];                                  // +0x424
    float value_438;                                       // +0x438
    float value_43c;                                       // +0x43c
    float value_440;                                       // +0x440
    float value_444;                                       // +0x444
    std::string value_448;                                 // +0x448
    uint8_t value_44c;                                     // +0x44c
    int32_t value_450;                                     // +0x450
    int32_t value_454;                                     // +0x454
    std::vector<int> value_458;                            // +0x458
    std::vector<int> value_464;                            // +0x464
    std::vector<int> value_470;                            // +0x470
    uint8_t value_47c;                                     // +0x47c
    int32_t value_480;                                     // +0x480
    int32_t value_484;                                     // +0x484
    int32_t value_488;                                     // +0x488
    uint8_t value_48c;                                     // +0x48c
    int32_t value_490;                                     // +0x490
    uint8_t value_494;                                     // +0x494
    int32_t value_498;                                     // +0x498
    std::map<int, TournamentRewardRate> tournament_rewards; // +0x49c
    TournamentRewardItemRate tournament_reward_items;      // +0x4b4
    float tournament_reward_weight;                        // +0x4c4
    std::map<uint8_t, uint32_t> tower_reward_rates;         // +0x4c8
    uint8_t value_4e0;                                     // +0x4e0
    // CLIENT_EA: DNF12 ImportDungeonScript tag id 0x0B32/case 2866,
    // handler 0x0213628D.  The target [coin info] block begins with one
    // int32 whose low byte is stored at client STDungeonScript+0x8f5,
    // immediately before the per-difficulty map at +0x8f8.  Reuse this
    // original server alignment gap so the legacy map ABI stays fixed.
    uint8_t coin_info_enabled;                              // +0x4e1
    uint8_t reserved_4e2[2];                               // +0x4e2
    std::map<int, UseCoinDungeonDiff> use_coin_difficulty; // +0x4e4
    int32_t value_4fc;                                     // +0x4fc
    int32_t value_500;                                     // +0x500
    uint8_t value_504;                                     // +0x504
    uint8_t value_505;                                     // +0x505
    int32_t value_508;                                     // +0x508
    uint8_t value_50c;                                     // +0x50c
    uint8_t reserved_50d[3];                               // +0x50d
    // CLIENT_EA: ImportDungeonScript_ReadSAODungeonFlag @ 0x15CDA9B.
    // [SAO dungeon] is reduced to a nonzero marker by the client importer.
    uint8_t sao_dungeon;                                   // +0x510
    // CLIENT_EA: ImportDungeonScript_EnableTowerScenarioFlag @ 0x15CFABD.
    // [time spiral] and [tower of despair sao] are valueless tags that share
    // this client-side marker.  Keep the marker separate from sao_dungeon:
    // the client has distinct importer branches and no subtype is exposed.
    uint8_t tower_scenario_enabled;                        // +0x511
    // CLIENT_EA: the 0828 dungeon importer persists [zombie dungeon] in the
    // first byte of the previously unclaimed +0x512 tail pair.
    uint8_t zombie_dungeon;                                // +0x512
    // CLIENT_EA: DNF12 handler 0x02132308 stores valueless
    // [anton dungeon] as byte 1.  Reuse the adjacent legacy gap.
    uint8_t anton_dungeon;                                 // +0x513
    // CLIENT_EA: DNF12 ImportDungeonScript @ 0x0212C0B0, tag id 0x9BF /
    // case 2495.  The handler consumes exactly one raw int32; its more
    // specific map-selection meaning remains unproven.
    int32_t event_monster_random_map;                       // +0x514
    int32_t reserved_518;                                  // +0x518
    // CLIENT_EA: ImportDungeonScript consumers 0x021315A5, 0x021378EB and
    // 0x02138140. These semantic server fields are appended rather than
    // reproducing the client's unrelated 0x4BF/0x9A4/0xA2C object padding.
    uint8_t special_dungeon;                                // +0x51c
    // The PVF/client spelling is "panalty"; the formal field uses the
    // intended penalty meaning.  CLIENT_EA: 0x021382B3.
    uint8_t no_giveup_penalty;                              // +0x51d
    // CLIENT_EA: tag id 0x6D9/case 1753 writes int32!=0 to client +0x974.
    // This classifies a dungeon catalog entry; BlueMarble session/packet
    // state remains owned by the activity subsystem.
    uint8_t blue_marble_dungeon;                            // +0x51e
    // CLIENT_EA: tag id 0x216/case 534 reads int32!=0 to client +0x1d8.
    uint8_t broadcast_event_dungeon;                        // +0x51f
    int32_t linked_next_second_value_total;                 // +0x520
    std::vector<LinkedDungeonNextEntry> linked_next_entries; // +0x524
    std::vector<int32_t> linked_previous_dungeon_ids;       // +0x530
    // CLIENT_EA: linked-dungeon handler 0x02137942..0x02137A02.
    // This child exists only inside [linked dungeon].  Values are the portal
    // passive-object template id and its client-space X/Y position.
    uint8_t on_clear_add_passive_object_enabled;            // +0x53c
    // CLIENT_EA: duplicate ids 0xC79/0xC91 both store (payload == 1) at
    // client +0xa3d.
    uint8_t remain_monster_count_visible;                   // +0x53d
    // CLIENT_EA: tag id 0x22D/case 557 stores int32!=0 at client +0x1dc.
    uint8_t event_dungeon_block_skill_use;                  // +0x53e
    // The client/PVF spelling is intentionally retained in the tag parser;
    // the owner uses the corrected species spelling.
    uint8_t species_dungeon;                                // +0x53f
    int32_t on_clear_add_passive_object_values[3];          // +0x540: id,x,y
    uint8_t ignore_default_dungeon_clear;                   // +0x54c
    // CLIENT_EA: valueless tag id 0xF2B/case 3883 writes client +0xaed=1.
    uint8_t free_difficulty;                                // +0x54d
    uint8_t reserved_54e[2];                                // +0x54e
    // CLIENT_EA: DNF12 ImportDungeonScript 0x0213232C reads one int32 but
    // persists only AL at the client script object's +0x56f.  Preserve the
    // byte type, then place the reciprocal int32 on its natural boundary.
    uint8_t impossible_dungeon_classification;              // +0x550
    // CLIENT_EA: 0x02138152 is a valueless marker stored as byte 1.
    uint8_t guide_movie_dungeon;                            // +0x551
    uint8_t reserved_552[2];                                // +0x552
    // CLIENT_EA: 0x02138164 reads and stores a complete int32.
    int32_t shared_difficult_dungeon_index;                  // +0x554
    std::vector<DungeonMinimapIconRule> dungeon_minimap_icon_rules; // +0x558
    std::vector<int32_t> real_dungeon_checkup_monster_ids;  // +0x564
    std::vector<int32_t> real_dungeon_checkup_passive_object_ids; // +0x570
    std::vector<int32_t> real_dungeon_checkup_apc_ids;      // +0x57c
    std::vector<DungeonWarpMapCondition> warp_map_conditions; // +0x588
    DungeonCommonTimerConfig common_timer;                  // +0x594
    DungeonBossRoomEntranceConfig boss_room_entrance;       // +0x5a4
    DungeonForceRevivalConfig force_revival;                // +0x5ec
    int32_t use_fatigue_only_start_dungeon;                 // +0x5fc
    // CLIENT_EA: tag id 0x24B dispatches to 0x0212F06D.  The handler reads
    // three int32 values and stores item/count/(consume != 0) at client
    // STDungeonScript+0x1cc/+0x1d0/+0x1d4.  Keep this distinct from both the
    // ordinary and event required-item records.
    RequiredItem added_required_item;                       // +0x600
    std::vector<DungeonExpBonusMonster> dungeon_exp_bonus_monsters; // +0x60c
    DungeonAppendageDestroyObjectConfig appendage_destroy_object; // +0x618
    DungeonLostLandConfig lost_land;                        // +0x634
    DungeonMonsterRandomAppearConfig monster_random_appear; // +0x668
    DungeonClearPartyBuffCardConfig clear_party_buff_cards; // +0x678
    DungeonNateramTimeAttackConfig nateram_time_attack;      // +0x688
    DungeonRaidConfig raid;                                 // +0x694
    std::vector<DungeonRandomAppearRateEntry> random_appear_rates; // +0x6a4
    std::vector<DungeonBonusBossMapEntry> bonus_boss_maps;   // +0x6b0
};

#if defined(__SIZEOF_POINTER__) && __SIZEOF_POINTER__ == 4
static_assert(offsetof(STDungeonScript, dungeon_index) == 0x018,
              "STDungeonScript dungeon index offset mismatch");
static_assert(offsetof(STDungeonScript, name) == 0x01c,
              "STDungeonScript name offset mismatch");
static_assert(offsetof(STDungeonScript, required_item) == 0x07c,
              "STDungeonScript required item offset mismatch");
static_assert(offsetof(STDungeonScript, event_dungeon_difficulty) == 0x089,
              "STDungeonScript event difficulty offset mismatch");
static_assert(offsetof(STDungeonScript, event_dungeon_cof) == 0x08a,
              "STDungeonScript event cof offset mismatch");
static_assert(offsetof(STDungeonScript, event_dungeon_block_item_use) == 0x08b,
              "STDungeonScript event item-block offset mismatch");
static_assert(offsetof(STDungeonScript, event_required_item) == 0x08c,
              "STDungeonScript event required-item offset mismatch");
static_assert(offsetof(STDungeonScript, maze_scripts) == 0x170,
              "STDungeonScript maze vector offset mismatch");
static_assert(offsetof(STDungeonScript,
                       mob_level_character_level_replace_mode) == 0x154,
              "STDungeonScript mob-level replacement offset mismatch");
static_assert(offsetof(STDungeonScript, war_room_data) == 0x18c,
              "STDungeonScript war-room offset mismatch");
static_assert(offsetof(STDungeonScript, ancient_dungeon) == 0x28c,
              "STDungeonScript ancient-dungeon offset mismatch");
static_assert(offsetof(STDungeonScript, defense_dungeon) == 0x2ab,
              "STDungeonScript defense-dungeon offset mismatch");
static_assert(offsetof(STDungeonScript,
                       revenge_dungeon_min_party_members) == 0x314,
              "STDungeonScript revenge minimum-party offset mismatch");
static_assert(offsetof(STDungeonScript,
                       revenge_dungeon_max_party_members) == 0x315,
              "STDungeonScript revenge maximum-party offset mismatch");
static_assert(offsetof(STDungeonScript, village_attack_revenge_dungeon) ==
                  0x316,
              "STDungeonScript revenge-dungeon offset mismatch");
static_assert(offsetof(STDungeonScript, revenge_dungeon_entry_limit) == 0x317,
              "STDungeonScript revenge entry-limit offset mismatch");
static_assert(offsetof(STDungeonScript, absolute_change_stats) == 0x290,
              "STDungeonScript absolute-stat map offset mismatch");
static_assert(offsetof(STDungeonScript, dimension_party_counts) == 0x308,
              "STDungeonScript party-count vector offset mismatch");
static_assert(offsetof(STDungeonScript, random_tower_map_indexes) == 0x340,
              "STDungeonScript random-tower map offset mismatch");
static_assert(offsetof(STDungeonScript, recovery_stairs) == 0x384,
              "STDungeonScript recovery vector offset mismatch");
static_assert(offsetof(STDungeonScript, tower_dialogs) == 0x390,
              "STDungeonScript tower dialog offset mismatch");
static_assert(offsetof(STDungeonScript, named_monster_positions) == 0x3c8,
              "STDungeonScript named monster vector offset mismatch");
static_assert(offsetof(STDungeonScript, monster_difficulty_bonus) == 0x404,
              "STDungeonScript monster bonus vector offset mismatch");
static_assert(offsetof(STDungeonScript, value_410) == 0x410,
              "STDungeonScript evil-level table offset mismatch");
static_assert(offsetof(STDungeonScript, value_424) == 0x424,
              "STDungeonScript evil-high-level table offset mismatch");
static_assert(offsetof(STDungeonScript, value_438) == 0x438,
              "STDungeonScript first evil-rate offset mismatch");
static_assert(offsetof(STDungeonScript, value_43c) == 0x43c,
              "STDungeonScript third evil-rate offset mismatch");
static_assert(offsetof(STDungeonScript, value_440) == 0x440,
              "STDungeonScript second evil-rate offset mismatch");
static_assert(offsetof(STDungeonScript, value_444) == 0x444,
              "STDungeonScript fourth evil-rate offset mismatch");
static_assert(offsetof(STDungeonScript, tournament_rewards) == 0x49c,
              "STDungeonScript tournament reward map offset mismatch");
static_assert(offsetof(STDungeonScript, coin_info_enabled) == 0x4e1,
              "STDungeonScript coin-info flag offset mismatch");
static_assert(offsetof(STDungeonScript, use_coin_difficulty) == 0x4e4,
              "STDungeonScript use-coin map offset mismatch");
static_assert(offsetof(STDungeonScript, sao_dungeon) == 0x510,
              "STDungeonScript SAO-dungeon offset mismatch");
static_assert(offsetof(STDungeonScript, tower_scenario_enabled) == 0x511,
              "STDungeonScript tower-scenario offset mismatch");
static_assert(offsetof(STDungeonScript, zombie_dungeon) == 0x512,
              "STDungeonScript zombie-dungeon offset mismatch");
static_assert(offsetof(STDungeonScript, anton_dungeon) == 0x513,
              "STDungeonScript Anton-dungeon offset mismatch");
static_assert(offsetof(STDungeonScript, event_monster_random_map) == 0x514,
              "STDungeonScript event-random-map value offset mismatch");
static_assert(offsetof(STDungeonScript, reserved_518) == 0x518,
              "STDungeonScript event-random-map tail offset mismatch");
static_assert(offsetof(STDungeonScript, special_dungeon) == 0x51c,
              "STDungeonScript special-dungeon offset mismatch");
static_assert(offsetof(STDungeonScript, no_giveup_penalty) == 0x51d,
              "STDungeonScript no-giveup offset mismatch");
static_assert(offsetof(STDungeonScript, blue_marble_dungeon) == 0x51e,
              "STDungeonScript BlueMarble-dungeon offset mismatch");
static_assert(offsetof(STDungeonScript, broadcast_event_dungeon) == 0x51f,
              "STDungeonScript broadcast-event offset mismatch");
static_assert(offsetof(STDungeonScript, linked_next_entries) == 0x524,
              "STDungeonScript linked-next vector offset mismatch");
static_assert(offsetof(STDungeonScript, linked_previous_dungeon_ids) == 0x530,
              "STDungeonScript linked-previous vector offset mismatch");
static_assert(offsetof(STDungeonScript, ignore_default_dungeon_clear) == 0x54c,
              "STDungeonScript ignore-default-clear offset mismatch");
static_assert(offsetof(STDungeonScript, remain_monster_count_visible) == 0x53d,
              "STDungeonScript remain-monster visibility offset mismatch");
static_assert(offsetof(STDungeonScript, event_dungeon_block_skill_use) == 0x53e,
              "STDungeonScript event skill-block offset mismatch");
static_assert(offsetof(STDungeonScript, species_dungeon) == 0x53f,
              "STDungeonScript species-dungeon offset mismatch");
static_assert(offsetof(STDungeonScript, free_difficulty) == 0x54d,
              "STDungeonScript free-difficulty offset mismatch");
static_assert(offsetof(STDungeonScript, impossible_dungeon_classification) == 0x550,
              "STDungeonScript impossible-classification offset mismatch");
static_assert(offsetof(STDungeonScript, guide_movie_dungeon) == 0x551,
              "STDungeonScript guide-movie offset mismatch");
static_assert(offsetof(STDungeonScript, shared_difficult_dungeon_index) ==
                  0x554,
              "STDungeonScript shared-difficult-index offset mismatch");
static_assert(offsetof(STDungeonScript, dungeon_minimap_icon_rules) == 0x558,
              "STDungeonScript minimap-icon vector offset mismatch");
static_assert(offsetof(STDungeonScript,
                       real_dungeon_checkup_monster_ids) == 0x564,
              "STDungeonScript real-dungeon monster vector offset mismatch");
static_assert(offsetof(STDungeonScript,
                       real_dungeon_checkup_passive_object_ids) == 0x570,
              "STDungeonScript real-dungeon passive vector offset mismatch");
static_assert(offsetof(STDungeonScript,
                       real_dungeon_checkup_apc_ids) == 0x57c,
              "STDungeonScript real-dungeon APC vector offset mismatch");
static_assert(offsetof(STDungeonScript, warp_map_conditions) == 0x588,
              "STDungeonScript warp-map vector offset mismatch");
static_assert(offsetof(STDungeonScript, common_timer) == 0x594,
              "STDungeonScript common-timer offset mismatch");
static_assert(offsetof(STDungeonScript, boss_room_entrance) == 0x5a4,
              "STDungeonScript boss-room config offset mismatch");
static_assert(offsetof(STDungeonScript, force_revival) == 0x5ec,
              "STDungeonScript force-revival offset mismatch");
static_assert(offsetof(STDungeonScript,
                       use_fatigue_only_start_dungeon) == 0x5fc,
              "STDungeonScript start-fatigue offset mismatch");
static_assert(offsetof(STDungeonScript, added_required_item) == 0x600,
              "STDungeonScript added-required-item offset mismatch");
static_assert(offsetof(STDungeonScript, dungeon_exp_bonus_monsters) == 0x60c,
              "STDungeonScript dungeon-exp-bonus offset mismatch");
static_assert(offsetof(STDungeonScript, appendage_destroy_object) == 0x618,
              "STDungeonScript appendage-destroy offset mismatch");
static_assert(offsetof(STDungeonScript, lost_land) == 0x634,
              "STDungeonScript lost-land offset mismatch");
static_assert(offsetof(STDungeonScript, monster_random_appear) == 0x668,
              "STDungeonScript monster-random offset mismatch");
static_assert(offsetof(STDungeonScript, clear_party_buff_cards) == 0x678,
              "STDungeonScript clear-party-card offset mismatch");
static_assert(offsetof(STDungeonScript, nateram_time_attack) == 0x688,
              "STDungeonScript Nateram offset mismatch");
static_assert(offsetof(STDungeonScript, raid) == 0x694,
              "STDungeonScript raid offset mismatch");
static_assert(offsetof(STDungeonScript, random_appear_rates) == 0x6a4,
              "STDungeonScript random-appear offset mismatch");
static_assert(offsetof(STDungeonScript, bonus_boss_maps) == 0x6b0,
              "STDungeonScript bonus-boss offset mismatch");
static_assert(sizeof(STDungeonScript) == 0x6bc,
              "STDungeonScript semantic extension size mismatch");
#endif

// The original enum's named type is part of the legacy mangled ABI.  Its
// enumerator table is not recovered; only the two physical quest slots are
// consumed by CDungeon::GetQuestMazeScriptVector.
enum ENUM_MAZE_QUEST_TYPE : int {};

namespace QuickParty {
class CQuickPartySystemManager;
}

// IDA unit: 09_dungeon_pvp_party/CDungeon.
// IDA_EA: C2 0x8373F3C, D2 0x8376FD8, set_dungeon 0x834ACC4.
class CDungeon {
public:
    CDungeon();
    ~CDungeon();

    // The original vtable at 0x8C34A08 has this sole slot.  CDungeon does
    // not have a virtual destructor.
    virtual int _do_after_dungeon_start(CUser* user) const;

    CDungeon* set_dungeon(STDungeonScript& script);
    CDungeon* InsertMap(int area, int direction, CMap* map);
    int insertStart(int area, CMap* map);
    int get_index() const;
    int get_min_level() const;
    int get_standard_level() const;
    // IDA_EA: 0x81455BC / 0x834D2D4
    // IDA_NAME: _ZNK8CDungeon22getRandomTowerMaxStageEv /
    //           _ZNK8CDungeon21IsOpenScheduleDungeonEv
    int getRandomTowerMaxStage() const;
    int IsOpenScheduleDungeon() const;
    // IDA_EA: 0x81455CA
    // IDA_NAME: _ZNK8CDungeon29getTowerMaxClearRewardItemNumEv
    int getTowerMaxClearRewardItemNum() const;
    // IDA_EA: 0x846993A / 0x846995C
    // IDA_NAME: _ZNK8CDungeon21getDeathTowerMapIndexEj /
    //           _ZNK8CDungeon21getDeathTowerMaxStageEv
    int getDeathTowerMapIndex(unsigned int stage) const;
    int getDeathTowerMaxStage() const;
    // IDA_EA: 0x8150908 / 0x8150914
    const std::vector<std::pair<int, int> >& getObjectDropItems() const;
    const std::vector<stDungeonAssignItem_t>&
    getSpecialPassiveObjectItems() const;
    // IDA_EA: 0x834C95C
    // IDA_NAME: _ZNK8CDungeon14get_clear_itemEi
    // DEMANGLED: CDungeon::get_clear_item(int)const
    // The no-argument original performs its own 0..99 roll before the same
    // cumulative-rate lookup.  Keep both ABIs; callers use both symbols.
    // IDA_EA: 0x834C8C0
    // IDA_NAME: _ZNK8CDungeon14get_clear_itemEv
    int get_clear_item() const;
    int get_clear_item(int random_number) const;
    // IDA_EA: 0x8484854
    // IDA_NAME: _ZNK8CDungeon22getHeroesRequiredQuestEv
    // DEMANGLED: CDungeon::getHeroesRequiredQuest(void)const
    int getHeroesRequiredQuest() const;
    const char* GetDungeonName() const;
    long double get_exp_weight() const;
    int isNoFatigueDungeon() const;
    // CLIENT_EA: CDungeon_IsSAODungeon @ 0x9CA850.
    bool isSAODungeon() const;
    bool isZombieDungeon() const { return zombie_dungeon_ != 0; }
    bool isAntonDungeon() const { return anton_dungeon_ != 0; }
    bool hasNoGiveupPenalty() const {
        return no_giveup_penalty_ != 0;
    }
    bool isBlueMarbleDungeon() const {
        return blue_marble_dungeon_ != 0;
    }
    int get_blood_dungeon_type() const;
    // IDA_EA: 0x822B4EE
    // IDA_NAME: _ZNK8CDungeon26GetType_DungeonInHeritanceEv
    int GetType_DungeonInHeritance() const;
    // IDA_EA: 0x826B950
    // IDA_NAME: _ZNK8CDungeon18getQuestNpcDungeonEv
    // DEMANGLED: CDungeon::getQuestNpcDungeon(void)const
    // The quick-party pool initializer uses this exact script flag to
    // suppress difficulty-specific pool partitions for quest-NPC dungeons.
    int getQuestNpcDungeon() const;
    int get_dimension_possible() const;
    int get_dimension_min_partymem() const;
    int get_dimension_member_count(DimensionPartyCount& count) const;
    int get_limit_party_count() const;
    // IDA_EA: 0x822B4C0 / 0x822B4CE
    // IDA_NAME: _ZNK8CDungeon14getDungeonKindEv
    //           _ZNK8CDungeon27limitOfStackableItemInTowerEv
    int getDungeonKind() const;
    int limitOfStackableItemInTower() const;
    int get_limit_Inout_count() const;
    // IDA_EA: 0x86B9672.  The WarField/normal monster-drop paths pass the
    // canonical dungeon-owned item list directly to the dungeon-drop
    // generator; keep that ownership boundary typed.
    const std::vector<std::pair<int, int> >& getDropItems() const;
    // Imported from STDungeonScript::event_dungeon at CDungeon+0x85c.
    // The flag is consumed by the original map-routing, party leave and
    // CMD46 item-pickup paths.
    bool isEventDungeon() const { return event_dungeon_ != 0; }
    bool isEventDungeonDifficultyEnabled() const {
        return event_dungeon_difficulty_ != 0;
    }
    bool isEventDungeonCofEnabled() const {
        return event_dungeon_cof_ != 0;
    }
    // 0828 [time spiral] and [required item] are physical dungeon fields.
    // These accessors let the TimeSpiral importer validate the complete PVF
    // contract before the runtime packet closure is published.
    bool isTimeSpiralScript() const { return tower_scenario_enabled_ != 0; }
    const RequiredItem& getRequiredItem() const { return required_item_; }
    const RequiredItem& getEventRequiredItem() const {
        return additional_required_item_;
    }
    const RequiredItem& getAddedRequiredItem() const {
        return added_required_item_;
    }
    const std::vector<DungeonExpBonusMonster>&
    getDungeonExpBonusMonsters() const {
        return dungeon_exp_bonus_monsters_;
    }
    // blocked_no_authoritative_consumer: parser/owner/lookup are closed, but
    // no target server evidence fixes whether the value is a base override,
    // pre-split additive, or per-member post-split bonus.  Do not connect this
    // lookup to kill_monster until that stage is proved.
    bool findDungeonExpBonus(int monster_id, int* exp_bonus) const;
    bool isSpecialDungeon() const { return special_dungeon_ != 0; }
    bool ignoreDefaultDungeonClear() const {
        return ignore_default_dungeon_clear_ != 0;
    }
    int getLinkedNextSecondValueTotal() const {
        return linked_next_second_value_total_;
    }
    const std::vector<LinkedDungeonNextEntry>& getLinkedNextEntries() const {
        return linked_next_entries_;
    }
    const std::vector<int32_t>& getLinkedPreviousDungeonIds() const {
        return linked_previous_dungeon_ids_;
    }
    bool hasOnClearAddPassiveObject() const {
        return on_clear_add_passive_object_enabled_ != 0;
    }
    const int32_t* getOnClearAddPassiveObjectValues() const {
        return on_clear_add_passive_object_values_;
    }
    int getOnClearAddPassiveObjectId() const {
        return on_clear_add_passive_object_values_[0];
    }
    int getOnClearAddPassiveObjectPositionX() const {
        return on_clear_add_passive_object_values_[1];
    }
    int getOnClearAddPassiveObjectPositionY() const {
        return on_clear_add_passive_object_values_[2];
    }
    int getImpossibleDungeonClassification() const {
        return impossible_dungeon_classification_;
    }
    int getSharedDifficultDungeonIndex() const {
        return shared_difficult_dungeon_index_;
    }
    bool isGuideMovieDungeon() const {
        return guide_movie_dungeon_ != 0;
    }
    const std::vector<DungeonMinimapIconRule>&
    getDungeonMinimapIconRules() const {
        return dungeon_minimap_icon_rules_;
    }
    const DungeonMinimapIconRule*
    findDungeonMinimapIconRuleByMonster(int monster_code) const;
    bool isBossMarkDisabled() const;
    int getMobLevelCharacterLevelReplaceMode() const {
        return mob_level_character_level_replace_mode_;
    }
    bool isBroadcastEventDungeon() const {
        return broadcast_event_dungeon_ != 0;
    }
    bool isRemainMonsterCountVisible() const {
        return remain_monster_count_visible_ != 0;
    }
    bool isEventDungeonItemUseBlocked() const {
        return event_dungeon_block_item_use_ != 0;
    }
    bool isEventDungeonSkillUseBlocked() const {
        return event_dungeon_block_skill_use_ != 0;
    }
    bool isSpeciesDungeon() const { return species_dungeon_ != 0; }
    bool hasFreeDifficulty() const { return free_difficulty_ != 0; }
    const DungeonAppendageDestroyObjectConfig&
    getAppendageDestroyObjectConfig() const {
        return appendage_destroy_object_;
    }
    const DungeonLostLandConfig& getLostLandConfig() const {
        return lost_land_;
    }
    const DungeonMonsterRandomAppearConfig&
    getMonsterRandomAppearConfig() const {
        return monster_random_appear_;
    }
    const DungeonClearPartyBuffCardConfig&
    getClearPartyBuffCardConfig() const {
        return clear_party_buff_cards_;
    }
    const DungeonNateramTimeAttackConfig&
    getNateramTimeAttackConfig() const {
        return nateram_time_attack_;
    }
    const DungeonRaidConfig& getRaidConfig() const { return raid_; }
    bool isRaidDungeon() const { return raid_.raid_dungeon != 0; }
    const std::vector<DungeonRandomAppearRateEntry>&
    getRandomAppearRates() const {
        return random_appear_rates_;
    }
    const std::vector<DungeonBonusBossMapEntry>& getBonusBossMaps() const {
        return bonus_boss_maps_;
    }
    const std::vector<STNamedMonsterMapPos>&
    getNamedMonsterMapPositions() const {
        return named_monster_positions_;
    }
    const std::vector<int32_t>&
    getRealDungeonCheckupMonsterIds() const {
        return real_dungeon_checkup_monster_ids_;
    }
    const std::vector<int32_t>&
    getRealDungeonCheckupPassiveObjectIds() const {
        return real_dungeon_checkup_passive_object_ids_;
    }
    const std::vector<int32_t>&
    getRealDungeonCheckupApcIds() const {
        return real_dungeon_checkup_apc_ids_;
    }
    bool isRealDungeonCheckupMonster(int monster_id) const;
    bool isRealDungeonCheckupPassiveObject(int passive_object_id) const;
    bool isRealDungeonCheckupApc(int apc_id) const;
    const std::vector<DungeonWarpMapCondition>&
    getWarpMapConditions() const {
        return warp_map_conditions_;
    }
    const DungeonWarpMapCondition*
    findWarpMapCondition(int source_x, int source_y) const;
    const DungeonCommonTimerConfig& getCommonTimerConfig() const {
        return common_timer_;
    }
    const DungeonBossRoomEntranceConfig&
    getBossRoomEntranceConfig() const {
        return boss_room_entrance_;
    }
    bool isLegacyBossRoomConditionEnabled() const {
        return enter_boss_room_condition_.enabled == 1;
    }
    const DungeonForceRevivalConfig& getForceRevivalConfig() const {
        return force_revival_;
    }
    int getUseFatigueOnlyStartDungeon() const {
        return use_fatigue_only_start_dungeon_;
    }
    // Physical STDungeonScript fields copied by set_dungeon.  These inline
    // predicates name the PVF tags consumed by the original callers; the
    // bytes remain part of CDungeon itself and are not offset-backed views.
    bool isAncientDungeon() const { return ancient_dungeon_ != 0; }
    bool isRevengeDungeon() const {
        return village_attack_revenge_dungeon_ != 0;
    }
    bool isDefenseDungeon() const { return defense_dungeon_ != 0; }
    int getRevengeDungeonMinPartyMembers() const {
        return revenge_dungeon_min_party_members_;
    }
    int getRevengeDungeonMaxPartyMembers() const {
        return revenge_dungeon_max_party_members_;
    }
    int getRevengeDungeonEntryLimit() const {
        return revenge_dungeon_entry_limit_;
    }
    bool isTowerOfDespairDungeon() const;
    int isTournamentDungeon() const;
    int getTournamentRoundFatigue() const;
    int isRiskDungeon() const;
    int GetPartyMemberCoinLimit() const;
    int IsEnterEachMap() const;
    // IDA_EA: 0x8365288
    // IDA_NAME: _ZNK8CDungeon15IsOpenEvenEnemyEv
    int IsOpenEvenEnemy() const;
    // IDA_EA: 0x830E5F6
    // IDA_NAME: _ZNK8CDungeon24getAICharacterAppearRateEv
    // DEMANGLED: CDungeon::getAICharacterAppearRate(void)const
    int getAICharacterAppearRate() const;
    // IDA_EA: 0x830E610 / 0x830E620 / 0x834BF56 / 0x834C75A.
    int IsHaveDummyMap() const;
    int GetDummyAppearCount() const;
    int ChooseRandomMap(int map_type,
                        int direction,
                        int entrance) const;
    int GetStartMap(int direction) const;

    // IDA_EA: 0x830E69E / 0x834D06C.
    const std::vector<MazeScript>*
    GetQuestMazeScriptVector(ENUM_MAZE_QUEST_TYPE quest_type) const;
    // IDA_EA: 0x834BEB8 / 0x834BF0E.  GetRandMaze deliberately retains the
    // original empty-vector precondition: its old body divides by size().
    MazeScript* GetRandMaze(int& index) const;
    MazeScript* GetMaze(int index) const;
    // IDA_EA: 0x834C9F0 / 0x834CB7C.  These validate a parsed maze against
    // the three dungeon-owned map tables and preserve old startup diagnostics.
    int VerifyMaze() const;
    int VerifyMaze(const MazeScript& maze) const;
    MazeScript* GetRandMazebyPartyCount(int member_count) const;

    // IDA_EA: 0x830E62E..0x830E69D.
    int getTryGenEventMonsterCnt() const;
    int getTryGenEventMonsterProb() const;
    int getEventMonsterTotalProb() const;
    const std::vector<stEventMonster_t>* getEventMonsters() const;
    int getTryGenSecondEventMonsterCnt() const;
    int getTryGenSecondEventMonsterProb() const;
    int getSecondEventMonsterTotalProb() const;
    const std::vector<stSecondEventMonster_t>*
    getSecondEventMonsters() const;
    int checkFreeRevivalCondition(int dungeon_diff) const;
    // IDA_EA: 0x8365316
    // IDA_NAME: _ZNK8CDungeon16getLimitCoinDiffEiRi
    int getLimitCoinDiff(int dungeon_diff, int& coin_limit) const;

    // IDA_EA: 0x8150920
    // IDA_NAME: _ZNK8CDungeon24getRandomTowerMapIndexesEv
    // DEMANGLED: CDungeon::getRandomTowerMapIndexes(void)const
    const RandomTowerMapIndexTable& getRandomTowerMapIndexes() const;
    // IDA_EA: 0x815092E
    // IDA_NAME: _ZNK8CDungeon16hasTowerItemDropEv
    // DEMANGLED: CDungeon::hasTowerItemDrop(void)const
    int hasTowerItemDrop() const;
private:
    friend struct CDungeonLayoutChecks;
    // CDataManager::VerifyDungeon @0x8362B44 reads this exact clear-item
    // table before calling VerifyMaze; retain owner-side typed access.
    friend class CDataManager;
    friend class WarField;
    friend class WarRoom;
    // CParty's original reward paths read this physical CDungeon state while
    // selecting circulation-statistic buckets.  Keeping the friendship
    // preserves that direct relationship without an offset helper or a new
    // exported CDungeon facade.
    friend class CParty;
    // Village::set_village @0x86C33B8 appends its town index directly to
    // the dungeon's +0x6d4 vector when the town requires that dungeon to be
    // cleared.  Preserve the original owner-to-owner relationship without a
    // fabricated public mutator or a raw layout projection.
    friend class Village;
    // CUser::exceptedStateMoneyLog reads the same original circulation class
    // byte after following its owning party's active dungeon pointer.
    friend class CUser;
    // CBossTower::onChargeRequireItem @0x814530C reads this original script
    // record directly at +0x7f4/+0x7f8/+0x7fc while expelling unready users.
    friend class WongWork::CBossTower;
    // TowerOfDespairMgr::CheckEnterable consumes the same required-item
    // record used by the original TOD admission path.  This friendship keeps
    // that owner storage internal instead of introducing a fabricated getter.
    friend class TowerOfDespairMgr;
    // The derived entry handler is the only other original owner that reads
    // the admission item record at +0x7f4.
    friend class CDungeon_TowerOfDespair;
    // IDA 0x826AB9E reads the quick-party reward-table row selector directly
    // from +0x89c while deciding the minimum matching population.
    friend class QuickParty::CQuickPartySystemManager;
    // IDA 0x8300C76..0x8304804 is the CBattle_Field map-assembly cluster.
    // It consumes these named CDungeon script members directly.
    friend class CBattle_Field;
    // ProcStage's original accessors read the stage dungeon and its advance
    // altar type directly.  Preserve that proved ownership instead of
    // introducing a second script-value accessor ABI.
    friend class advancealtar::ProcStage;

    typedef __gnu_cxx::hash_map<int, CMap*> StartMapHash;
    typedef std::multimap<int, CMap*> DirectionMapList;

    int32_t dungeon_inheritance_type_;          // +0x004
    int32_t dungeon_index_;                     // +0x008
    int32_t min_level_;                         // +0x00c
    int32_t standard_level_;                    // +0x010
    float exp_weight_;                          // +0x014
    std::string dungeon_name_;                  // +0x018
    std::map<int, int> clear_item_rates_;       // +0x01c
    int32_t heroes_required_quest_;             // +0x034
    uint8_t dimension_possible_;                // +0x038
    int8_t dimension_inout_count_;              // +0x039
    uint8_t dimension_min_party_members_;       // +0x03a
    uint8_t limit_party_count_;                 // +0x03b
    uint8_t limit_inout_count_;                 // +0x03c

    std::vector<std::pair<int, int> > drop_items_;          // +0x040
    std::vector<std::pair<int, int> > object_drop_items_;   // +0x04c
    std::vector<stDungeonAssignItem_t>
        special_passive_object_items_;                       // +0x058
    StartMapHash start_maps_[16];                             // +0x064
    DirectionMapList normal_maps_[16];                       // +0x1a4
    DirectionMapList boss_maps_[16];                         // +0x324
    DirectionMapList dummy_maps_[16];                        // +0x4a4

    uint8_t has_dummy_maps_;                                 // +0x624
    int32_t dummy_appear_count_;                             // +0x628
    std::vector<MazeScript> maze_scripts_;                   // +0x62c
    std::vector<MazeScript> quest_maze_scripts_[2];          // +0x638
    int32_t ai_character_appear_rate_;                       // +0x650
    int32_t random_tower_max_stage_;                         // +0x654
    RandomTowerMapIndexTable random_tower_map_indexes_;      // +0x658
    int32_t dungeon_kind_;                                   // +0x670
    std::vector<int> map_index_weights_;                     // +0x674
    int32_t map_index_weight_count_;                         // +0x680
    int32_t try_gen_event_monster_count_;                    // +0x684
    int32_t try_gen_event_monster_probability_;              // +0x688
    int32_t event_monster_total_probability_;                // +0x68c
    std::vector<stEventMonster_t> event_monsters_;           // +0x690
    int32_t try_gen_second_event_monster_count_;             // +0x69c
    int32_t try_gen_second_event_monster_probability_;       // +0x6a0
    int32_t second_event_monster_total_probability_;         // +0x6a4
    std::vector<stSecondEventMonster_t> second_event_monsters_; // +0x6a8
    uint8_t limit_stackable_item_in_tower_;                  // +0x6b4
    uint8_t tower_item_drop_;                                // +0x6b5
    int32_t runtime_value_6b8_;                              // +0x6b8
    std::vector<DimensionPartyCount> dimension_party_counts_; // +0x6bc
    uint8_t no_fatigue_dungeon_;                             // +0x6c8
    uint8_t dimension_party_count_enabled_;                  // +0x6c9
    int32_t runtime_value_6cc_;                              // +0x6cc
    uint8_t enter_each_map_;                                 // +0x6d0
    uint8_t open_even_enemy_;                                // +0x6d1
    std::vector<int> village_indices_;                       // +0x6d4
    int32_t champion_spawn_rates_[5];                        // +0x6e0
    STWarRoomData war_room_data_;                            // +0x6f4
    RequiredItem required_item_;                             // +0x7f4
    uint8_t defense_dungeon_;                                // +0x800
    // Imported from STDungeonScript::value_2ac by the [advance altar type]
    // parser.  ProcStage::getStageType reads this exact word.
    int32_t advance_altar_stage_type_;                        // +0x804
    int32_t script_values_808_[3];                           // +0x808
    std::vector<int> dungeon_runtime_values_;                // +0x814
    int32_t script_values_820_[3];                           // +0x820
    advancealtar::ClearRewardData clear_reward_data_;        // +0x82c
    advancealtar::SurvivalRewardData survival_reward_data_;  // +0x850
    uint8_t event_dungeon_;                                  // +0x85c
    uint8_t event_dungeon_difficulty_;                       // +0x85d
    uint8_t event_dungeon_cof_;                              // +0x85e
    uint8_t event_dungeon_block_item_use_;                   // +0x85f
    // Runtime projection of STDungeonScript::event_required_item.
    RequiredItem additional_required_item_;                  // +0x860
    std::vector<std::pair<int, int> > recovery_stair_items_; // +0x86c
    int8_t revenge_dungeon_min_party_members_;               // +0x878
    int8_t revenge_dungeon_max_party_members_;               // +0x879
    uint8_t village_attack_revenge_dungeon_;                 // +0x87a
    uint8_t revenge_dungeon_entry_limit_;                    // +0x87b
    int32_t coin_limit_;                                    // +0x87c
    int32_t recovery_stair_values_[5];                       // +0x880
    int32_t script_value_894_;                               // +0x894
    int32_t script_value_898_;                               // +0x898
    uint8_t ancient_dungeon_;                                // +0x89c
    uint8_t hell_dungeon_;                                   // +0x89d
    // Read by the CParty reward and in/out flows (for example 0x85AAE02).
    // A nonzero value selects the alternate circulation-statistic bucket.
    uint8_t circulation_statistic_class_;                    // +0x89e
    uint8_t blood_dungeon_type_;                             // +0x89f
    int32_t blood_max_round_;                                // +0x8a0
    int32_t script_value_8a4_;                               // +0x8a4
    int8_t tournament_dungeon_state_;                        // +0x8a8
    std::map<int, TournamentRewardRate> tournament_rewards_; // +0x8ac
    TournamentRewardItemRate tournament_reward_items_;       // +0x8c4
    float tournament_reward_weight_;                         // +0x8d4
    std::map<uint8_t, uint32_t> tower_reward_rates_;         // +0x8d8
    std::vector<STNamedMonsterMapPos> named_monster_positions_; // +0x8f0
    uint8_t quest_npc_dungeon_;                              // +0x8fc
    // Runtime projection of STDungeonScript::coin_info_enabled.  The
    // three-byte alignment gap before the existing vector is its ABI-safe
    // owner; no legacy field moves.
    uint8_t coin_info_enabled_;                              // +0x8fd
    uint8_t reserved_8fe_[2];                                // +0x8fe
    std::vector<std::vector<float> > monster_difficulty_bonus_; // +0x900
    stConditionEnterBossRoom_t enter_boss_room_condition_;   // +0x90c
    std::map<int, UseCoinDungeonDiff> use_coin_difficulty_;  // +0x91c
    uint8_t sao_dungeon_;                                   // +0x934
    uint8_t tower_scenario_enabled_;                        // +0x935
    uint8_t zombie_dungeon_;                                // +0x936
    uint8_t anton_dungeon_;                                 // +0x937
    int32_t event_monster_random_map_;                       // +0x938
    int32_t reserved_93c_;                                  // +0x93c
    uint8_t special_dungeon_;                                // +0x940
    uint8_t no_giveup_penalty_;                              // +0x941
    uint8_t blue_marble_dungeon_;                            // +0x942
    uint8_t broadcast_event_dungeon_;                        // +0x943
    int32_t linked_next_second_value_total_;                 // +0x944
    std::vector<LinkedDungeonNextEntry> linked_next_entries_; // +0x948
    std::vector<int32_t> linked_previous_dungeon_ids_;       // +0x954
    // Client-owned portal definition projected from the linked-dungeon
    // child.  Normal clear NOTI31 makes the client instantiate it from DGN;
    // this must not mutate the process-global CMap catalog.
    uint8_t on_clear_add_passive_object_enabled_;            // +0x960
    uint8_t remain_monster_count_visible_;                   // +0x961
    uint8_t event_dungeon_block_skill_use_;                  // +0x962
    uint8_t species_dungeon_;                                // +0x963
    int32_t on_clear_add_passive_object_values_[3];          // +0x964: id,x,y
    uint8_t ignore_default_dungeon_clear_;                   // +0x970
    uint8_t free_difficulty_;                                // +0x971
    uint8_t reserved_972_[2];                                // +0x972
    uint8_t impossible_dungeon_classification_;              // +0x974
    uint8_t guide_movie_dungeon_;                            // +0x975
    uint8_t reserved_976_[2];                                // +0x976
    int32_t shared_difficult_dungeon_index_;                 // +0x978
    std::vector<DungeonMinimapIconRule> dungeon_minimap_icon_rules_; // +0x97c
    std::vector<int32_t> real_dungeon_checkup_monster_ids_;  // +0x988
    std::vector<int32_t> real_dungeon_checkup_passive_object_ids_; // +0x994
    std::vector<int32_t> real_dungeon_checkup_apc_ids_;      // +0x9a0
    std::vector<DungeonWarpMapCondition> warp_map_conditions_; // +0x9ac
    DungeonCommonTimerConfig common_timer_;                  // +0x9b8
    DungeonBossRoomEntranceConfig boss_room_entrance_;       // +0x9c8
    DungeonForceRevivalConfig force_revival_;                // +0xa10
    int32_t use_fatigue_only_start_dungeon_;                 // +0xa20
    RequiredItem added_required_item_;                        // +0xa24
    std::vector<DungeonExpBonusMonster> dungeon_exp_bonus_monsters_; // +0xa30
    int32_t mob_level_character_level_replace_mode_;          // +0xa3c
    DungeonAppendageDestroyObjectConfig appendage_destroy_object_; // +0xa40
    DungeonLostLandConfig lost_land_;                         // +0xa5c
    DungeonMonsterRandomAppearConfig monster_random_appear_;  // +0xa90
    DungeonClearPartyBuffCardConfig clear_party_buff_cards_;  // +0xaa0
    DungeonNateramTimeAttackConfig nateram_time_attack_;       // +0xab0
    DungeonRaidConfig raid_;                                  // +0xabc
    std::vector<DungeonRandomAppearRateEntry> random_appear_rates_; // +0xacc
    std::vector<DungeonBonusBossMapEntry> bonus_boss_maps_;    // +0xad8
};

// The class is polymorphic, so these checks are intentionally kept in its
// friend instead of making layout fields public.  Each offset is observed in
// CDungeon C2/D2 (0x8373F3C/0x8376FD8) or set_dungeon (0x834ACC4).
#if defined(__SIZEOF_POINTER__) && __SIZEOF_POINTER__ == 4
struct CDungeonLayoutChecks {
    static_assert(__builtin_offsetof(CDungeon, dungeon_inheritance_type_) == 0x004,
                  "CDungeon inheritance offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, dungeon_name_) == 0x018,
                  "CDungeon name offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, clear_item_rates_) == 0x01c,
                  "CDungeon clear-rate map offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, drop_items_) == 0x040,
                  "CDungeon drop-items offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, special_passive_object_items_) == 0x058,
                  "CDungeon passive-items offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, start_maps_) == 0x064,
                  "CDungeon start-map table offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, normal_maps_) == 0x1a4,
                  "CDungeon normal-map table offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, boss_maps_) == 0x324,
                  "CDungeon boss-map table offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, dummy_maps_) == 0x4a4,
                  "CDungeon dummy-map table offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, maze_scripts_) == 0x62c,
                  "CDungeon maze offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, random_tower_map_indexes_) == 0x658,
                  "CDungeon random-tower map offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, dungeon_kind_) == 0x670,
                  "CDungeon kind offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, event_monsters_) == 0x690,
                  "CDungeon event-monster offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, second_event_monsters_) == 0x6a8,
                  "CDungeon second-event-monster offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, dimension_party_counts_) == 0x6bc,
                  "CDungeon dimension-count offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, village_indices_) == 0x6d4,
                  "CDungeon village-index vector offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, war_room_data_) == 0x6f4,
                  "CDungeon war-room offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, required_item_) == 0x7f4,
                  "CDungeon required-item offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, defense_dungeon_) == 0x800,
                  "CDungeon defense-dungeon flag offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, dungeon_runtime_values_) == 0x814,
                  "CDungeon runtime-vector offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, clear_reward_data_) == 0x82c,
                  "CDungeon clear-reward offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, survival_reward_data_) == 0x850,
                  "CDungeon survival-reward offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, event_dungeon_) == 0x85c,
                  "CDungeon event-dungeon flag offset mismatch");
    static_assert(__builtin_offsetof(CDungeon,
                                     event_dungeon_difficulty_) == 0x85d,
                  "CDungeon event-difficulty offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, event_dungeon_cof_) == 0x85e,
                  "CDungeon event-cof offset mismatch");
    static_assert(__builtin_offsetof(CDungeon,
                                     event_dungeon_block_item_use_) == 0x85f,
                  "CDungeon event item-block offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, additional_required_item_) == 0x860,
                  "CDungeon additional-required-item offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, recovery_stair_items_) == 0x86c,
                  "CDungeon recovery-stair offset mismatch");
    static_assert(__builtin_offsetof(
                      CDungeon, revenge_dungeon_min_party_members_) == 0x878,
                  "CDungeon revenge minimum-party offset mismatch");
    static_assert(__builtin_offsetof(
                      CDungeon, revenge_dungeon_max_party_members_) == 0x879,
                  "CDungeon revenge maximum-party offset mismatch");
    static_assert(__builtin_offsetof(CDungeon,
                                     village_attack_revenge_dungeon_) ==
                      0x87a,
                  "CDungeon revenge-dungeon offset mismatch");
    static_assert(__builtin_offsetof(CDungeon,
                                     revenge_dungeon_entry_limit_) == 0x87b,
                  "CDungeon revenge entry-limit offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, ancient_dungeon_) == 0x89c,
                  "CDungeon ancient-dungeon offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, hell_dungeon_) == 0x89d,
                  "CDungeon hell-dungeon flag offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, circulation_statistic_class_) == 0x89e,
                  "CDungeon circulation-statistic class offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, coin_limit_) == 0x87c,
                  "CDungeon coin-limit offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, tournament_rewards_) == 0x8ac,
                  "CDungeon tournament-reward map offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, tournament_reward_items_) == 0x8c4,
                  "CDungeon tournament-item-rate offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, tower_reward_rates_) == 0x8d8,
                  "CDungeon tower-reward map offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, named_monster_positions_) == 0x8f0,
                  "CDungeon named-monster offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, coin_info_enabled_) == 0x8fd,
                  "CDungeon coin-info flag offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, monster_difficulty_bonus_) == 0x900,
                  "CDungeon difficulty-bonus offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, enter_boss_room_condition_) == 0x90c,
                  "CDungeon boss-room condition offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, blood_max_round_) == 0x8a0,
                  "CDungeon blood max-round offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, use_coin_difficulty_) == 0x91c,
                  "CDungeon use-coin map offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, sao_dungeon_) == 0x934,
                  "CDungeon SAO-dungeon offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, special_dungeon_) == 0x940,
                  "CDungeon special-dungeon offset mismatch");
    static_assert(__builtin_offsetof(CDungeon,
                                     broadcast_event_dungeon_) == 0x943,
                  "CDungeon broadcast-event offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, linked_next_entries_) == 0x948,
                  "CDungeon linked-next vector offset mismatch");
    static_assert(__builtin_offsetof(CDungeon,
                                     linked_previous_dungeon_ids_) == 0x954,
                  "CDungeon linked-previous vector offset mismatch");
    static_assert(__builtin_offsetof(CDungeon,
                                     ignore_default_dungeon_clear_) == 0x970,
                  "CDungeon ignore-default-clear offset mismatch");
    static_assert(__builtin_offsetof(CDungeon,
                                     remain_monster_count_visible_) == 0x961,
                  "CDungeon remain-monster visibility offset mismatch");
    static_assert(__builtin_offsetof(CDungeon,
                                     event_dungeon_block_skill_use_) == 0x962,
                  "CDungeon event skill-block offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, species_dungeon_) == 0x963,
                  "CDungeon species-dungeon offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, free_difficulty_) == 0x971,
                  "CDungeon free-difficulty offset mismatch");
    static_assert(__builtin_offsetof(CDungeon,
                                     impossible_dungeon_classification_) ==
                      0x974,
                  "CDungeon impossible-classification offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, guide_movie_dungeon_) == 0x975,
                  "CDungeon guide-movie offset mismatch");
    static_assert(__builtin_offsetof(CDungeon,
                                     shared_difficult_dungeon_index_) ==
                      0x978,
                  "CDungeon shared-difficult-index offset mismatch");
    static_assert(__builtin_offsetof(CDungeon,
                                     dungeon_minimap_icon_rules_) == 0x97c,
                  "CDungeon minimap-icon vector offset mismatch");
    static_assert(__builtin_offsetof(CDungeon,
                                     real_dungeon_checkup_monster_ids_) ==
                      0x988,
                  "CDungeon real-dungeon monster vector offset mismatch");
    static_assert(__builtin_offsetof(
                      CDungeon, real_dungeon_checkup_passive_object_ids_) ==
                      0x994,
                  "CDungeon real-dungeon passive vector offset mismatch");
    static_assert(__builtin_offsetof(CDungeon,
                                     real_dungeon_checkup_apc_ids_) == 0x9a0,
                  "CDungeon real-dungeon APC vector offset mismatch");
    static_assert(__builtin_offsetof(CDungeon,
                                     warp_map_conditions_) == 0x9ac,
                  "CDungeon warp-map vector offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, common_timer_) == 0x9b8,
                  "CDungeon common-timer offset mismatch");
    static_assert(__builtin_offsetof(CDungeon,
                                     boss_room_entrance_) == 0x9c8,
                  "CDungeon boss-room config offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, force_revival_) == 0xa10,
                  "CDungeon force-revival offset mismatch");
    static_assert(__builtin_offsetof(
                      CDungeon, use_fatigue_only_start_dungeon_) == 0xa20,
                  "CDungeon start-fatigue offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, added_required_item_) == 0xa24,
                  "CDungeon added-required-item offset mismatch");
    static_assert(__builtin_offsetof(CDungeon,
                                     dungeon_exp_bonus_monsters_) == 0xa30,
                  "CDungeon dungeon-exp-bonus offset mismatch");
    static_assert(__builtin_offsetof(
                      CDungeon, mob_level_character_level_replace_mode_) ==
                      0xa3c,
                  "CDungeon mob-level replacement offset mismatch");
    static_assert(__builtin_offsetof(CDungeon,
                                     appendage_destroy_object_) == 0xa40,
                  "CDungeon appendage-destroy offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, lost_land_) == 0xa5c,
                  "CDungeon lost-land offset mismatch");
    static_assert(__builtin_offsetof(CDungeon,
                                     monster_random_appear_) == 0xa90,
                  "CDungeon monster-random offset mismatch");
    static_assert(__builtin_offsetof(CDungeon,
                                     clear_party_buff_cards_) == 0xaa0,
                  "CDungeon clear-party-card offset mismatch");
    static_assert(__builtin_offsetof(CDungeon,
                                     nateram_time_attack_) == 0xab0,
                  "CDungeon Nateram offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, raid_) == 0xabc,
                  "CDungeon raid offset mismatch");
    static_assert(__builtin_offsetof(CDungeon,
                                     random_appear_rates_) == 0xacc,
                  "CDungeon random-appear offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, bonus_boss_maps_) == 0xad8,
                  "CDungeon bonus-boss offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, tower_scenario_enabled_) ==
                      0x935,
                  "CDungeon tower-scenario offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, zombie_dungeon_) == 0x936,
                  "CDungeon zombie-dungeon offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, anton_dungeon_) == 0x937,
                  "CDungeon Anton-dungeon offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, no_giveup_penalty_) == 0x941,
                  "CDungeon no-giveup offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, blue_marble_dungeon_) == 0x942,
                  "CDungeon BlueMarble-dungeon offset mismatch");
    static_assert(__builtin_offsetof(CDungeon,
                                     event_monster_random_map_) == 0x938,
                  "CDungeon event-random-map value offset mismatch");
    static_assert(__builtin_offsetof(CDungeon, reserved_93c_) == 0x93c,
                  "CDungeon event-random-map tail offset mismatch");
};
#endif

// IDA unit: 05_world_enter_village/CDungeonList.
// IDA_EA: 0x834D320, 0x834D376.
class CDungeonList {
public:
    // The original storage itself is this hash_map.  Expose its const
    // iterator only to owner-side diagnostic consumers that must retain the
    // binary's native traversal order without rebuilding a parallel index.
    typedef __gnu_cxx::hash_map<int, CDungeon*> DungeonHash;
    typedef DungeonHash::const_iterator const_iterator;

    CDungeonList();
    ~CDungeonList();
    int load_list();
    int destroy();
    int insert_dungeon(CDungeon* dungeon);
    CDungeon* find_dungeon(int dungeon_index) const;
    CDungeon* get_dungeon_at_index(int ordinal) const;
    CDungeonList* getDungeonIndexList();
    int size();

    const_iterator begin() const { return dungeons_.begin(); }
    const_iterator end() const { return dungeons_.end(); }

private:
    DungeonHash dungeons_;
};

// IDA unit: 05_world_enter_village/CMapList.
// IDA_EA: 0x834EDA0, 0x834F18E, 0x834F4BA.
class CMapList {
public:
    CMapList();
    ~CMapList();
    bool destroy();
    int insert_map(int area,
                   int direction,
                   CMap* map,
                   std::vector<PVPMAP_DATA>& pvp_map_data);
    CMap* find_map(int map_index);
    static void LoadPvPSinglePlayableMap(char* filename);
    CMapList* GetMapList();
    int GetPVPMapCount() const;

    // Declaration-only direct C consumer edge.
    // IDA_EA: 0x834F5C8
    // IDA_NAME: _ZN8CMapList13GetPvpMapInfoEiR10PvPMapInfo
    // DEMANGLED: CMapList::GetPvpMapInfo(int,PvPMapInfo &)
    static int GetPvpMapInfo(int map_no, PvPMapInfo& info);
private:
    // CDataManager::Verify @0x8360D94 preserves the direct old map-index
    // traversal and its last-entry result semantics.
    friend class CDataManager;
    typedef __gnu_cxx::hash_map<int, CMap*> MapHash;
    MapHash maps_;
    MapHash normal_maps_[16];
    MapHash boss_maps_[16];
    MapHash dummy_maps_[16];
    int pvp_map_count_;
    static std::map<int, PvPMapInfo> mapPvpMapInfo_;
};

#if defined(__SIZEOF_POINTER__) && __SIZEOF_POINTER__ == 4
struct CMapLayoutChecks {
    static_assert(__builtin_offsetof(CMap, extension_) == 0x130,
                  "CMap legacy IDA prefix mismatch");
};
static_assert(offsetof(STMapScript, extension) == 0x37c,
              "STMapScript legacy IDA prefix mismatch");
static_assert(sizeof(STMapScript) == 0x5d4,
              "STMapScript DNF12 semantic extension size mismatch");
static_assert(sizeof(CMap) == 0x388,
              "CMap DNF12 semantic extension size mismatch");
static_assert(sizeof(RequiredItem) == 0x0c,
              "RequiredItem IDA size mismatch");
static_assert(sizeof(STMonsterTypeSpawnProb) == 0x10,
              "STMonsterTypeSpawnProb IDA size mismatch");
static_assert(sizeof(STWarRoomData) == 0x100,
              "STWarRoomData IDA size mismatch");
static_assert(sizeof(RandomList) == 0x8,
              "RandomList IDA ABI size mismatch");
static_assert(sizeof(CDungeon) == 0xae4,
              "CDungeon semantic extension size mismatch");
static_assert(sizeof(CDungeonList) == 0x14,
              "CDungeonList IDA size mismatch");
static_assert(sizeof(CMapList) == 0x3d8, "CMapList IDA size mismatch");
#endif

int ImportMapScript(STMapScript* script, const char* filename);
int ImportDungeonScript(STDungeonScript* script, const char* filename);

void ScanChampionFeatures(int feature_count, STAssignMonster& monster)
    __asm__(DNF_COMPILER_SYMBOL("_Z20ScanChampionFeaturesiR15STAssignMonster"));
void ScanChampionFeatures(int feature_count,
                          STAICharacterMapArrangeData& character)
    __asm__(DNF_COMPILER_SYMBOL("_Z20ScanChampionFeaturesiR27STAICharacterMapArrangeData"));

#endif  // DNF_DATAMANAGER_MAP_RUNTIME_H_
