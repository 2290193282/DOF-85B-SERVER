#include "old_game/dungeon/tower/boss_tower_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <new>

namespace boss_tower_notification_protocol {
namespace {

enum {
    kPacketIntegrityReserveBytes = 4,
    kByteWireBytes = 1,
    kInt32WireBytes = 4,
    kStageMonsterWireBytes = 12,
    kStageItemWireBytes = 18,
    kRewardItemWireBytes = 8,
};

static_assert(sizeof(int) == 4, "PacketBuf i32 writer requires 32-bit int");
static_assert(ENUM_NOTIPACKET_BOSS_TOWER_INFO == 651,
              "BOSS_TOWER_INFO notification id changed");
static_assert(ENUM_NOTIPACKET_START_BOSS_TOWER_MAP == 652,
              "START_BOSS_TOWER_MAP notification id changed");
static_assert(ENUM_NOTIPACKET_BOSS_TOWER_STATE_REWARD == 653,
              "BOSS_TOWER_STATE_REWARD notification id changed");
static_assert(ENUM_NOTIPACKET_BOSS_TOWER_STATE_EPLP == 654,
              "BOSS_TOWER_STATE_EPLP notification id changed");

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

bool PutStageMonster(PacketBuf& packet,
                     const StageMonsterFields& monster) {
    return packet.put_int(static_cast<int>(monster.spawn_sequence)) == 1 &&
           packet.put_short(static_cast<int>(monster.unique_id)) == 1 &&
           packet.put_short(static_cast<int>(monster.monster_id)) == 1 &&
           packet.put_byte(static_cast<int>(monster.monster_level)) == 1 &&
           packet.put_byte(static_cast<int>(monster.monster_kind)) == 1 &&
           packet.put_byte(static_cast<int>(monster.packet_value_13)) == 1 &&
           packet.put_byte(static_cast<int>(monster.stage_monster_type)) == 1;
}

bool PutStageItem(PacketBuf& packet, const StageItemFields& item) {
    return packet.put_byte(static_cast<int>(item.packet_kind)) == 1 &&
           packet.put_short(static_cast<int>(item.unique_id)) == 1 &&
           packet.put_int(static_cast<int>(item.item_id)) == 1 &&
           packet.put_int(static_cast<int>(item.add_info)) == 1 &&
           packet.put_short(static_cast<int>(item.avatar_select)) == 1 &&
           packet.put_byte(static_cast<int>(item.amplify_type)) == 1 &&
           packet.put_short(static_cast<int>(item.amplify_value)) == 1 &&
           packet.put_short(static_cast<int>(item.origin_monster_type)) == 1;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: registered DNF12 handler 0x00B330E0 consumes
// i32 dungeon-index, u16 maximum-stage, u8 dungeon-mode and
// u8 member-count-class, with no later packet read.
bool BuildBossTowerInfoNotification(PacketBuf& packet,
                                    int32_t dungeon_index,
                                    uint16_t maximum_stage,
                                    uint8_t dungeon_mode,
                                    uint8_t member_count_class) {
    const size_t body_size = 8u;
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built =
        BeginNotification(*candidate, ENUM_NOTIPACKET_BOSS_TOWER_INFO,
                          body_size) &&
        candidate->put_int(static_cast<int>(dungeon_index)) == 1 &&
        candidate->put_short(static_cast<int>(maximum_stage)) == 1 &&
        candidate->put_byte(static_cast<int>(dungeon_mode)) == 1 &&
        candidate->put_byte(static_cast<int>(member_count_class)) == 1 &&
        FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: registered DNF12 handler 0x00B41120 consumes a
// 9-byte prefix, 12 bytes per monster, one item-count byte and 18 bytes per
// item.  The final item u16 at 0x00B41588 is origin-monster-type; the 0828
// Boss Tower writer stopped two bytes early after amplify-value.
bool BuildStartBossTowerMapNotification(
    PacketBuf& packet,
    uint16_t current_stage,
    int32_t random_map_seed,
    uint16_t stage_map_index,
    const StageMonsterFields* monsters,
    size_t monster_count,
    const StageItemFields* items,
    size_t item_count) {
    if (monster_count > 255u || item_count > 255u ||
        (monster_count != 0u && !monsters) ||
        (item_count != 0u && !items)) {
        return false;
    }
    size_t body_size = 9u;
    if (!AddBodyBytes(&body_size, monster_count * kStageMonsterWireBytes) ||
        !AddBodyBytes(&body_size, kByteWireBytes) ||
        !AddBodyBytes(&body_size, item_count * kStageItemWireBytes)) {
        return false;
    }
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built =
        BeginNotification(*candidate,
                          ENUM_NOTIPACKET_START_BOSS_TOWER_MAP,
                          body_size) &&
        candidate->put_short(static_cast<int>(current_stage)) == 1 &&
        candidate->put_int(static_cast<int>(random_map_seed)) == 1 &&
        candidate->put_short(static_cast<int>(stage_map_index)) == 1 &&
        candidate->put_byte(static_cast<int>(monster_count)) == 1;
    for (size_t index = 0; built && index < monster_count; ++index) {
        built = PutStageMonster(*candidate, monsters[index]);
    }
    built = built &&
            candidate->put_byte(static_cast<int>(item_count)) == 1;
    for (size_t index = 0; built && index < item_count; ++index) {
        built = PutStageItem(*candidate, items[index]);
    }
    built = built && FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: registered DNF12 handler 0x00B2F100 consumes personal
// reward-exp followed by exactly eight member reward groups.  Each group is
// {u8 item-count, item-count * {i32 item-id, i32 add-info}}.
bool BuildBossTowerStateRewardNotification(
    PacketBuf& packet,
    int32_t reward_exp,
    const RewardGroupFields groups[kBossTowerRewardGroupCount]) {
    if (!groups) {
        return false;
    }
    size_t body_size = kInt32WireBytes;
    for (size_t group_index = 0;
         group_index < kBossTowerRewardGroupCount;
         ++group_index) {
        const RewardGroupFields& group = groups[group_index];
        if (group.item_count > 255u ||
            (group.item_count != 0u && !group.items) ||
            !AddBodyBytes(&body_size, kByteWireBytes) ||
            !AddBodyBytes(&body_size,
                          group.item_count * kRewardItemWireBytes)) {
            return false;
        }
    }
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built =
        BeginNotification(*candidate,
                          ENUM_NOTIPACKET_BOSS_TOWER_STATE_REWARD,
                          body_size) &&
        candidate->put_int(static_cast<int>(reward_exp)) == 1;
    for (size_t group_index = 0;
         built && group_index < kBossTowerRewardGroupCount;
         ++group_index) {
        const RewardGroupFields& group = groups[group_index];
        built = candidate->put_byte(static_cast<int>(group.item_count)) == 1;
        for (size_t item_index = 0;
             built && item_index < group.item_count;
             ++item_index) {
            built = candidate->put_int(
                        static_cast<int>(group.items[item_index].item_id)) ==
                        1 &&
                    candidate->put_int(static_cast<int>(
                        group.items[item_index].add_info)) == 1;
        }
    }
    built = built && FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: registered DNF12 handler 0x00B2F3F0 consumes one u8
// and returns without a second packet read.
bool BuildBossTowerStateEplpNotification(PacketBuf& packet,
                                         uint8_t can_start) {
    const size_t body_size = kByteWireBytes;
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built =
        BeginNotification(*candidate,
                          ENUM_NOTIPACKET_BOSS_TOWER_STATE_EPLP,
                          body_size) &&
        candidate->put_byte(static_cast<int>(can_start)) == 1 &&
        FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

}  // namespace boss_tower_notification_protocol
