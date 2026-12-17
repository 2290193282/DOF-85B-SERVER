#include "old_game/dungeon/blood/blood_dungeon_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <new>

namespace blood_dungeon_notification_protocol {
namespace {

enum {
    kPacketIntegrityReserveBytes = 4,
    kUInt8WireBytes = 1,
    kUInt16WireBytes = 2,
    kInt32WireBytes = 4,
    kBloodMonsterSpawnEntryWireBytes = 17,
    kStartBloodMapMonsterEntryWireBytes = 21,
    kStartBloodMapItemEntryWireBytes = 18,
};

static_assert(sizeof(int) == 4, "PacketBuf i32 writer requires 32-bit int");
static_assert(ENUM_NOTIPACKET_BLOOD_DUNGEON_STATE_RANKING == 208,
              "BLOOD_DUNGEON_STATE_RANKING notification id changed");
static_assert(ENUM_NOTIPACKET_BLOOD_DUNGEON_STATE_REWARD == 209,
              "BLOOD_DUNGEON_STATE_REWARD notification id changed");
static_assert(ENUM_NOTIPACKET_BLOOD_MONSTER_SPAWN == 210,
              "BLOOD_MONSTER_SPAWN notification id changed");
static_assert(ENUM_NOTIPACKET_START_BLOOD_MAP == 211,
              "START_BLOOD_MAP notification id changed");
static_assert(ENUM_NOTIPACKET_BLOOD_INFO == 212,
              "BLOOD_INFO notification id changed");
static_assert(ENUM_NOTIPACKET_BLOOD_CRAZY_MONSTER_SPAWN == 213,
              "BLOOD_CRAZY_MONSTER_SPAWN notification id changed");
static_assert(ENUM_NOTIPACKET_BLOOD_ROUND_MAX_TIME == 214,
              "BLOOD_ROUND_MAX_TIME notification id changed");
static_assert(ENUM_NOTIPACKET_BLOOD_ROUND_INTERVAL_TIME == 215,
              "BLOOD_ROUND_INTERVAL_TIME notification id changed");
static_assert(ENUM_NOTIPACKET_POWER_UP == 216,
              "POWER_UP notification id changed");
static_assert(ENUM_NOTIPACKET_BLOOD_DUNGEON_CLEAR_COUNT == 235,
              "BLOOD_DUNGEON_CLEAR_COUNT notification id changed");

size_t MaximumBodySize() {
    return static_cast<size_t>(
        PacketBuf::PACKET_BUFFER_LIMIT - PacketBuf::PACKET_HEADER_SIZE -
        kPacketIntegrityReserveBytes);
}

bool AddBodyBytes(size_t* body_size, size_t byte_count) {
    if (!body_size || *body_size > MaximumBodySize() ||
        byte_count > MaximumBodySize() - *body_size) {
        return false;
    }
    *body_size += byte_count;
    return true;
}

bool BeginNotification(PacketBuf& candidate,
                       int packet_id,
                       size_t body_size) {
    return body_size <= MaximumBodySize() && candidate.clear() != 0 &&
           candidate.put_header(ENUM_PACKETCLASS_NOTIPACKET, packet_id) == 1;
}

bool FinalizeCandidate(PacketBuf& candidate, size_t expected_body_size) {
    return candidate.get_index() ==
               PacketBuf::PACKET_HEADER_SIZE +
                   static_cast<int>(expected_body_size) &&
           candidate.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           candidate.finalize(true) != 0 && candidate.is_finallized() &&
           candidate.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool CommitCandidate(PacketBuf& destination, PacketBuf* candidate) {
    if (!candidate) {
        return false;
    }
    destination.clear();
    destination.copy(*candidate);
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

PacketBuf* AllocateCandidate() {
    return new (std::nothrow) PacketBuf;
}

bool PutStartBloodMapMonster(PacketBuf& packet,
                             const StartBloodMapMonsterEntry& entry) {
    return packet.put_short(static_cast<int>(entry.value_u16_00)) == 1 &&
           packet.put_byte(static_cast<int>(entry.value_u8_02)) == 1 &&
           packet.put_byte(static_cast<int>(entry.value_u8_03)) == 1 &&
           packet.put_short(static_cast<int>(entry.value_u16_04)) == 1 &&
           packet.put_short(static_cast<int>(entry.value_u16_06)) == 1 &&
           packet.put_short(static_cast<int>(entry.value_u16_08)) == 1 &&
           packet.put_byte(static_cast<int>(entry.value_u8_0a)) == 1 &&
           packet.put_short(static_cast<int>(entry.monster_unique_id)) == 1 &&
           packet.put_int(static_cast<int>(entry.monster_id)) == 1 &&
           packet.put_byte(static_cast<int>(entry.monster_level)) == 1 &&
           packet.put_byte(static_cast<int>(entry.monster_type)) == 1 &&
           packet.put_byte(static_cast<int>(entry.packet_value)) == 1 &&
           packet.put_byte(static_cast<int>(entry.stage_monster_type)) == 1;
}

bool PutStartBloodMapItem(PacketBuf& packet,
                          const StartBloodMapItemEntry& entry) {
    return packet.put_byte(static_cast<int>(entry.packet_kind)) == 1 &&
           packet.put_short(static_cast<int>(entry.unique_id)) == 1 &&
           packet.put_int(static_cast<int>(entry.item_id)) == 1 &&
           packet.put_int(static_cast<int>(entry.add_info)) == 1 &&
           packet.put_short(static_cast<int>(entry.avatar_select)) == 1 &&
           packet.put_byte(static_cast<int>(entry.amplify_type)) == 1 &&
           packet.put_short(static_cast<int>(entry.amplify_value)) == 1 &&
           packet.put_short(static_cast<int>(entry.origin_monster_type)) == 1;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: handler 0x00B2E820 reads six consecutive i32 values
// in this order and performs no later packet read.
bool BuildBloodDungeonStateRankingNotification(
    PacketBuf& packet,
    int32_t play_time_msec,
    int32_t current_blood_round,
    int32_t best_time_msec,
    int32_t best_blood_round,
    int32_t maximum_blood_round,
    int32_t reward_experience) {
    const size_t body_size = 6u * kInt32WireBytes;
    PacketBuf* const candidate = AllocateCandidate();
    if (!candidate) {
        return false;
    }
    const bool built =
        BeginNotification(*candidate,
                          ENUM_NOTIPACKET_BLOOD_DUNGEON_STATE_RANKING,
                          body_size) &&
        candidate->put_int(static_cast<int>(play_time_msec)) == 1 &&
        candidate->put_int(static_cast<int>(current_blood_round)) == 1 &&
        candidate->put_int(static_cast<int>(best_time_msec)) == 1 &&
        candidate->put_int(static_cast<int>(best_blood_round)) == 1 &&
        candidate->put_int(static_cast<int>(maximum_blood_round)) == 1 &&
        candidate->put_int(static_cast<int>(reward_experience)) == 1 &&
        FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: handler 0x00B30030 reads u8 current round and u8
// maximum round, then exactly four groups of u8 count and count*(i32,i32).
bool BuildBloodDungeonStateRewardNotification(
    PacketBuf& packet,
    uint8_t current_blood_round,
    uint8_t maximum_blood_round,
    const BloodDungeonRewardGroup* reward_groups) {
    if (!reward_groups) {
        return false;
    }
    size_t body_size = 2u * kUInt8WireBytes;
    for (size_t group = 0u; group < kBloodDungeonRewardGroupCount; ++group) {
        const size_t count = reward_groups[group].item_count;
        if (count > kMaximumBloodDungeonRewardItemsPerGroup ||
            (count != 0u && !reward_groups[group].items) ||
            !AddBodyBytes(&body_size, kUInt8WireBytes) ||
            !AddBodyBytes(&body_size,
                          count * 2u * kInt32WireBytes)) {
            return false;
        }
    }
    PacketBuf* const candidate = AllocateCandidate();
    if (!candidate) {
        return false;
    }
    bool built = BeginNotification(
                     *candidate,
                     ENUM_NOTIPACKET_BLOOD_DUNGEON_STATE_REWARD,
                     body_size) &&
                 candidate->put_byte(
                     static_cast<int>(current_blood_round)) == 1 &&
                 candidate->put_byte(
                     static_cast<int>(maximum_blood_round)) == 1;
    for (size_t group = 0u;
         built && group < kBloodDungeonRewardGroupCount;
         ++group) {
        built = candidate->put_byte(
                    static_cast<int>(reward_groups[group].item_count)) == 1;
        for (size_t item = 0u;
             built && item < reward_groups[group].item_count;
             ++item) {
            built = candidate->put_int(static_cast<int>(
                        reward_groups[group].items[item].item_id)) == 1 &&
                    candidate->put_int(static_cast<int>(
                        reward_groups[group].items[item].add_info)) == 1;
        }
    }
    if (built) {
        built = FinalizeCandidate(*candidate, body_size);
    }
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: handler 0x00B2E900 reads u16 count, repeats the
// 17-byte record count times, and consumes one final u16 phase time.
bool BuildBloodMonsterSpawnNotification(
    PacketBuf& packet,
    const BloodMonsterSpawnEntry* monsters,
    size_t monster_count,
    int16_t phase_time_msec) {
    size_t body_size = kUInt16WireBytes + kUInt16WireBytes;
    if (monster_count > 65535u || (monster_count != 0u && !monsters) ||
        !AddBodyBytes(&body_size,
                      monster_count * kBloodMonsterSpawnEntryWireBytes)) {
        return false;
    }
    PacketBuf* const candidate = AllocateCandidate();
    if (!candidate) {
        return false;
    }
    bool built = BeginNotification(*candidate,
                                   ENUM_NOTIPACKET_BLOOD_MONSTER_SPAWN,
                                   body_size) &&
                 candidate->put_short(static_cast<int>(monster_count)) == 1;
    for (size_t index = 0u; built && index < monster_count; ++index) {
        const BloodMonsterSpawnEntry& entry = monsters[index];
        built = candidate->put_byte(static_cast<int>(entry.blood_variant)) == 1 &&
                candidate->put_short(
                    static_cast<int>(entry.monster_unique_id)) == 1 &&
                candidate->put_int(static_cast<int>(entry.monster_id)) == 1 &&
                candidate->put_byte(static_cast<int>(entry.monster_type)) == 1 &&
                candidate->put_byte(static_cast<int>(entry.monster_level)) == 1 &&
                candidate->put_short(
                    static_cast<int>(entry.spawn_rate_per_mille)) == 1 &&
                candidate->put_short(
                    static_cast<int>(entry.blood_system_value_08)) == 1 &&
                candidate->put_short(
                    static_cast<int>(entry.blood_system_value_0c)) == 1 &&
                candidate->put_short(
                    static_cast<int>(entry.blood_system_value_10)) == 1;
    }
    if (built) {
        built = candidate->put_short(
                    static_cast<int>(
                        static_cast<uint16_t>(phase_time_msec))) == 1 &&
                FinalizeCandidate(*candidate, body_size);
    }
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: handler 0x00B3FB00 always reads u8,u8,i32,u8,u8.
// Only detail_state 1 or 2 reads u16 map index, u8 monster count with
// count*21 bytes, u8 item count with count*18 bytes, and the final u8 flag.
bool BuildStartBloodMapNotification(
    PacketBuf& packet,
    uint8_t map_position_x,
    uint8_t map_position_y,
    int32_t random_map_seed,
    uint8_t entry_flag,
    uint8_t detail_state,
    uint16_t map_index,
    const StartBloodMapMonsterEntry* monsters,
    size_t monster_count,
    const StartBloodMapItemEntry* items,
    size_t item_count,
    uint8_t tail_flag) {
    const bool has_detail = detail_state == 1u || detail_state == 2u;
    if (monster_count > kMaximumStartBloodMapEntries ||
        item_count > kMaximumStartBloodMapEntries ||
        (monster_count != 0u && !monsters) ||
        (item_count != 0u && !items) ||
        (!has_detail && (monster_count != 0u || item_count != 0u))) {
        return false;
    }
    size_t body_size = 4u * kUInt8WireBytes + kInt32WireBytes;
    if (has_detail &&
        (!AddBodyBytes(&body_size,
                       kUInt16WireBytes + 3u * kUInt8WireBytes) ||
         !AddBodyBytes(&body_size,
                       monster_count * kStartBloodMapMonsterEntryWireBytes) ||
         !AddBodyBytes(&body_size,
                       item_count * kStartBloodMapItemEntryWireBytes))) {
        return false;
    }
    PacketBuf* const candidate = AllocateCandidate();
    if (!candidate) {
        return false;
    }
    bool built = BeginNotification(*candidate,
                                   ENUM_NOTIPACKET_START_BLOOD_MAP,
                                   body_size) &&
                 candidate->put_byte(static_cast<int>(map_position_x)) == 1 &&
                 candidate->put_byte(static_cast<int>(map_position_y)) == 1 &&
                 candidate->put_int(static_cast<int>(random_map_seed)) == 1 &&
                 candidate->put_byte(static_cast<int>(entry_flag)) == 1 &&
                 candidate->put_byte(static_cast<int>(detail_state)) == 1;
    if (built && has_detail) {
        built = candidate->put_short(static_cast<int>(map_index)) == 1 &&
                candidate->put_byte(static_cast<int>(monster_count)) == 1;
        for (size_t index = 0u; built && index < monster_count; ++index) {
            built = PutStartBloodMapMonster(*candidate, monsters[index]);
        }
        if (built) {
            built = candidate->put_byte(static_cast<int>(item_count)) == 1;
        }
        for (size_t index = 0u; built && index < item_count; ++index) {
            built = PutStartBloodMapItem(*candidate, items[index]);
        }
        if (built) {
            built = candidate->put_byte(static_cast<int>(tail_flag)) == 1;
        }
    }
    if (built) {
        built = FinalizeCandidate(*candidate, body_size);
    }
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: handler 0x00B55A00 reads u16 dungeon index followed
// by exactly eight u8 values in this order.
bool BuildBloodInfoNotification(PacketBuf& packet,
                                uint16_t dungeon_index,
                                uint8_t dungeon_difficulty,
                                uint8_t selected_maze_index,
                                uint8_t boss_position_x,
                                uint8_t boss_position_y,
                                uint8_t quest_stage_position_x,
                                uint8_t quest_stage_position_y,
                                uint8_t instance_dungeon_mode,
                                uint8_t random_buff_type) {
    const size_t body_size = kUInt16WireBytes + 8u * kUInt8WireBytes;
    PacketBuf* const candidate = AllocateCandidate();
    if (!candidate) {
        return false;
    }
    const bool built =
        BeginNotification(*candidate, ENUM_NOTIPACKET_BLOOD_INFO, body_size) &&
        candidate->put_short(static_cast<int>(dungeon_index)) == 1 &&
        candidate->put_byte(static_cast<int>(dungeon_difficulty)) == 1 &&
        candidate->put_byte(static_cast<int>(selected_maze_index)) == 1 &&
        candidate->put_byte(static_cast<int>(boss_position_x)) == 1 &&
        candidate->put_byte(static_cast<int>(boss_position_y)) == 1 &&
        candidate->put_byte(static_cast<int>(quest_stage_position_x)) == 1 &&
        candidate->put_byte(static_cast<int>(quest_stage_position_y)) == 1 &&
        candidate->put_byte(static_cast<int>(instance_dungeon_mode)) == 1 &&
        candidate->put_byte(static_cast<int>(random_buff_type)) == 1 &&
        FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: handler 0x00B2EA90 reads i32 then u8 and stops.
bool BuildBloodCrazyMonsterSpawnNotification(PacketBuf& packet,
                                             int32_t monster_id,
                                             uint8_t blood_variant) {
    const size_t body_size = kInt32WireBytes + kUInt8WireBytes;
    PacketBuf* const candidate = AllocateCandidate();
    if (!candidate) {
        return false;
    }
    const bool built =
        BeginNotification(*candidate,
                          ENUM_NOTIPACKET_BLOOD_CRAZY_MONSTER_SPAWN,
                          body_size) &&
        candidate->put_int(static_cast<int>(monster_id)) == 1 &&
        candidate->put_byte(static_cast<int>(blood_variant)) == 1 &&
        FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: handler 0x00B2EAE0 reads u8,u8,i32,i32.  The two
// time values have no authoritative 0828 sender, so their names remain
// order-based rather than inventing elapsed/remaining policy.
bool BuildBloodRoundMaxTimeNotification(PacketBuf& packet,
                                        uint8_t maximum_time_state,
                                        uint8_t blood_round,
                                        int32_t time_value_primary_msec,
                                        int32_t time_value_secondary_msec) {
    const size_t body_size = 2u * kUInt8WireBytes + 2u * kInt32WireBytes;
    PacketBuf* const candidate = AllocateCandidate();
    if (!candidate) {
        return false;
    }
    const bool built =
        BeginNotification(*candidate,
                          ENUM_NOTIPACKET_BLOOD_ROUND_MAX_TIME,
                          body_size) &&
        candidate->put_byte(static_cast<int>(maximum_time_state)) == 1 &&
        candidate->put_byte(static_cast<int>(blood_round)) == 1 &&
        candidate->put_int(static_cast<int>(time_value_primary_msec)) == 1 &&
        candidate->put_int(static_cast<int>(time_value_secondary_msec)) == 1 &&
        FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: handler 0x00B2EB70 reads u8 then i32 and stops.
bool BuildBloodRoundIntervalTimeNotification(PacketBuf& packet,
                                             uint8_t blood_round,
                                             int32_t interval_time_msec) {
    const size_t body_size = kUInt8WireBytes + kInt32WireBytes;
    PacketBuf* const candidate = AllocateCandidate();
    if (!candidate) {
        return false;
    }
    const bool built =
        BeginNotification(*candidate,
                          ENUM_NOTIPACKET_BLOOD_ROUND_INTERVAL_TIME,
                          body_size) &&
        candidate->put_byte(static_cast<int>(blood_round)) == 1 &&
        candidate->put_int(static_cast<int>(interval_time_msec)) == 1 &&
        FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: handler 0x00B2EBD0 reads u8 type, u16 count, and
// count repetitions of u16 user unique id with an exact tail.
bool BuildPowerUpNotification(PacketBuf& packet,
                              uint8_t activate_type,
                              const uint16_t* user_unique_ids,
                              size_t user_count) {
    size_t body_size = kUInt8WireBytes + kUInt16WireBytes;
    if (user_count > 65535u ||
        (user_count != 0u && !user_unique_ids) ||
        !AddBodyBytes(&body_size, user_count * kUInt16WireBytes)) {
        return false;
    }
    PacketBuf* const candidate = AllocateCandidate();
    if (!candidate) {
        return false;
    }
    bool built = BeginNotification(*candidate,
                                   ENUM_NOTIPACKET_POWER_UP,
                                   body_size) &&
                 candidate->put_byte(static_cast<int>(activate_type)) == 1 &&
                 candidate->put_short(static_cast<int>(user_count)) == 1;
    for (size_t index = 0u; built && index < user_count; ++index) {
        built = candidate->put_short(
                    static_cast<int>(user_unique_ids[index])) == 1;
    }
    if (built) {
        built = FinalizeCandidate(*candidate, body_size);
    }
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: handler 0x00B2ED80 reads one u16 and stops.
bool BuildBloodDungeonClearCountNotification(PacketBuf& packet,
                                             uint16_t clear_count) {
    const size_t body_size = kUInt16WireBytes;
    PacketBuf* const candidate = AllocateCandidate();
    if (!candidate) {
        return false;
    }
    const bool built =
        BeginNotification(*candidate,
                          ENUM_NOTIPACKET_BLOOD_DUNGEON_CLEAR_COUNT,
                          body_size) &&
        candidate->put_short(static_cast<int>(clear_count)) == 1 &&
        FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

}  // namespace blood_dungeon_notification_protocol
