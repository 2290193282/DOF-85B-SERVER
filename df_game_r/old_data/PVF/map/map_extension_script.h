#ifndef DNF_OLD_DATA_PVF_MAP_MAP_EXTENSION_SCRIPT_H_
#define DNF_OLD_DATA_PVF_MAP_MAP_EXTENSION_SCRIPT_H_

#include <stddef.h>
#include <stdint.h>

#include <string>
#include <map>
#include <utility>
#include <vector>

#include "old_data/PVF/map/map_script_types.h"

struct STMapScript;

struct MapDarknessScript {
    MapDarknessScript();

    int32_t minimum;
    int32_t maximum;
    int32_t character_darkness;
    int32_t ground_brighten_width;
    int32_t ground_brighten_height;
    int32_t character_brighten_width;
    int32_t character_brighten_height;
    int32_t brighten_time;
};

struct MapConditionalSummonMonster {
    MapConditionalSummonMonster();

    STAssignMonster monster;
    int32_t condition_values[3];
};

struct MapScrollAnimation {
    MapScrollAnimation();

    std::string filename;
    std::string layer;
    int32_t values[4];
};

struct MapMinimapMetadata {
    MapMinimapMetadata();

    bool has_background;
    std::string background_image;
    int32_t background_index;
    bool has_upper_frame;
    std::string upper_frame_image;
    int32_t upper_frame_index;
    bool has_foreground_alpha;
    int32_t foreground_alpha;
    bool has_pattern;
    std::string pattern_image;
    bool has_title;
    std::string title;
    bool has_sub_title;
    std::string sub_title;
    bool has_user_position;
    int32_t user_position_x;
    int32_t user_position_y;
    bool has_force_draw_pattern;
    int32_t force_draw_pattern;
    bool has_alternative_image;
    std::string alternative_image;
    bool has_land_type;
    std::string land_type;
};

struct MapMotionAnimation {
    MapMotionAnimation();

    std::string filename;
    std::string layer;
    int32_t start_x;
    int32_t start_y;
    int32_t end_x;
    int32_t end_y;
    int32_t position_z;
    int32_t duration;
};

struct MapBeforeRenderingInfo {
    MapBeforeRenderingInfo();

    int32_t map_index;
    std::vector<uint8_t> monster_locks;
    int32_t change_delay;
    bool has_draw_original_map;
    bool draw_original_map;
    bool has_flash_count;
    int32_t flash_count;
    bool has_hide_monster;
    bool hide_monster;
    bool has_flash_rgba;
    int32_t flash_rgba[4];
};

struct MapLayerMovementInfo {
    MapLayerMovementInfo();

    bool has_z_position_under;
    int32_t z_position_under;
    bool all_dead_case_passable;
    bool revival;
    bool movie_end;
    bool revival_map;
};

struct MapBeltScrollAnimation {
    MapBeltScrollAnimation();
    std::string kind;
    std::string filename;
    int32_t values[4];
};

struct MapBeltScrollInfo {
    MapBeltScrollInfo();
    bool present;
    std::string direction_kind;
    int32_t direction;
    int32_t fix_tile_collision_to_screen;
    int32_t scroll_end_map_size;
    std::vector<MapBeltScrollAnimation> animations;
};

struct MapCameraForceMoveInfo {
    MapCameraForceMoveInfo();
    bool present;
    int32_t start_time;
    int32_t start_position[3];
    int32_t end_position[3];
    int32_t move_speed;
    int32_t move_acceleration;
    int32_t move_speed_limit;
    bool character_lock_in_camera_focus;
    bool camera_position_fix_when_move_end;
};

struct MapMinimapProcessBarInfo {
    MapMinimapProcessBarInfo();
    bool present;
    std::string mode;  // raw TYPE selector: [width] or [height]
    std::string background_image;  // raw STRING image path
    int32_t background_image_index;
    std::string icon_image;  // raw STRING image path
    int32_t icon_image_index;
    int32_t start_position[2];
    int32_t end_position[2];
    int32_t draw_position[2];
};

// Keep the official map-script tail's old-server i386 COW-string layout
// explicit so a toolchain ABI change cannot silently move or truncate it.
#if defined(__SIZEOF_POINTER__) && __SIZEOF_POINTER__ == 4
static_assert(sizeof(std::string) == 0x04u,
              "old df_game_r requires the i386 COW std::string ABI");
static_assert(sizeof(MapMinimapProcessBarInfo) == 0x30u,
              "MapMinimapProcessBarInfo i386 ABI size must stay 0x30");
static_assert(offsetof(MapMinimapProcessBarInfo, present) == 0x00u,
              "MapMinimapProcessBarInfo present flag must stay at +0x00");
static_assert(offsetof(MapMinimapProcessBarInfo, mode) == 0x04u,
              "MapMinimapProcessBarInfo mode must stay at +0x04");
static_assert(offsetof(MapMinimapProcessBarInfo, background_image) == 0x08u,
              "MapMinimapProcessBarInfo background image must stay at +0x08");
static_assert(offsetof(MapMinimapProcessBarInfo, background_image_index) ==
                  0x0Cu,
              "MapMinimapProcessBarInfo background index must stay at +0x0c");
static_assert(offsetof(MapMinimapProcessBarInfo, icon_image) == 0x10u,
              "MapMinimapProcessBarInfo icon image must stay at +0x10");
static_assert(offsetof(MapMinimapProcessBarInfo, icon_image_index) == 0x14u,
              "MapMinimapProcessBarInfo icon index must stay at +0x14");
static_assert(offsetof(MapMinimapProcessBarInfo, start_position) == 0x18u,
              "MapMinimapProcessBarInfo start position must stay at +0x18");
static_assert(offsetof(MapMinimapProcessBarInfo, end_position) == 0x20u,
              "MapMinimapProcessBarInfo end position must stay at +0x20");
static_assert(offsetof(MapMinimapProcessBarInfo, draw_position) == 0x28u,
              "MapMinimapProcessBarInfo draw position must stay at +0x28");
#endif

struct MapSummonLineRecord {
    MapSummonLineRecord();
    int32_t summon_key;
    int32_t position[4];
    std::string type;
    int32_t monster_values[4];
    std::string monster_spawn_type;
    std::string monster_rank_type;
    int32_t item_count;
    int32_t index;
    int32_t life_time;
    int32_t distance[3];
};

struct MapSummonLineInfo {
    MapSummonLineInfo();
    bool present;
    bool has_gold_limits;
    int32_t gold_count;
    int32_t max_gold_at_once;
    int32_t max_gold_in_dungeon;
    std::vector<std::pair<int32_t, int32_t> > phases;
    std::vector<MapSummonLineRecord> summons;
};

struct STDayAttackedMonsterInfo {
    int32_t weekday;
    std::vector<STAttackedMonster> monsters;
};

struct STSpecificAttackedMonster {
    int32_t specific_group_index;
    int32_t specific_parameters[3];
    STAttackedMonster monster;
};

// Generic specific records have no verified gameplay consumer here. Preserve
// all thirteen ordered source integers rather than inventing parameter names
// or replacing a source weight with a derived cumulative weight.
struct MapSpecificAttackedMonsterRecord {
    enum { FIELD_COUNT = 13 };
    int32_t fields[FIELD_COUNT];
};

enum { kMaxMapSpecificAttackedMonsterRecords = 4096 };

struct STDaySpecificAttackedMonsterInfo {
    int32_t weekday;
    std::vector<STSpecificAttackedMonster> monsters;
};

namespace MapTownAreaSwitchConditionKind {
enum T {
    INTEGRATED_CHANNEL = 1
};
}

struct MapTownAreaSwitchCondition {
    int32_t kind;
    int32_t source_index;
    int32_t replacement_index;
};

// Typed tail appended to the official STMapScript/CMap owners.  The first
// 0x37c/0x130 bytes of those owners remain the recovered legacy ABI; this
// aggregate is the formal schema extension and is never stored in a
// process-global lookup sidecar.
struct MapExtensionScript {
    MapExtensionScript();
    MapExtensionScript(const MapExtensionScript& rhs);
    ~MapExtensionScript();
    MapExtensionScript& operator=(const MapExtensionScript& rhs);
    void Clear();

    bool has_darkness;
    MapDarknessScript darkness;
    std::vector<MapConditionalSummonMonster> conditional_summon_monsters;
    std::vector<MapScrollAnimation> scroll_animations;
    bool has_additional_gravity;
    int32_t additional_gravity;
    bool has_jump_power_rate;
    int32_t jump_power_rate;
    bool disable_character_escape_stuck;
    bool disable_item_escape_stuck;
    bool disable_rebirth;
    bool cannot_use_coin;
    bool no_revival_timer_limit;
    bool ignore_diehard;
    bool arcade_camera_mode;
    bool center_fixed_camera;
    bool draw_monster_count;
    bool has_boss_clear_bonus_rate;
    int32_t boss_clear_bonus_rate;
    bool has_item_escape_stuck_position_option;
    int32_t item_escape_stuck_position_option;
    bool has_time_training;
    int32_t time_training;
    bool has_preserve_player_corpse;
    int32_t preserve_player_corpse;
    bool has_use_skill_change;
    int32_t use_skill_change;
    bool has_use_fatigue;
    int32_t use_fatigue;
    bool has_use_endurance;
    int32_t use_endurance;
    bool has_use_give_up_penalty;
    int32_t use_give_up_penalty;
    bool has_revive_dialog;
    int32_t revive_npc_id;
    std::string revive_dialog;
    std::vector<std::string> tournament_enemy_display_names;
    std::vector<int32_t> map_buff_ids;
    bool block_stackable_items;
    std::vector<int32_t> block_stackable_item_exceptions;
    std::vector<int32_t> pvp_channel_limit_npc_ids;
    bool pathgate_disabled;
    bool has_background_correction;
    int32_t background_correction;
    std::vector<MapMotionAnimation> iga_animations;
    std::vector<MapMotionAnimation> map_over_move_animations;
    std::vector<MapBeforeRenderingInfo> before_rendering;
    MapLayerMovementInfo layered_movement;
    MapBeltScrollInfo belt_scroll;
    MapCameraForceMoveInfo camera_force_move;
    MapMinimapProcessBarInfo minimap_process_bar;
    MapSummonLineInfo summon_line;
    MapMinimapMetadata minimap;
    // The target client places its weekday owner at MapScript +0x5a4.  Keep
    // that offset in the expanded server script while retaining the complete
    // typed extension prefix above.
    std::vector<MapTownAreaSwitchCondition> town_area_switch_conditions;
    // Occupy exactly the recovered12-byte reserve without moving either
    // existing weekday owner or expanding the formal map-script ABI.
    std::vector<MapSpecificAttackedMonsterRecord> specific_attacked_monsters;
    std::map<int32_t, STDayAttackedMonsterInfo> day_attacked_monsters;
    std::map<int32_t, STDaySpecificAttackedMonsterInfo>
        day_specific_attacked_monsters;
};

#if defined(__i386__)
static_assert(sizeof(STDayAttackedMonsterInfo) == 0x10u,
              "STDayAttackedMonsterInfo i386 size mismatch");
static_assert(sizeof(STSpecificAttackedMonster) == 0x34u,
              "STSpecificAttackedMonster i386 size mismatch");
static_assert(sizeof(MapSpecificAttackedMonsterRecord) == 0x34u,
              "Generic specific record must preserve13 int32 source fields");
static_assert(sizeof(std::vector<MapSpecificAttackedMonsterRecord>) == 0x0cu,
              "Generic specific owner must fit the recovered12-byte reserve");
static_assert(sizeof(STDaySpecificAttackedMonsterInfo) == 0x10u,
              "STDaySpecificAttackedMonsterInfo i386 size mismatch");
static_assert(sizeof(MapTownAreaSwitchCondition) == 0x0cu,
              "MapTownAreaSwitchCondition i386 size mismatch");
static_assert(sizeof(MapExtensionScript) == 0x258u,
              "MapExtensionScript DNF12 i386 size mismatch");
static_assert(offsetof(MapExtensionScript, darkness) == 0x004u,
              "MapExtensionScript darkness offset drift");
static_assert(offsetof(MapExtensionScript, conditional_summon_monsters) ==
                  0x024u,
              "MapExtensionScript conditional-summon offset drift");
static_assert(offsetof(MapExtensionScript, scroll_animations) == 0x030u,
              "MapExtensionScript scroll-animation offset drift");
static_assert(offsetof(MapExtensionScript, boss_clear_bonus_rate) == 0x058u,
              "MapExtensionScript boss-clear bonus offset drift");
static_assert(offsetof(MapExtensionScript, revive_dialog) == 0x09cu,
              "MapExtensionScript revive-dialog offset drift");
static_assert(offsetof(MapExtensionScript, map_buff_ids) == 0x0acu,
              "MapExtensionScript buff-list offset drift");
static_assert(offsetof(MapExtensionScript,
                       block_stackable_item_exceptions) == 0x0bcu,
              "MapExtensionScript stackable exception offset drift");
static_assert(offsetof(MapExtensionScript, pvp_channel_limit_npc_ids) ==
                  0x0c8u,
              "MapExtensionScript PVP NPC-limit offset drift");
static_assert(offsetof(MapExtensionScript, before_rendering) == 0x0f4u,
              "MapExtensionScript before-rendering offset drift");
static_assert(offsetof(MapExtensionScript, layered_movement) == 0x100u,
              "MapExtensionScript layered-movement offset drift");
static_assert(offsetof(MapExtensionScript, belt_scroll) == 0x10cu,
              "MapExtensionScript belt-scroll offset drift");
static_assert(offsetof(MapExtensionScript, camera_force_move) == 0x12cu,
              "MapExtensionScript camera-force offset drift");
static_assert(offsetof(MapExtensionScript, minimap_process_bar) == 0x15cu,
              "MapExtensionScript process-bar offset drift");
static_assert(offsetof(MapExtensionScript, summon_line) == 0x18cu,
              "MapExtensionScript summon-line offset drift");
static_assert(offsetof(MapExtensionScript, minimap) == 0x1b4u,
              "MapExtensionScript minimap offset drift");
static_assert(offsetof(MapExtensionScript, day_attacked_monsters) == 0x228u,
              "MapExtensionScript day-attacked offset drift");
static_assert(offsetof(MapExtensionScript, town_area_switch_conditions) ==
                  0x210u,
              "MapExtensionScript conditional-town offset drift");
static_assert(offsetof(MapExtensionScript, specific_attacked_monsters) ==
                  0x21cu,
              "MapExtensionScript generic-specific reserve offset drift");
static_assert(offsetof(MapExtensionScript,
                       day_specific_attacked_monsters) == 0x240u,
              "MapExtensionScript day-specific offset drift");
#endif

void BeginMapExtensionImport(STMapScript* owner, const char* filename);
bool CommitMapExtensionImport(STMapScript* owner, const char* filename);
void AbortMapExtensionImport();
int TryImportMapExtensionTag(STMapScript* script,
                             const char* filename,
                             const std::string& tag,
                             bool* handled);

void AppendMapTournamentEnemyDisplayName(STMapScript* owner,
                                         const char* filename,
                                         const std::string& display_name);

#endif  // DNF_OLD_DATA_PVF_MAP_MAP_EXTENSION_SCRIPT_H_
