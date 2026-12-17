#include "old_game/dungeon/tower/death_tower_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <limits.h>
#include <new>

namespace death_tower_notification_protocol {
namespace {

enum {
    kPacketIntegrityReserveBytes = 4,
    kByteWireBytes = 1,
    kUInt16WireBytes = 2,
    kInt32WireBytes = 4,
    kStringLengthWireBytes = 4,
    kStageMonsterWireBytes = 14,
    kStageItemWireBytes = 18,
    kRankingHeaderWireBytes = 15,
    kRankingRecordTailWireBytes = 10,
    kRewardItemWireBytes = 8,
};

static_assert(sizeof(int) == 4, "PacketBuf i32 writer requires 32-bit int");
static_assert(ENUM_NOTIPACKET_DEATH_TOWER_INFO == 142,
              "DEATH_TOWER_INFO notification id changed");
static_assert(ENUM_NOTIPACKET_START_DEATH_TOWER_MAP == 143,
              "START_DEATH_TOWER_MAP notification id changed");
static_assert(ENUM_NOTIPACKET_DEATH_TOWER_STATE_RANKING == 144,
              "DEATH_TOWER_STATE_RANKING notification id changed");
static_assert(ENUM_NOTIPACKET_DEATH_TOWER_STATE_REWARD == 145,
              "DEATH_TOWER_STATE_REWARD notification id changed");
static_assert(ENUM_NOTIPACKET_DEATH_TOWER_STATE_EPLP == 146,
              "DEATH_TOWER_STATE_EPLP notification id changed");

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

bool ValidateByteString(const ByteString& value, size_t* body_size) {
    if (value.size > static_cast<size_t>(INT_MAX) ||
        (value.size != 0u && !value.data)) {
        return false;
    }
    return AddBodyBytes(body_size, kStringLengthWireBytes) &&
           AddBodyBytes(body_size, value.size);
}

bool PutByteString(PacketBuf& packet, const ByteString& value) {
    if (packet.put_int(static_cast<int>(value.size)) != 1) {
        return false;
    }
    return value.size == 0u ||
           packet.put_str(value.data, static_cast<int>(value.size)) == 1;
}

bool AddRankingRecordBodySize(const RankingRecordFields& record,
                              size_t* body_size) {
    for (size_t member_index = 0;
         member_index < kDeathTowerRankingMemberSlotCount;
         ++member_index) {
        if (!ValidateByteString(record.members[member_index].character_name,
                                body_size) ||
            !AddBodyBytes(body_size, 2u * kByteWireBytes)) {
            return false;
        }
    }
    return AddBodyBytes(body_size, kRankingRecordTailWireBytes);
}

bool PutRankingRecord(PacketBuf& packet,
                      const RankingRecordFields& record) {
    for (size_t member_index = 0;
         member_index < kDeathTowerRankingMemberSlotCount;
         ++member_index) {
        const RankingMemberFields& member = record.members[member_index];
        if (!PutByteString(packet, member.character_name) ||
            packet.put_byte(static_cast<int>(member.job)) != 1 ||
            packet.put_byte(static_cast<int>(member.grow_type)) != 1) {
            return false;
        }
    }
    return packet.put_short(static_cast<int>(record.stage)) == 1 &&
           packet.put_int(static_cast<int>(record.play_time)) == 1 &&
           packet.put_int(static_cast<int>(record.virtual_rank)) == 1;
}

bool PutStageMonster(PacketBuf& packet,
                     const StageMonsterFields& monster) {
    return packet.put_int(static_cast<int>(monster.spawn_sequence)) == 1 &&
           packet.put_short(static_cast<int>(monster.unique_id)) == 1 &&
           packet.put_int(static_cast<int>(monster.monster_id)) == 1 &&
           packet.put_byte(static_cast<int>(monster.level)) == 1 &&
           packet.put_byte(static_cast<int>(monster.kind)) == 1 &&
           packet.put_byte(static_cast<int>(monster.box_monster)) == 1 &&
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

// CLIENT_IDA_EVIDENCE: registered handler 0x00B31CE0 consumes
// i32 dungeon-index, u16 end-stage, u8 tower-info-mode, u8 random-buff-type.
bool BuildDeathTowerInfoNotification(PacketBuf& packet,
                                     int32_t dungeon_index,
                                     uint16_t end_stage,
                                     uint8_t tower_info_mode,
                                     uint8_t random_buff_type) {
    const size_t body_size = 8u;
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built =
        BeginNotification(*candidate, ENUM_NOTIPACKET_DEATH_TOWER_INFO,
                          body_size) &&
        candidate->put_int(static_cast<int>(dungeon_index)) == 1 &&
        candidate->put_short(static_cast<int>(end_stage)) == 1 &&
        candidate->put_byte(static_cast<int>(tower_info_mode)) == 1 &&
        candidate->put_byte(static_cast<int>(random_buff_type)) == 1 &&
        FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: registered handler 0x00B3F5D0 consumes a 9-byte
// prefix, 14 bytes per monster, one item-count byte, and 18 bytes per item.
// The final item u16 at 0x00B3F856 is the DNF12 origin-monster-type field.
bool BuildStartDeathTowerMapNotification(
    PacketBuf& packet,
    uint16_t current_stage,
    int32_t random_seed,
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
                          ENUM_NOTIPACKET_START_DEATH_TOWER_MAP,
                          body_size) &&
        candidate->put_short(static_cast<int>(current_stage)) == 1 &&
        candidate->put_int(static_cast<int>(random_seed)) == 1 &&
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

// CLIENT_IDA_EVIDENCE: registered handler 0x00B3A7B0 consumes the 15-byte
// header, an optional personal record, then exactly five top records.  Each
// record contains exactly eight length-prefixed name/job/grow slots.
bool BuildDeathTowerStateRankingNotification(
    PacketBuf& packet,
    const RankingNotificationFields& fields) {
    size_t body_size = kRankingHeaderWireBytes;
    if (fields.has_personal_record &&
        !AddRankingRecordBodySize(fields.personal_record, &body_size)) {
        return false;
    }
    for (size_t index = 0;
         index < kDeathTowerTopRankingRecordCount;
         ++index) {
        if (!AddRankingRecordBodySize(fields.top_records[index],
                                      &body_size)) {
            return false;
        }
    }
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built =
        BeginNotification(*candidate,
                          ENUM_NOTIPACKET_DEATH_TOWER_STATE_RANKING,
                          body_size) &&
        candidate->put_byte(static_cast<int>(fields.presentation_flag)) == 1 &&
        candidate->put_int(static_cast<int>(fields.play_time)) == 1 &&
        candidate->put_int(static_cast<int>(fields.current_stage)) == 1 &&
        candidate->put_byte(static_cast<int>(fields.renewed_my_record)) == 1 &&
        candidate->put_int(static_cast<int>(fields.virtual_rank)) == 1 &&
        candidate->put_byte(fields.has_personal_record ? 1 : 0) == 1;
    if (built && fields.has_personal_record) {
        built = PutRankingRecord(*candidate, fields.personal_record);
    }
    for (size_t index = 0;
         built && index < kDeathTowerTopRankingRecordCount;
         ++index) {
        built = PutRankingRecord(*candidate, fields.top_records[index]);
    }
    built = built && FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: registered handler 0x00B2FE20 consumes i32 reward
// experience followed by exactly four {u8 count, count * {i32,i32}} groups.
bool BuildDeathTowerStateRewardNotification(
    PacketBuf& packet,
    int32_t reward_exp,
    const RewardGroupFields groups[kDeathTowerRewardGroupCount]) {
    if (!groups) {
        return false;
    }
    size_t body_size = kInt32WireBytes;
    for (size_t group_index = 0;
         group_index < kDeathTowerRewardGroupCount;
         ++group_index) {
        if (groups[group_index].item_count > 255u ||
            (groups[group_index].item_count != 0u &&
             !groups[group_index].items) ||
            !AddBodyBytes(&body_size, kByteWireBytes) ||
            !AddBodyBytes(&body_size,
                          groups[group_index].item_count *
                              kRewardItemWireBytes)) {
            return false;
        }
    }
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built =
        BeginNotification(*candidate,
                          ENUM_NOTIPACKET_DEATH_TOWER_STATE_REWARD,
                          body_size) &&
        candidate->put_int(static_cast<int>(reward_exp)) == 1;
    for (size_t group_index = 0;
         built && group_index < kDeathTowerRewardGroupCount;
         ++group_index) {
        const RewardGroupFields& group = groups[group_index];
        built = candidate->put_byte(static_cast<int>(group.item_count)) == 1;
        for (size_t item_index = 0;
             built && item_index < group.item_count;
             ++item_index) {
            built = candidate->put_int(
                        static_cast<int>(group.items[item_index].item_id)) == 1 &&
                    candidate->put_int(
                        static_cast<int>(group.items[item_index].add_info)) == 1;
        }
    }
    built = built && FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: registered handler 0x00B2E580 consumes one u8 and
// returns without a second packet read.
bool BuildDeathTowerStateEplpNotification(PacketBuf& packet,
                                          uint8_t selected) {
    const size_t body_size = kByteWireBytes;
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built =
        BeginNotification(*candidate,
                          ENUM_NOTIPACKET_DEATH_TOWER_STATE_EPLP,
                          body_size) &&
        candidate->put_byte(static_cast<int>(selected)) == 1 &&
        FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

}  // namespace death_tower_notification_protocol
