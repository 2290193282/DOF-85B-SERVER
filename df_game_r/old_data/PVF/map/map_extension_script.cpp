#include "old_data/PVF/map/map_extension_script.h"

#include "old_data/PVF/common/rdar_script.h"
#include "old_data/PVF/common/script_file_list.h"
#include "old_data/PVF/map/datamanager/map_runtime.h"

#include <limits>

extern STScriptFileList g_stMapScriptFileList;

namespace {

struct MapExtensionImportStage {
    MapExtensionImportStage()
        : active(false), owner(0), map_index(-1), filename(), script() {}
    bool active;
    STMapScript* owner;
    int map_index;
    std::string filename;
    MapExtensionScript script;
};

MapExtensionImportStage& ImportStage() {
    static MapExtensionImportStage stage;
    return stage;
}

int ResolveMapIndex(const char* filename) {
    return filename ? g_stMapScriptFileList.FindIndexByFullScan(filename) : -1;
}

bool ReadInt32(int32_t* value) {
    bool success = false;
    const int parsed = ScanInt(&success);
    if (!success || !value) {
        return false;
    }
    *value = static_cast<int32_t>(parsed);
    return true;
}

bool ReadExpectedType(const char* expected) {
    std::string value;
    return expected && ScanType(value, true) == 1 && value == expected;
}

bool ReadString(std::string* value) {
    return value && ScanStr(value) == 1;
}

bool ImportDarkness(MapExtensionScript* extension) {
    if (!extension ||
        !ReadExpectedType("[darkness min]") ||
        !ReadInt32(&extension->darkness.minimum) ||
        !ReadExpectedType("[darkness max]") ||
        !ReadInt32(&extension->darkness.maximum) ||
        !ReadExpectedType("[character darkness]") ||
        !ReadInt32(&extension->darkness.character_darkness) ||
        !ReadExpectedType("[ground brighten width]") ||
        !ReadInt32(&extension->darkness.ground_brighten_width) ||
        !ReadExpectedType("[ground brighten height]") ||
        !ReadInt32(&extension->darkness.ground_brighten_height) ||
        !ReadExpectedType("[character brighten width]") ||
        !ReadInt32(&extension->darkness.character_brighten_width) ||
        !ReadExpectedType("[character brighten height]") ||
        !ReadInt32(&extension->darkness.character_brighten_height) ||
        !ReadExpectedType("[brighten time]") ||
        !ReadInt32(&extension->darkness.brighten_time) ||
        !ReadExpectedType("[/darkness]")) {
        return false;
    }
    extension->has_darkness = true;
    return true;
}

bool ImportConditionalSummonMonsters(MapExtensionScript* extension) {
    if (!extension) {
        return false;
    }
    extension->conditional_summon_monsters.clear();
    while (true) {
        int token_value = 0;
        float token_float = 0.0f;
        std::string token_text;
        const DNFLEX_TOKEN token =
            ScanAll(&token_value, &token_float, &token_text);
        if (token == DNF_TOK_TYPE &&
            token_text == "[/conditional summon monster]") {
            return !extension->conditional_summon_monsters.empty();
        }
        if (token != DNF_TOK_DECIMAL && token != DNF_TOK_HEXADECIMAL) {
            return false;
        }

        MapConditionalSummonMonster record;
        record.monster.monster_id = token_value;
        int32_t value = 0;
        if (!ReadInt32(&value)) return false;
        record.monster.enabled = value != 0;
        if (!ReadInt32(&record.monster.position_x) ||
            !ReadInt32(&record.monster.position_y) ||
            !ReadInt32(&record.monster.position_z) ||
            !ReadInt32(&record.monster.direction) ||
            !ReadInt32(&record.monster.summon_count) ||
            !ReadInt32(&record.monster.respawn_delay)) {
            return false;
        }

        std::string spawn_type;
        std::string rank_type;
        if (ScanStr(&spawn_type) != 1 || spawn_type != "[fixed]" ||
            ScanStr(&rank_type) != 1) {
            return false;
        }
        record.monster.spawn_type = 0;
        if (rank_type == "[normal]") {
            record.monster.rank_type = 0;
        } else if (rank_type == "[boss]") {
            record.monster.rank_type = 3;
        } else {
            return false;
        }
        if (!ReadInt32(&record.condition_values[0]) ||
            !ReadInt32(&record.condition_values[1]) ||
            !ReadInt32(&record.condition_values[2])) {
            return false;
        }
        extension->conditional_summon_monsters.push_back(record);
    }
}

bool ImportScrollAnimations(MapExtensionScript* extension) {
    if (!extension) return false;
    extension->scroll_animations.clear();
    while (true) {
        bool is_type = false;
        std::string filename;
        if (ScanTypeOrStr(is_type, filename, true) != 1) return false;
        if (is_type) {
            return filename == "[/scroll animation]" &&
                   !extension->scroll_animations.empty();
        }
        MapScrollAnimation record;
        record.filename = filename;
        if (!ReadString(&record.layer) ||
            !ReadInt32(&record.values[0]) ||
            !ReadInt32(&record.values[1]) ||
            !ReadInt32(&record.values[2]) ||
            !ReadInt32(&record.values[3])) {
            return false;
        }
        extension->scroll_animations.push_back(record);
    }
}

bool ReadClosedIntegerList(const char* close_tag,
                           std::vector<int32_t>* values) {
    if (!close_tag || !values) return false;
    values->clear();
    while (true) {
        int integer = 0;
        float floating = 0.0f;
        std::string text;
        const DNFLEX_TOKEN token = ScanAll(&integer, &floating, &text);
        if (token == DNF_TOK_DECIMAL || token == DNF_TOK_HEXADECIMAL) {
            values->push_back(static_cast<int32_t>(integer));
            continue;
        }
        return token == DNF_TOK_TYPE && text == close_tag;
    }
}

bool DecodeAttackedMonster(const std::vector<int32_t>& values,
                           std::size_t offset,
                           int* cumulative_weight,
                           STAttackedMonster* monster) {
    if (!cumulative_weight || !monster || offset + 9u > values.size()) {
        return false;
    }
    const int spawn_weight = values[offset + 4u];
    if (values[offset] <= 0 || spawn_weight <= 0 ||
        *cumulative_weight >
            std::numeric_limits<int>::max() - spawn_weight) {
        return false;
    }
    *cumulative_weight += spawn_weight;
    monster->monster_id = values[offset];
    monster->position_x = values[offset + 1u];
    monster->position_y = values[offset + 2u];
    monster->position_z = values[offset + 3u];
    monster->cumulative_spawn_weight = *cumulative_weight;
    monster->dungeon_index = values[offset + 5u];
    monster->dungeon_route = values[offset + 6u];
    monster->reserved_value_8 = values[offset + 7u];
    monster->reserved_value_9 = values[offset + 8u];
    return true;
}

bool ImportDayAttackedMonsters(MapExtensionScript* extension) {
    if (!extension) return false;
    std::vector<int32_t> values;
    if (!ReadClosedIntegerList("[/day attacked monster info]", &values) ||
        values.size() < 10u || (values.size() - 1u) % 9u != 0u) {
        return false;
    }
    const int weekday = values[0];
    if (weekday < 0 || weekday > 6 ||
        extension->day_attacked_monsters.find(weekday) !=
            extension->day_attacked_monsters.end()) {
        return false;
    }

    STDayAttackedMonsterInfo day_info;
    day_info.weekday = weekday;
    int cumulative_weight = 0;
    for (std::size_t offset = 1u; offset < values.size(); offset += 9u) {
        STAttackedMonster monster;
        if (!DecodeAttackedMonster(
                values, offset, &cumulative_weight, &monster)) {
            return false;
        }
        day_info.monsters.push_back(monster);
    }
    return extension->day_attacked_monsters.insert(
        std::make_pair(weekday, day_info)).second;
}

bool ImportDaySpecificAttackedMonsters(MapExtensionScript* extension) {
    if (!extension) return false;
    std::vector<int32_t> values;
    if (!ReadClosedIntegerList(
            "[/day specific attacked monster info]", &values) ||
        values.size() < 14u || (values.size() - 1u) % 13u != 0u) {
        return false;
    }
    const int weekday = values[0];
    if (weekday < 0 || weekday > 6 ||
        extension->day_specific_attacked_monsters.find(weekday) !=
            extension->day_specific_attacked_monsters.end()) {
        return false;
    }

    STDaySpecificAttackedMonsterInfo day_info;
    day_info.weekday = weekday;
    std::map<int32_t, int> cumulative_weight_by_group;
    for (std::size_t offset = 1u; offset < values.size(); offset += 13u) {
        STSpecificAttackedMonster specific;
        specific.specific_group_index = values[offset];
        if (specific.specific_group_index <= 0) {
            return false;
        }
        for (int parameter = 0; parameter < 3; ++parameter) {
            specific.specific_parameters[parameter] =
                values[offset + 1u + static_cast<std::size_t>(parameter)];
        }
        int& cumulative_weight =
            cumulative_weight_by_group[specific.specific_group_index];
        if (!DecodeAttackedMonster(
                values, offset + 4u, &cumulative_weight,
                &specific.monster)) {
            return false;
        }
        day_info.monsters.push_back(specific);
    }
    return extension->day_specific_attacked_monsters.insert(
        std::make_pair(weekday, day_info)).second;
}


bool ImportSpecificAttackedMonsters(MapExtensionScript* extension) {
    if (!extension || !extension->specific_attacked_monsters.empty()) {
        return false;
    }
    const std::size_t width = MapSpecificAttackedMonsterRecord::FIELD_COUNT;
    const std::size_t maximum_values =
        static_cast<std::size_t>(kMaxMapSpecificAttackedMonsterRecords) * width;
    std::vector<int32_t> values;
    for (;;) {
        int integer = 0;
        float floating = 0.0f;
        std::string text;
        const DNFLEX_TOKEN token = ScanAll(&integer, &floating, &text);
        if (token == DNF_TOK_TYPE) {
            if (text != "[/specific attacked monster info]" ||
                values.empty() || values.size() % width != 0u) {
                return false;
            }
            break;
        }
        if ((token != DNF_TOK_DECIMAL && token != DNF_TOK_HEXADECIMAL) ||
            values.size() >= maximum_values) {
            return false;
        }
        values.push_back(static_cast<int32_t>(integer));
    }

    std::vector<MapSpecificAttackedMonsterRecord> records;
    std::map<int32_t, int32_t> cumulative_weight_by_group;
    for (std::size_t offset = 0u; offset < values.size(); offset += width) {
        // The existing day-specific13-field layout identifies the group,
        // actor and spawn-weight positions. The other ordered values remain
        // opaque metadata; this importer does not activate either pool.
        const int32_t group = values[offset];
        const int32_t actor = values[offset + 4u];
        const int32_t weight = values[offset + 8u];
        if (group <= 0 || actor <= 0 || weight <= 0) {
            return false;
        }
        int32_t& cumulative = cumulative_weight_by_group[group];
        if (cumulative > std::numeric_limits<int32_t>::max() - weight) {
            return false;
        }
        cumulative += weight;
        MapSpecificAttackedMonsterRecord record;
        for (std::size_t field = 0u; field < width; ++field) {
            record.fields[field] = values[offset + field];
        }
        records.push_back(record);
    }
    // Publish only after exact closure, complete shape and every group have
    // passed validation. The containing MAP stage still commits only at EOF.
    extension->specific_attacked_monsters.swap(records);
    return true;
}


bool ImportSwitchTownAreaCondition(MapExtensionScript* extension) {
    std::string condition;
    MapTownAreaSwitchCondition record;
    if (!extension || !ReadString(&condition) ||
        condition != "integrate channel" ||
        !ReadInt32(&record.source_index) ||
        !ReadInt32(&record.replacement_index) ||
        record.source_index <= 0 || record.replacement_index <= 0 ||
        record.source_index == record.replacement_index ||
        !ReadExpectedType("[/switch town area in condition]")) {
        return false;
    }
    record.kind = MapTownAreaSwitchConditionKind::INTEGRATED_CHANNEL;
    extension->town_area_switch_conditions.push_back(record);
    return true;
}

bool ImportBlockStackableItems(MapExtensionScript* extension) {
    if (!extension) return false;
    extension->block_stackable_items = true;
    extension->block_stackable_item_exceptions.clear();
    int integer = 0;
    float floating = 0.0f;
    std::string text;
    const DNFLEX_TOKEN token = ScanAll(&integer, &floating, &text);
    if (token != DNF_TOK_TYPE) return false;
    if (text == "[/block use stackable item]") return true;
    if (text != "[exceptions]" ||
        !ReadClosedIntegerList("[/exceptions]",
                               &extension->block_stackable_item_exceptions)) {
        return false;
    }
    return ReadExpectedType("[/block use stackable item]");
}

bool ReadBoolean(bool* value) {
    std::string text;
    if (!value || ScanStr(&text) != 1 ||
        (text != "true" && text != "false")) {
        return false;
    }
    *value = text == "true";
    return true;
}

bool ImportIgaAnimations(MapExtensionScript* extension) {
    if (!extension) return false;
    while (true) {
        bool is_type = false;
        std::string filename;
        if (ScanTypeOrStr(is_type, filename, true) != 1) return false;
        if (is_type) {
            return filename == "[IGA animation]" ||
                   filename == "[/IGA animation]";
        }
        MapMotionAnimation record;
        record.filename = filename;
        if (!ReadString(&record.layer) ||
            !ReadInt32(&record.start_x) ||
            !ReadInt32(&record.start_y) ||
            !ReadInt32(&record.position_z)) {
            return false;
        }
        extension->iga_animations.push_back(record);
    }
}

bool ImportMapOverMoveAnimation(MapExtensionScript* extension) {
    if (!extension || !ReadExpectedType("[ani]")) return false;
    MapMotionAnimation record;
    if (!ReadString(&record.filename) ||
        !ReadString(&record.layer) ||
        !ReadExpectedType("[start pos]") ||
        !ReadInt32(&record.start_x) ||
        !ReadInt32(&record.start_y) ||
        !ReadExpectedType("[end pos]") ||
        !ReadInt32(&record.end_x) ||
        !ReadInt32(&record.end_y) ||
        !ReadExpectedType("[move duration time]") ||
        !ReadInt32(&record.duration) ||
        !ReadExpectedType("[/map over move ani]")) {
        return false;
    }
    extension->map_over_move_animations.push_back(record);
    return true;
}

bool ImportBeforeRendering(MapExtensionScript* extension) {
    if (!extension) return false;
    MapBeforeRenderingInfo record;
    bool have_map_index = false;
    bool have_delay = false;
    while (true) {
        std::string field;
        if (ScanType(field, true) != 1) return false;
        if (field == "[/before rendering info]") {
            if (!have_map_index || !have_delay) return false;
            extension->before_rendering.push_back(record);
            return true;
        }
        if (field == "[map index]") {
            if (!ReadInt32(&record.map_index)) return false;
            have_map_index = true;
        } else if (field == "[monster lock]") {
            bool value = false;
            if (!ReadBoolean(&value)) return false;
            record.monster_locks.push_back(value ? 1 : 0);
        } else if (field == "[change delay]") {
            if (!ReadInt32(&record.change_delay)) return false;
            have_delay = true;
        } else if (field == "[draw orignal map]") {
            if (!ReadBoolean(&record.draw_original_map)) return false;
            record.has_draw_original_map = true;
        } else if (field == "[flash count]") {
            if (!ReadInt32(&record.flash_count)) return false;
            record.has_flash_count = true;
        } else if (field == "[hide monster]") {
            if (!ReadBoolean(&record.hide_monster)) return false;
            record.has_hide_monster = true;
        } else if (field == "[flash rgba]") {
            if (!ReadInt32(&record.flash_rgba[0]) ||
                !ReadInt32(&record.flash_rgba[1]) ||
                !ReadInt32(&record.flash_rgba[2]) ||
                !ReadInt32(&record.flash_rgba[3])) return false;
            record.has_flash_rgba = true;
        } else {
            return false;
        }
    }
}

bool ImportLayeredMovement(MapExtensionScript* extension) {
    if (!extension) return false;
    while (true) {
        std::string field;
        if (ScanType(field, true) != 1) return false;
        if (field == "[/move layered map]") return true;
        if (field == "[zpos under]") {
            extension->layered_movement.has_z_position_under = true;
            if (!ReadInt32(&extension->layered_movement.z_position_under))
                return false;
        } else if (field == "[all dead case passable]") {
            extension->layered_movement.all_dead_case_passable = true;
        } else if (field == "[is revival]") {
            extension->layered_movement.revival = true;
        } else if (field == "[is moive end]") {
            extension->layered_movement.movie_end = true;
        } else if (field == "[revival map]") {
            extension->layered_movement.revival_map = true;
        } else {
            return false;
        }
    }
}

bool ImportBeltScroll(MapExtensionScript* extension) {
    if (!extension) return false;
    MapBeltScrollInfo& belt = extension->belt_scroll;
    belt = MapBeltScrollInfo();
    belt.present = true;
    while (true) {
        std::string field;
        if (ScanType(field, true) != 1) return false;
        if (field == "[/belt scroll map]") return true;
        if (field == "[scroll direction]" ||
            field == "[collision direction]") {
            belt.direction_kind = field;
            if (!ReadInt32(&belt.direction)) return false;
        } else if (field == "[fix tile collision to screen]") {
            if (!ReadInt32(&belt.fix_tile_collision_to_screen)) return false;
        } else if (field == "[scroll end map size]") {
            if (!ReadInt32(&belt.scroll_end_map_size)) return false;
        } else if (field == "[scroll animation bottom]" ||
                   field == "[scroll animation close back]" ||
                   field == "[scroll animation middle back]" ||
                   field == "[scroll animation contact]" ||
                   field == "[scroll animation distant back]") {
            MapBeltScrollAnimation animation;
            animation.kind = field;
            if (!ReadString(&animation.filename) ||
                !ReadInt32(&animation.values[0]) ||
                !ReadInt32(&animation.values[1]) ||
                !ReadInt32(&animation.values[2]) ||
                !ReadInt32(&animation.values[3])) return false;
            belt.animations.push_back(animation);
        } else {
            return false;
        }
    }
}

bool ImportCameraForceMove(MapExtensionScript* extension) {
    if (!extension) return false;
    MapCameraForceMoveInfo& camera = extension->camera_force_move;
    camera = MapCameraForceMoveInfo();
    camera.present = true;
    if (!ReadExpectedType("[start time]") ||
        !ReadInt32(&camera.start_time) ||
        !ReadExpectedType("[start pos]") ||
        !ReadInt32(&camera.start_position[0]) ||
        !ReadInt32(&camera.start_position[1]) ||
        !ReadInt32(&camera.start_position[2]) ||
        !ReadExpectedType("[end pos]") ||
        !ReadInt32(&camera.end_position[0]) ||
        !ReadInt32(&camera.end_position[1]) ||
        !ReadInt32(&camera.end_position[2]) ||
        !ReadExpectedType("[move speed]") ||
        !ReadInt32(&camera.move_speed) ||
        !ReadExpectedType("[move acceleration]") ||
        !ReadInt32(&camera.move_acceleration) ||
        !ReadExpectedType("[move speed limit]") ||
        !ReadInt32(&camera.move_speed_limit) ||
        !ReadExpectedType("[character lock in camera focus]")) return false;
    camera.character_lock_in_camera_focus = true;
    if (!ReadExpectedType("[camera pos fix when move end]") ||
        !ReadExpectedType("[/camera force move]")) return false;
    camera.camera_position_fix_when_move_end = true;
    return true;
}

bool ImportMinimapProcessBar(MapExtensionScript* extension) {
    if (!extension) return false;
    MapMinimapProcessBarInfo bar;
    bar.present = true;
    // The compiled DNF12 PVF owns both mode selectors as TYPE tokens.  Do not
    // use ScanStr here: it skips [width]/[height] and leaves the lexer at the
    // following field, making an otherwise valid block fail closed.
    if (!ReadExpectedType("[mode]") || ScanType(bar.mode, true) != 1 ||
        (bar.mode != "[width]" && bar.mode != "[height]") ||
        !ReadExpectedType("[bg image]") ||
        !ReadString(&bar.background_image) ||
        !ReadInt32(&bar.background_image_index) ||
        !ReadExpectedType("[icon image]") ||
        !ReadString(&bar.icon_image) ||
        !ReadInt32(&bar.icon_image_index) ||
        !ReadExpectedType("[start pos]") ||
        !ReadInt32(&bar.start_position[0]) ||
        !ReadInt32(&bar.start_position[1]) ||
        !ReadExpectedType("[end pos]") ||
        !ReadInt32(&bar.end_position[0]) ||
        !ReadInt32(&bar.end_position[1]) ||
        !ReadExpectedType("[draw pos]") ||
        !ReadInt32(&bar.draw_position[0]) ||
        !ReadInt32(&bar.draw_position[1]) ||
        !ReadExpectedType("[/minimap process bar]")) return false;
    extension->minimap_process_bar = bar;
    return true;
}

bool ImportSummonRecord(MapSummonLineRecord* record) {
    if (!record || !ReadExpectedType("[summon key]") ||
        !ReadInt32(&record->summon_key) ||
        !ReadExpectedType("[position]") ||
        !ReadInt32(&record->position[0]) ||
        !ReadInt32(&record->position[1]) ||
        !ReadInt32(&record->position[2]) ||
        !ReadInt32(&record->position[3]) ||
        !ReadExpectedType("[type]") ||
        !ReadString(&record->type)) return false;
    if (record->type == "monster") {
        if (!ReadInt32(&record->monster_values[0]) ||
            !ReadInt32(&record->monster_values[1]) ||
            !ReadInt32(&record->monster_values[2]) ||
            !ReadInt32(&record->monster_values[3]) ||
            !ReadString(&record->monster_spawn_type) ||
            record->monster_spawn_type != "[fixed]" ||
            !ReadString(&record->monster_rank_type) ||
            (record->monster_rank_type != "[normal]" &&
             record->monster_rank_type != "[boss]")) return false;
    } else if (record->type != "gold") {
        return false;
    }
    if (!ReadExpectedType("[itemcount]") ||
        !ReadInt32(&record->item_count) ||
        !ReadExpectedType("[index]") ||
        !ReadInt32(&record->index) ||
        !ReadExpectedType("[life time]") ||
        !ReadInt32(&record->life_time) ||
        !ReadExpectedType("[info]") ||
        !ReadExpectedType("[distance]") ||
        !ReadInt32(&record->distance[0]) ||
        !ReadInt32(&record->distance[1]) ||
        !ReadInt32(&record->distance[2]) ||
        !ReadExpectedType("[/info]") ||
        !ReadExpectedType("[/summon]")) return false;
    return true;
}

bool ImportSummonLine(MapExtensionScript* extension) {
    if (!extension) return false;
    MapSummonLineInfo& line = extension->summon_line;
    line = MapSummonLineInfo();
    line.present = true;
    while (true) {
        std::string field;
        if (ScanType(field, true) != 1) return false;
        if (field == "[/summon line]") return !line.summons.empty();
        if (field == "[gold count]") {
            line.has_gold_limits = true;
            if (!ReadInt32(&line.gold_count)) return false;
        } else if (field == "[max gold at once]") {
            if (!ReadInt32(&line.max_gold_at_once)) return false;
        } else if (field == "[max gold in dungeon]") {
            if (!ReadInt32(&line.max_gold_in_dungeon)) return false;
        } else if (field == "[use phase]") {
            while (true) {
                std::string phase_tag;
                if (ScanType(phase_tag, true) != 1) return false;
                if (phase_tag == "[/use phase]") break;
                if (phase_tag != "[phase]") return false;
                int32_t first = 0;
                int32_t second = 0;
                if (!ReadInt32(&first) || !ReadInt32(&second)) return false;
                line.phases.push_back(std::make_pair(first, second));
            }
        } else if (field == "[summon]") {
            MapSummonLineRecord record;
            if (!ImportSummonRecord(&record)) return false;
            line.summons.push_back(record);
        } else {
            return false;
        }
    }
}

}  // namespace

MapDarknessScript::MapDarknessScript()
    : minimum(0),
      maximum(0),
      character_darkness(0),
      ground_brighten_width(0),
      ground_brighten_height(0),
      character_brighten_width(0),
      character_brighten_height(0),
      brighten_time(0) {}

MapConditionalSummonMonster::MapConditionalSummonMonster()
    : monster() {
    condition_values[0] = 0;
    condition_values[1] = 0;
    condition_values[2] = 0;
}

MapScrollAnimation::MapScrollAnimation() : filename(), layer() {
    values[0] = 0;
    values[1] = 0;
    values[2] = 0;
    values[3] = 0;
}

MapMinimapMetadata::MapMinimapMetadata()
    : has_background(false),
      background_image(),
      background_index(0),
      has_upper_frame(false),
      upper_frame_image(),
      upper_frame_index(0),
      has_foreground_alpha(false),
      foreground_alpha(0),
      has_pattern(false),
      pattern_image(),
      has_title(false),
      title(),
      has_sub_title(false),
      sub_title(),
      has_user_position(false),
      user_position_x(0),
      user_position_y(0),
      has_force_draw_pattern(false),
      force_draw_pattern(0),
      has_alternative_image(false),
      alternative_image(),
      has_land_type(false),
      land_type() {}

MapMotionAnimation::MapMotionAnimation()
    : filename(),
      layer(),
      start_x(0),
      start_y(0),
      end_x(0),
      end_y(0),
      position_z(0),
      duration(0) {}

MapBeforeRenderingInfo::MapBeforeRenderingInfo()
    : map_index(0),
      monster_locks(),
      change_delay(0),
      has_draw_original_map(false),
      draw_original_map(false),
      has_flash_count(false),
      flash_count(0),
      has_hide_monster(false),
      hide_monster(false),
      has_flash_rgba(false) {
    flash_rgba[0] = 0;
    flash_rgba[1] = 0;
    flash_rgba[2] = 0;
    flash_rgba[3] = 0;
}

MapLayerMovementInfo::MapLayerMovementInfo()
    : has_z_position_under(false),
      z_position_under(0),
      all_dead_case_passable(false),
      revival(false),
      movie_end(false),
      revival_map(false) {}

MapBeltScrollAnimation::MapBeltScrollAnimation()
    : kind(), filename() {
    values[0] = values[1] = values[2] = values[3] = 0;
}

MapBeltScrollInfo::MapBeltScrollInfo()
    : present(false),
      direction_kind(),
      direction(0),
      fix_tile_collision_to_screen(0),
      scroll_end_map_size(0),
      animations() {}

MapCameraForceMoveInfo::MapCameraForceMoveInfo()
    : present(false),
      start_time(0),
      move_speed(0),
      move_acceleration(0),
      move_speed_limit(0),
      character_lock_in_camera_focus(false),
      camera_position_fix_when_move_end(false) {
    start_position[0] = start_position[1] = start_position[2] = 0;
    end_position[0] = end_position[1] = end_position[2] = 0;
}

MapMinimapProcessBarInfo::MapMinimapProcessBarInfo()
    : present(false),
      mode(),
      background_image(),
      background_image_index(-1),
      icon_image(),
      icon_image_index(-1) {
    start_position[0] = start_position[1] = 0;
    end_position[0] = end_position[1] = 0;
    draw_position[0] = draw_position[1] = 0;
}

MapSummonLineRecord::MapSummonLineRecord()
    : summon_key(0),
      type(),
      monster_spawn_type(),
      monster_rank_type(),
      item_count(0),
      index(0),
      life_time(0) {
    position[0] = position[1] = position[2] = position[3] = 0;
    monster_values[0] = monster_values[1] = 0;
    monster_values[2] = monster_values[3] = 0;
    distance[0] = distance[1] = distance[2] = 0;
}

MapSummonLineInfo::MapSummonLineInfo()
    : present(false),
      has_gold_limits(false),
      gold_count(0),
      max_gold_at_once(0),
      max_gold_in_dungeon(0),
      phases(),
      summons() {}

MapExtensionScript::MapExtensionScript()
    : has_darkness(false),
      darkness(),
      conditional_summon_monsters(),
      scroll_animations(),
      has_additional_gravity(false),
      additional_gravity(0),
      has_jump_power_rate(false),
      jump_power_rate(0),
      disable_character_escape_stuck(false),
      disable_item_escape_stuck(false),
      disable_rebirth(false),
      cannot_use_coin(false),
      no_revival_timer_limit(false),
      ignore_diehard(false),
      arcade_camera_mode(false),
      center_fixed_camera(false),
      draw_monster_count(false),
      has_boss_clear_bonus_rate(false),
      boss_clear_bonus_rate(0),
      has_item_escape_stuck_position_option(false),
      item_escape_stuck_position_option(0),
      has_time_training(false),
      time_training(0),
      has_preserve_player_corpse(false),
      preserve_player_corpse(0),
      has_use_skill_change(false),
      use_skill_change(0),
      has_use_fatigue(false),
      use_fatigue(0),
      has_use_endurance(false),
      use_endurance(0),
      has_use_give_up_penalty(false),
      use_give_up_penalty(0),
      has_revive_dialog(false),
      revive_npc_id(0),
      revive_dialog(),
      tournament_enemy_display_names(),
      map_buff_ids(),
      block_stackable_items(false),
      block_stackable_item_exceptions(),
      pvp_channel_limit_npc_ids(),
      pathgate_disabled(false),
      has_background_correction(false),
      background_correction(0),
      iga_animations(),
      map_over_move_animations(),
      before_rendering(),
      layered_movement(),
      belt_scroll(),
      camera_force_move(),
      minimap_process_bar(),
      summon_line(),
      minimap(),
      town_area_switch_conditions(),
      specific_attacked_monsters(),
      day_attacked_monsters(),
      day_specific_attacked_monsters() {}

MapExtensionScript::MapExtensionScript(const MapExtensionScript& rhs) =
    default;

MapExtensionScript::~MapExtensionScript() = default;

MapExtensionScript& MapExtensionScript::operator=(
    const MapExtensionScript& rhs) = default;

void MapExtensionScript::Clear() {
    *this = MapExtensionScript();
}

void BeginMapExtensionImport(STMapScript* owner, const char* filename) {
    const int map_index = ResolveMapIndex(filename);
    MapExtensionImportStage& stage = ImportStage();
    stage.active = owner != 0 && filename != 0 && filename[0] != 0;
    stage.owner = stage.active ? owner : 0;
    stage.map_index = map_index;
    stage.filename = stage.active ? filename : "";
    stage.script.Clear();
}

bool CommitMapExtensionImport(STMapScript* owner, const char* filename) {
    MapExtensionImportStage& stage = ImportStage();
    const int map_index = ResolveMapIndex(filename);
    if (!stage.active || !owner || !filename || stage.owner != owner ||
        stage.filename != filename || stage.map_index != map_index ||
        owner->map_index != map_index) {
        return false;
    }
    // Atomic publication: no extension field becomes visible on STMapScript
    // until the physical EOF and map-index checks have both succeeded.
    owner->extension = stage.script;
    stage.active = false;
    stage.owner = 0;
    stage.map_index = -1;
    stage.filename.clear();
    stage.script.Clear();
    return true;
}

void AbortMapExtensionImport() {
    MapExtensionImportStage& stage = ImportStage();
    stage.active = false;
    stage.owner = 0;
    stage.map_index = -1;
    stage.filename.clear();
    stage.script.Clear();
}

int TryImportMapExtensionTag(STMapScript* script,
                             const char* filename,
                             const std::string& tag,
                             bool* handled) {
    if (!handled) {
        return 0;
    }
    *handled = false;
    const int map_index = ResolveMapIndex(filename);
    MapExtensionImportStage& stage = ImportStage();
    if (!script || !filename || !stage.active || stage.owner != script ||
        stage.filename != filename || stage.map_index != map_index) {
        return 0;
    }
    MapExtensionScript& extension = stage.script;
    if (tag == "[specific attacked monster info]") {
        *handled = true;
        return ImportSpecificAttackedMonsters(&extension) ? 1 : 0;
    }
    if (tag == "[day attacked monster info]") {
        *handled = true;
        return ImportDayAttackedMonsters(&extension) ? 1 : 0;
    }
    if (tag == "[day specific attacked monster info]") {
        *handled = true;
        return ImportDaySpecificAttackedMonsters(&extension) ? 1 : 0;
    }
    if (tag == "[switch town area in condition]") {
        *handled = true;
        return ImportSwitchTownAreaCondition(&extension) ? 1 : 0;
    }
    if (tag == "[darkness]") {
        *handled = true;
        return ImportDarkness(&extension) ? 1 : 0;
    }
    if (tag == "[conditional summon monster]") {
        *handled = true;
        return ImportConditionalSummonMonsters(&extension) ? 1 : 0;
    }
    if (tag == "[scroll animation]") {
        *handled = true;
        return ImportScrollAnimations(&extension) ? 1 : 0;
    }
    if (tag == "[add gravity]") {
        *handled = true;
        extension.has_additional_gravity = true;
        return ReadInt32(&extension.additional_gravity) ? 1 : 0;
    }
    if (tag == "[jump power rate]") {
        *handled = true;
        extension.has_jump_power_rate = true;
        return ReadInt32(&extension.jump_power_rate) ? 1 : 0;
    }
    if (tag == "[disable character escape stuck]") {
        *handled = true;
        extension.disable_character_escape_stuck = true;
        return 1;
    }
    if (tag == "[disable item escape stuck]") {
        *handled = true;
        extension.disable_item_escape_stuck = true;
        return 1;
    }
    if (tag == "[disable rebirth]") {
        *handled = true;
        extension.disable_rebirth = true;
        return 1;
    }
    if (tag == "[cannot use coin map]") {
        *handled = true;
        extension.cannot_use_coin = true;
        return 1;
    }
    if (tag == "[no revival timer limit]") {
        *handled = true;
        extension.no_revival_timer_limit = true;
        return 1;
    }
    if (tag == "[ignore diehard]") {
        *handled = true;
        extension.ignore_diehard = true;
        return 1;
    }
    if (tag == "[arcade camera mode]") {
        *handled = true;
        extension.arcade_camera_mode = true;
        return 1;
    }
    if (tag == "[center fixed camera]") {
        *handled = true;
        extension.center_fixed_camera = true;
        return 1;
    }
    if (tag == "[draw monster count]") {
        *handled = true;
        extension.draw_monster_count = true;
        return 1;
    }
    if (tag == "[boss clear bonus rate]") {
        *handled = true;
        extension.has_boss_clear_bonus_rate = true;
        return ReadInt32(&extension.boss_clear_bonus_rate) ? 1 : 0;
    }
    if (tag == "[item escape stuck pos option]") {
        *handled = true;
        if (!ReadExpectedType("[my character pos]")) return 0;
        extension.has_item_escape_stuck_position_option = true;
        extension.item_escape_stuck_position_option = 1;
        return 1;
    }
    if (tag == "[time training]") {
        *handled = true;
        extension.has_time_training = true;
        return ReadInt32(&extension.time_training) ? 1 : 0;
    }
    if (tag == "[preserve player corpse]") {
        *handled = true;
        extension.has_preserve_player_corpse = true;
        return ReadInt32(&extension.preserve_player_corpse) ? 1 : 0;
    }
    if (tag == "[background minimap]") {
        *handled = true;
        extension.minimap.has_background = true;
        return ReadString(&extension.minimap.background_image) &&
                       ReadInt32(&extension.minimap.background_index)
                   ? 1 : 0;
    }
    if (tag == "[upper minimap frame]") {
        *handled = true;
        extension.minimap.has_upper_frame = true;
        return ReadString(&extension.minimap.upper_frame_image) &&
                       ReadInt32(&extension.minimap.upper_frame_index)
                   ? 1 : 0;
    }
    if (tag == "[foreground pattern alpha]") {
        *handled = true;
        extension.minimap.has_foreground_alpha = true;
        return ReadInt32(&extension.minimap.foreground_alpha) ? 1 : 0;
    }
    if (tag == "[custom minimap pattern]") {
        *handled = true;
        extension.minimap.has_pattern = true;
        return ReadString(&extension.minimap.pattern_image) ? 1 : 0;
    }
    if (tag == "[title name]") {
        *handled = true;
        extension.minimap.has_title = true;
        return ReadString(&extension.minimap.title) ? 1 : 0;
    }
    if (tag == "[sub title name]") {
        *handled = true;
        extension.minimap.has_sub_title = true;
        return ReadString(&extension.minimap.sub_title) ? 1 : 0;
    }
    if (tag == "[custom minimap user pos]") {
        *handled = true;
        extension.minimap.has_user_position = true;
        return ReadInt32(&extension.minimap.user_position_x) &&
                       ReadInt32(&extension.minimap.user_position_y)
                   ? 1 : 0;
    }
    if (tag == "[force draw pattern]") {
        *handled = true;
        extension.minimap.has_force_draw_pattern = true;
        return ReadInt32(&extension.minimap.force_draw_pattern) ? 1 : 0;
    }
    if (tag == "[alternative minimap image]") {
        *handled = true;
        extension.minimap.has_alternative_image = true;
        return ReadString(&extension.minimap.alternative_image) ? 1 : 0;
    }
    if (tag == "[land type]") {
        *handled = true;
        extension.minimap.has_land_type = true;
        return ReadString(&extension.minimap.land_type) ? 1 : 0;
    }
    if (tag == "[buff]") {
        *handled = true;
        return ReadClosedIntegerList("[/buff]", &extension.map_buff_ids)
                   ? 1 : 0;
    }
    if (tag == "[block use stackable item]") {
        *handled = true;
        return ImportBlockStackableItems(&extension) ? 1 : 0;
    }
    if (tag == "[pvp channel limit npc]") {
        *handled = true;
        int32_t npc_id = 0;
        if (!ReadInt32(&npc_id) ||
            !ReadExpectedType("[/pvp channel limit npc]")) {
            return 0;
        }
        extension.pvp_channel_limit_npc_ids.push_back(npc_id);
        return 1;
    }
    if (tag == "[pathgate info]") {
        *handled = true;
        if (!ReadExpectedType("[disable]") ||
            !ReadExpectedType("[/pathgate info]")) {
            return 0;
        }
        extension.pathgate_disabled = true;
        return 1;
    }
    if (tag == "[background correction]") {
        *handled = true;
        extension.has_background_correction = true;
        return ReadInt32(&extension.background_correction) ? 1 : 0;
    }
    if (tag == "[IGA animation]") {
        *handled = true;
        return ImportIgaAnimations(&extension) ? 1 : 0;
    }
    if (tag == "[map over move ani]") {
        *handled = true;
        return ImportMapOverMoveAnimation(&extension) ? 1 : 0;
    }
    if (tag == "[before rendering info]") {
        *handled = true;
        return ImportBeforeRendering(&extension) ? 1 : 0;
    }
    if (tag == "[move layered map]") {
        *handled = true;
        return ImportLayeredMovement(&extension) ? 1 : 0;
    }
    if (tag == "[belt scroll map]") {
        *handled = true;
        return ImportBeltScroll(&extension) ? 1 : 0;
    }
    if (tag == "[camera force move]") {
        *handled = true;
        return ImportCameraForceMove(&extension) ? 1 : 0;
    }
    if (tag == "[minimap process bar]") {
        *handled = true;
        return ImportMinimapProcessBar(&extension) ? 1 : 0;
    }
    if (tag == "[summon line]") {
        *handled = true;
        return ImportSummonLine(&extension) ? 1 : 0;
    }
    if (tag == "[Use SkillChange]" || tag == "[Use Fatigue]" ||
        tag == "[Use Endurance]" || tag == "[Use GiveUpPenalty]") {
        *handled = true;
        int32_t value = 0;
        if (!ReadInt32(&value) || (value != 0 && value != 1)) return 0;
        if (tag == "[Use SkillChange]") {
            extension.has_use_skill_change = true;
            extension.use_skill_change = value;
        } else if (tag == "[Use Fatigue]") {
            extension.has_use_fatigue = true;
            extension.use_fatigue = value;
        } else if (tag == "[Use Endurance]") {
            extension.has_use_endurance = true;
            extension.use_endurance = value;
        } else {
            extension.has_use_give_up_penalty = true;
            extension.use_give_up_penalty = value;
        }
        return 1;
    }
    if (tag == "[revive with dlg]") {
        *handled = true;
        if (!ReadInt32(&extension.revive_npc_id) ||
            extension.revive_npc_id <= 0 ||
            !ReadString(&extension.revive_dialog) ||
            extension.revive_dialog.empty()) return 0;
        extension.has_revive_dialog = true;
        return 1;
    }
    return 1;
}

void AppendMapTournamentEnemyDisplayName(STMapScript* owner,
                                         const char* filename,
                                         const std::string& display_name) {
    const int map_index = ResolveMapIndex(filename);
    MapExtensionImportStage& stage = ImportStage();
    if (owner && filename && stage.active && stage.owner == owner &&
        stage.filename == filename && stage.map_index == map_index &&
        !display_name.empty()) {
        stage.script.tournament_enemy_display_names.push_back(display_name);
    }
}
