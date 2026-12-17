#include "old_game/pvp/battlefield/war_field_runtime.h"

#include <algorithm>
#include <vector>

#include "old_data/PVF/map/datamanager/map_runtime.h"
#include "old_data/PVF/aicharacter/datamanager/monster_manager.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/server_utility.h"
#include "infra/log/format/trace.h"
#include "old_data/PVF/data/data_manager.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/interface_packet_buf.h"

namespace {

const char kConsistMapFunction[] =
    "void WarField::ConsistMap(void*, const CDungeon*, const CMap*, byte, "
    "int)";
const char kWarFieldFile[] = "WarField.cpp";

}  // namespace

// IDA_EA: 0x86B8A38
// IDA_NAME: _ZN8WarField10ConsistMapEPvPK8CDungeonPK4CMaphi
// DEMANGLED: WarField::ConsistMap(void *,CDungeon const*,CMap const*,
//                                 unsigned char,int)
void WarField::ConsistMap(void* packet_buffer,
                          const CDungeon* dungeon,
                          const CMap* map,
                          unsigned char monster_level,
                          int player_count) {
    if (!player_count) {
        cMyTrace trace(kConsistMapFunction, 59, 5);
        trace("WarField::ConsistMap playerCount is 0");
        return;
    }

    InterfacePacketBuf* const packet =
        static_cast<InterfacePacketBuf*>(packet_buffer);
    if (!packet ||
        packet->put_header(0, ENUM_NOTIPACKET_WARROOM_MONSTER_SPAWN) != 1 ||
        packet->put_byte(dungeon->war_room_data_.max_monster_count_) != 1) {
        return;
    }
    int count_packet_index = packet->get_index();
    if (packet->put_short(0) != 1) {
        return;
    }

    // The old body snapshots this scalar before it potentially clears the
    // map, then restores the evolved value at function exit.
    int next_monster_unique_id = map_info_.next_monster_unique_id_;
    int remaining_spawn_budget = std::max(
        player_count * dungeon->war_room_data_
                           .spawn_step_resource_pool_[current_spawn_group_index_] /
            6,
        10);

    if (!map_info_.monsters_.empty()) {
        cMyTrace trace(kConsistMapFunction, 83, 5);
        trace("WarField::ConsistMap, ");
    }

    // Build the complete replacement map in local storage.  Neither the
    // authoritative monster map nor its sequence counters may change until
    // the matching NOTI91 packet has been completely written and finalized.
    std::vector<map_monster> planned_monsters;

    while (remaining_spawn_budget > 9) {
        const STMonsterTypeSpawnProb& spawn_prob =
            dungeon->war_room_data_
                .monster_type_spawn_probabilities_[
                    current_spawn_group_index_];

        int group_weight_total = 0;
        for (int group = 0; group <= 3; ++group) {
            group_weight_total += spawn_prob.monster_type_weights_[group];
        }
        if (!group_weight_total) {
            LogManager::logFormat(1,
                                  kWarFieldFile,
                                  kConsistMapFunction,
                                  0x65,
                                  "WARROOM::SpawnMonster : ");
            return;
        }

        const int group_random = static_cast<int>(get_rand_int(group_weight_total));
        int group_weight_sum = 0;
        int monster_group = 0;
        for (; monster_group <= 3; ++monster_group) {
            group_weight_sum +=
                spawn_prob.monster_type_weights_[monster_group];
            if (group_random < group_weight_sum) {
                break;
            }
        }

        const std::vector<int>& monster_ids =
            dungeon->war_room_data_.spawn_monster_ids_[monster_group];
        const int monster_count = static_cast<int>(monster_ids.size());
        int monster_weights[256];
        int monster_weight_total = 0;
        for (int monster_index = 0; monster_index < monster_count;
             ++monster_index) {
            const int monster_id = monster_ids.at(monster_index);
            CMonster* const monster =
                G_CDataManager()->find_monster(monster_id);
            if (!monster) {
                LogManager::logFormat(1,
                                      kWarFieldFile,
                                      kConsistMapFunction,
                                      0x96,
                                      "WARROOM Find Monster[%d] Error",
                                      monster_ids.at(monster_index));
                return;
            }
            monster_weights[monster_index] = monster->war_room_spawn_weight_;
            monster_weight_total += monster_weights[monster_index];
        }
        if (!monster_weight_total) {
            LogManager::logFormat(1,
                                  kWarFieldFile,
                                  kConsistMapFunction,
                                  0x9f,
                                  "WARROOM::SpawnMonster : ");
            return;
        }

        const int monster_random =
            static_cast<int>(get_rand_int(monster_weight_total));
        int monster_weight_sum = 0;
        int monster_index = 0;
        for (; monster_index < monster_count; ++monster_index) {
            monster_weight_sum += monster_weights[monster_index];
            if (monster_random < monster_weight_sum) {
                break;
            }
        }

        CMonster* const selected_monster = G_CDataManager()->find_monster(
            monster_ids.at(monster_index));
        if (!selected_monster) {
            LogManager::logFormat(1,
                                  kWarFieldFile,
                                  kConsistMapFunction,
                                  0xbc,
                                  "WARROOM::ConsistMap pMob is Null");
            return;
        }

        int position_weight_total = 0;
        const int position_count =
            static_cast<int>(map->rival_positions_.size());
        for (int index = 0; index < position_count; ++index) {
            position_weight_total += map->rival_positions_[index].spawn_weight;
        }
        if (!position_weight_total) {
            LogManager::logFormat(1,
                                  kWarFieldFile,
                                  kConsistMapFunction,
                                  0xd0,
                                  "WARROOM::SpawnMonster : ");
            return;
        }

        const int position_random =
            static_cast<int>(get_rand_int(position_weight_total));
        int position_weight_sum = 0;
        int position_index = 0;
        for (; position_index < position_count; ++position_index) {
            position_weight_sum +=
                map->rival_positions_[position_index].spawn_weight;
            if (position_random < position_weight_sum) {
                break;
            }
        }

        map_monster monster;
        monster.map_monster_unique_id_ = next_monster_unique_id++;
        monster.monster_kind_ = static_cast<int8_t>(monster_group);
        monster.monster_id_ = selected_monster->get_index();
        monster.monster_level_ = monster_level;
        monster.specific_drop_count_ = 1;
        monster.random_drop_count_ = 1;
        monster.war_room_scale_a_ =
            dungeon->war_room_data_
                    .monster_exp_bonus_per_user_decrease_ *
                static_cast<long double>(6 - player_count) +
            1.0;
        monster.war_room_scale_b_ =
            dungeon->war_room_data_
                    .result_exp_bonus_per_user_decrease_ *
                static_cast<long double>(6 - player_count) +
            1.0;
        remaining_spawn_budget -=
            dungeon->war_room_data_
                .monster_type_spawn_costs_[monster_group];

        const int random_base =
            dungeon->war_room_data_.monster_spawn_base_interval_ms_ +
                                static_cast<int>(get_rand_int(
                                    dungeon->war_room_data_
                                        .monster_spawn_random_interval_ms_));
        const int scaled_base = static_cast<int>(
            static_cast<long double>(random_base) *
            dungeon->war_room_data_
                .monster_type_spawn_interval_rates_[monster_group]);
        const int normalized_value = static_cast<int>(
            static_cast<long double>(scaled_base) /
            (static_cast<long double>(player_count - 1) * 0.3 + 1.0));
        if (packet->put_short(monster.map_monster_unique_id_) != 1 ||
            packet->put_byte(monster_group) != 1 ||
            packet->put_byte(monster_level) != 1 ||
            packet->put_byte(monster_index) != 1 ||
            packet->put_byte(position_index) != 1 ||
            packet->put_short(normalized_value) != 1) {
            return;
        }
        planned_monsters.push_back(monster);
    }

    if (packet->put_short(count_packet_index,
                          static_cast<int>(planned_monsters.size())) != 1 ||
        !packet->finalize(true) || !packet->is_finallized()) {
        return;
    }

    // Commit only after the wire draft is immutable and ready to send.
    map_info_.Clear();
    for (std::vector<map_monster>::const_iterator it =
             planned_monsters.begin();
         it != planned_monsters.end();
         ++it) {
        map_info_.Add_Mob(*it);
    }
    map_info_.next_monster_unique_id_ = next_monster_unique_id;
    ++current_spawn_group_index_;
}
