#include "old_data/PVF/dungeon/linked_dungeon_script.h"

#include "old_data/PVF/common/rdar_script.h"
#include "old_data/PVF/map/datamanager/map_runtime.h"

#include <limits>
#include <string>
#include <vector>

namespace {

enum LinkedSection {
    LINKED_SECTION_NONE,
    LINKED_SECTION_NEXT,
    LINKED_SECTION_PREVIOUS,
    LINKED_SECTION_ON_CLEAR_PASSIVE_OBJECT,
};

bool IsIntegerToken(DNFLEX_TOKEN token) {
    return token == DNF_TOK_DECIMAL || token == DNF_TOK_HEXADECIMAL;
}

bool FinishLinkedSection(
    LinkedSection section,
    int pending_count,
    const std::vector<LinkedDungeonNextEntry>& next_entries,
    const std::vector<int32_t>& previous_dungeon_ids) {
    if (section == LINKED_SECTION_NEXT) {
        return pending_count == 0 && !next_entries.empty();
    }
    if (section == LINKED_SECTION_PREVIOUS) {
        return !previous_dungeon_ids.empty();
    }
    return pending_count == 0;
}

int ImportLinkedDungeonBlock(STDungeonScript* script) {
    std::vector<LinkedDungeonNextEntry> next_entries;
    std::vector<int32_t> previous_dungeon_ids;
    int64_t second_value_total = 0;
    bool passive_object_seen = false;
    int32_t passive_object_id = 0;
    int32_t passive_object_position_x = 0;
    int32_t passive_object_position_y = 0;

    LinkedSection section = LINKED_SECTION_NONE;
    int32_t pending_values[3] = {0, 0, 0};
    int pending_count = 0;

    for (;;) {
        int int_value = 0;
        float float_value = 0.0f;
        std::string text;
        const DNFLEX_TOKEN token = ScanAll(&int_value, &float_value, &text);
        if (token == DNF_TOK_EOF || token == DNF_TOK_ERROR) {
            return -1;
        }

        if (token == DNF_TOK_TYPE || token == DNF_TOK_CUSTOM_DATA) {
            if (text == "[/linked dungeon]") {
                if (section != LINKED_SECTION_NONE || pending_count != 0) {
                    return -1;
                }
                if (second_value_total < std::numeric_limits<int32_t>::min() ||
                    second_value_total > std::numeric_limits<int32_t>::max()) {
                    return -1;
                }
                script->linked_next_second_value_total =
                    static_cast<int32_t>(second_value_total);
                script->linked_next_entries.swap(next_entries);
                script->linked_previous_dungeon_ids.swap(previous_dungeon_ids);
                script->on_clear_add_passive_object_enabled =
                    passive_object_seen ? 1 : 0;
                script->on_clear_add_passive_object_values[0] =
                    passive_object_id;
                script->on_clear_add_passive_object_values[1] =
                    passive_object_position_x;
                script->on_clear_add_passive_object_values[2] =
                    passive_object_position_y;
                return 1;
            }
            if (text == "[next]") {
                if (section != LINKED_SECTION_NONE) {
                    return -1;
                }
                section = LINKED_SECTION_NEXT;
            } else if (text == "[prev]") {
                if (section != LINKED_SECTION_NONE) {
                    return -1;
                }
                section = LINKED_SECTION_PREVIOUS;
            } else if (text == "[on clear add passive object]") {
                // CLIENT_EA: outer [linked dungeon] tag id 0xD35/case 3381
                // dispatches to 0x021378EB.  Its inner handler at
                // 0x02137942..0x02137A02 reads exactly object_id/X/Y into
                // client +0x9D0/+0x9D4[3].  It is not a top-level tag.
                if (section != LINKED_SECTION_NONE || passive_object_seen) {
                    return -1;
                }
                section = LINKED_SECTION_ON_CLEAR_PASSIVE_OBJECT;
            } else if (text == "[/next]") {
                if (section != LINKED_SECTION_NEXT ||
                    !FinishLinkedSection(section,
                                         pending_count,
                                         next_entries,
                                         previous_dungeon_ids)) {
                    return -1;
                }
                pending_count = 0;
                section = LINKED_SECTION_NONE;
            } else if (text == "[/prev]") {
                if (section != LINKED_SECTION_PREVIOUS ||
                    !FinishLinkedSection(section,
                                         pending_count,
                                         next_entries,
                                         previous_dungeon_ids)) {
                    return -1;
                }
                pending_count = 0;
                section = LINKED_SECTION_NONE;
            } else {
                return -1;
            }
            continue;
        }

        if (!IsIntegerToken(token) || section == LINKED_SECTION_NONE) {
            return -1;
        }

        if (section == LINKED_SECTION_PREVIOUS) {
            previous_dungeon_ids.push_back(static_cast<int32_t>(int_value));
            continue;
        }

        if (pending_count >= 3) {
            return -1;
        }
        pending_values[pending_count++] = static_cast<int32_t>(int_value);
        if (section == LINKED_SECTION_NEXT && pending_count == 3) {
            LinkedDungeonNextEntry entry;
            entry.dungeon_index = pending_values[0];
            entry.second_value = pending_values[1];
            entry.third_value = pending_values[2];
            next_entries.push_back(entry);
            second_value_total += entry.second_value;
            pending_count = 0;
        } else if (section == LINKED_SECTION_ON_CLEAR_PASSIVE_OBJECT &&
                   pending_count == 3) {
            passive_object_id = pending_values[0];
            passive_object_position_x = pending_values[1];
            passive_object_position_y = pending_values[2];
            passive_object_seen = true;
            pending_count = 0;
            section = LINKED_SECTION_NONE;
        }
    }
}

}  // namespace

int ImportLinkedDungeonTag(STDungeonScript* script,
                           const std::string& tag,
                           const char* filename) {
    (void)filename;
    if (!script) {
        return -1;
    }

    if (tag == "[special dungeon]") {
        bool scanned = false;
        const int value = ScanInt(&scanned);
        if (!scanned) {
            return -1;
        }
        script->special_dungeon = value != 0 ? 1 : 0;
        return 1;
    }

    if (tag == "[ignore default dungeon clear]") {
        script->ignore_default_dungeon_clear = 1;
        return 1;
    }

    if (tag != "[linked dungeon]") {
        return 0;
    }
    return ImportLinkedDungeonBlock(script);
}
