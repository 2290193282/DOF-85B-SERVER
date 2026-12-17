#ifndef OLDSRV_LINKED_DUNGEON_POLICY_H_
#define OLDSRV_LINKED_DUNGEON_POLICY_H_
#include <stdint.h>
#include <vector>
#include <limits>
#include "old_data/PVF/dungeon/linked_dungeon_script.h"

namespace linked_dungeon {
// These two authored stages are the scope of the Slot Power Station chain.
// Destinations, probabilities and difficulty continue to come from PVF.
inline bool IsManagedSource(int dungeon) {
    return dungeon == 2014 || dungeon == 2016;
}
inline bool SelectRoute(const std::vector<LinkedDungeonNextEntry>& entries,
                        uint32_t roll, int current_difficulty,
                        int* next_dungeon, int* difficulty) {
    if (!next_dungeon || !difficulty || entries.empty() ||
        entries.size() > 64 || current_difficulty < 0 ||
        current_difficulty > 4) return false;
    uint64_t total = 0;
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const LinkedDungeonNextEntry& e = entries[i];
        if (e.dungeon_index <= 0 || e.dungeon_index > 65535 ||
            e.second_value <= 0 || e.third_value < -1 || e.third_value > 4)
            return false;
        total += static_cast<uint32_t>(e.second_value);
        if (total > static_cast<uint64_t>(std::numeric_limits<int>::max()))
            return false;
    }
    if (roll >= total) return false;
    uint32_t cursor = 0;
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const LinkedDungeonNextEntry& e = entries[i];
        cursor += static_cast<uint32_t>(e.second_value);
        if (roll < cursor) {
            *next_dungeon = e.dungeon_index;
            *difficulty = e.third_value == -1 ? current_difficulty : e.third_value;
            return true;
        }
    }
    return false;
}
}
#endif
