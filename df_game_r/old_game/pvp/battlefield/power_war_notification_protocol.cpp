#include "old_game/pvp/battlefield/power_war_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <limits.h>
#include <new>

namespace power_war_notification_protocol {
namespace {

enum {
    kPacketIntegrityReserveBytes = 4,
    kInt32WireBytes = 4,
    kUInt16WireBytes = 2,
    kByteWireBytes = 1,
    kStringLengthWireBytes = 4,
};

static_assert(sizeof(int) == 4, "PacketBuf i32 writer requires 32-bit int");
static_assert(ENUM_NOTIPACKET_TOTAL_POWER_WAR_POINT == 155,
              "TOTAL_POWER_WAR_POINT notification id changed");
static_assert(ENUM_NOTIPACKET_POWER_WAR_END == 160,
              "POWER_WAR_END notification id changed");
static_assert(ENUM_NOTIPACKET_POWER_WAR_START_TIME == 161,
              "POWER_WAR_START_TIME notification id changed");
static_assert(ENUM_NOTIPACKET_POWER_WAR_END_TIME == 162,
              "POWER_WAR_END_TIME notification id changed");
static_assert(ENUM_NOTIPACKET_POWER_WAR_PROLONG == 163,
              "POWER_WAR_PROLONG notification id changed");
static_assert(ENUM_NOTIPACKET_POWER_WAR_REWARD_CHARACTER_RANKING == 182,
              "POWER_WAR_REWARD_CHARACTER_RANKING notification id changed");
static_assert(ENUM_NOTIPACKET_POWER_WAR_WINNER_SIDE == 188,
              "POWER_WAR_WINNER_SIDE notification id changed");
static_assert(ENUM_NOTIPACKET_POWER_WAR_POINT_AFTER_ASSAULT == 200,
              "POWER_WAR_POINT_AFTER_ASSAULT notification id changed");
static_assert(ENUM_NOTIPACKET_POWER_WAR_PROCESS_INFO == 201,
              "POWER_WAR_PROCESS_INFO notification id changed");
static_assert(ENUM_NOTIPACKET_POWER_WAR_POWER_UP_TIME == 220,
              "POWER_WAR_POWER_UP_TIME notification id changed");
static_assert(ENUM_NOTIPACKET_POWER_WAR_POWER_UP_INFO == 221,
              "POWER_WAR_POWER_UP_INFO notification id changed");
static_assert(ENUM_NOTIPACKET_POWER_WAR_RESULT == 223,
              "POWER_WAR_RESULT notification id changed");
static_assert(ENUM_NOTIPACKET_POWER_WAR_STRAIGHT_VICTORIES == 224,
              "POWER_WAR_STRAIGHT_VICTORIES notification id changed");
static_assert(ENUM_NOTIPACKET_POWER_WAR_USER_JOIN_INFO == 231,
              "POWER_WAR_USER_JOIN_INFO notification id changed");
static_assert(ENUM_NOTIPACKET_POWER_WAR_VICTORY_BONUS == 265,
              "POWER_WAR_VICTORY_BONUS notification id changed");
static_assert(ENUM_NOTIPACKET_HOLD_VICTORY == 266,
              "HOLD_VICTORY notification id changed");
static_assert(ENUM_NOTIPACKET_VICTORY_INFO == 267,
              "VICTORY_INFO notification id changed");
static_assert(ENUM_NOTIPACKET_PROPER_DUNGEON_CLEAR_COUNT == 268,
              "PROPER_DUNGEON_CLEAR_COUNT notification id changed");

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

bool HasAppendCapacity(PacketBuf& packet, size_t byte_count) {
    const int index = packet.get_index();
    return index >= 0 &&
           index <= PacketBuf::PACKET_BUFFER_LIMIT -
                        kPacketIntegrityReserveBytes &&
           byte_count <= static_cast<size_t>(
                             PacketBuf::PACKET_BUFFER_LIMIT - index -
                             kPacketIntegrityReserveBytes);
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

bool ValidateByteStringList(const ByteString* values,
                            size_t value_count,
                            size_t* body_size) {
    if ((value_count != 0u && !values) || value_count > 255u) {
        return false;
    }
    for (size_t index = 0; index < value_count; ++index) {
        if (!ValidateByteString(values[index], body_size)) {
            return false;
        }
    }
    return true;
}

bool PutByteString(PacketBuf& packet, const ByteString& value) {
    if (packet.put_int(static_cast<int>(value.size)) != 1) {
        return false;
    }
    return value.size == 0u ||
           packet.put_str(value.data, static_cast<int>(value.size)) == 1;
}

bool PutInt32Fields(PacketBuf& packet,
                    const int32_t* values,
                    size_t value_count) {
    if (value_count != 0u && !values) {
        return false;
    }
    for (size_t index = 0; index < value_count; ++index) {
        if (packet.put_int(static_cast<int>(values[index])) != 1) {
            return false;
        }
    }
    return true;
}

bool BuildInt32FieldsNotification(PacketBuf& packet,
                                  int packet_id,
                                  const int32_t* values,
                                  size_t value_count) {
    if ((value_count != 0u && !values) ||
        value_count > MaximumBodySize() / kInt32WireBytes) {
        return false;
    }
    const size_t body_size = value_count * kInt32WireBytes;
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built = BeginNotification(*candidate, packet_id, body_size) &&
                 PutInt32Fields(*candidate, values, value_count) &&
                 FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

bool BuildSingleByteNotification(PacketBuf& packet,
                                 int packet_id,
                                 uint8_t value) {
    const size_t body_size = kByteWireBytes;
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built = BeginNotification(*candidate, packet_id, body_size) &&
                 candidate->put_byte(static_cast<int>(value)) == 1 &&
                 FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

bool BuildByteAndInt32FieldsNotification(PacketBuf& packet,
                                         int packet_id,
                                         uint8_t byte_value,
                                         const int32_t* values,
                                         size_t value_count) {
    if ((value_count != 0u && !values) ||
        value_count > (MaximumBodySize() - kByteWireBytes) /
                          kInt32WireBytes) {
        return false;
    }
    const size_t body_size =
        kByteWireBytes + value_count * kInt32WireBytes;
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built = BeginNotification(*candidate, packet_id, body_size) &&
                 candidate->put_byte(static_cast<int>(byte_value)) == 1 &&
                 PutInt32Fields(*candidate, values, value_count) &&
                 FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: registered handler 0x00B2E5D0 reads i32, i32.
bool BuildTotalPowerWarPointNotification(PacketBuf& packet,
                                         int32_t power_a_point,
                                         int32_t power_b_point) {
    const int32_t values[2] = {power_a_point, power_b_point};
    return BuildInt32FieldsNotification(
        packet, ENUM_NOTIPACKET_TOTAL_POWER_WAR_POINT, values, 2u);
}

// CLIENT_IDA_EVIDENCE: registered handler 0x00B32710 reads u8, u16,
// then exactly reward_count u16 values.
bool AppendPowerWarEndNotificationBody(PacketBuf& packet,
                                       uint8_t winner_side,
                                       const uint16_t* rewards,
                                       size_t reward_count) {
    if (reward_count > 65535u ||
        (reward_count != 0u && !rewards)) {
        return false;
    }
    const size_t body_size = kByteWireBytes + kUInt16WireBytes +
                             reward_count * kUInt16WireBytes;
    if (!HasAppendCapacity(packet, body_size) ||
        packet.put_byte(static_cast<int>(winner_side)) != 1 ||
        packet.put_short(static_cast<int>(reward_count)) != 1) {
        return false;
    }
    for (size_t index = 0; index < reward_count; ++index) {
        if (packet.put_short(static_cast<int>(rewards[index])) != 1) {
            return false;
        }
    }
    return true;
}

bool BuildPowerWarEndNotification(PacketBuf& packet,
                                  uint8_t winner_side,
                                  const uint16_t* rewards,
                                  size_t reward_count) {
    if (reward_count > 65535u ||
        (reward_count != 0u && !rewards) ||
        reward_count >
            (MaximumBodySize() - kByteWireBytes - kUInt16WireBytes) /
                kUInt16WireBytes) {
        return false;
    }
    const size_t body_size = kByteWireBytes + kUInt16WireBytes +
                             reward_count * kUInt16WireBytes;
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built = BeginNotification(
                     *candidate, ENUM_NOTIPACKET_POWER_WAR_END, body_size) &&
                 AppendPowerWarEndNotificationBody(
                     *candidate, winner_side, rewards, reward_count) &&
                 FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: registered handler 0x00B2E620 reads four u8 values.
bool BuildPowerWarStartTimeNotification(PacketBuf& packet,
                                        uint8_t hour,
                                        uint8_t minute,
                                        uint8_t second,
                                        uint8_t day) {
    const size_t body_size = 4u * kByteWireBytes;
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built = BeginNotification(
                     *candidate,
                     ENUM_NOTIPACKET_POWER_WAR_START_TIME,
                     body_size) &&
                 candidate->put_byte(static_cast<int>(hour)) == 1 &&
                 candidate->put_byte(static_cast<int>(minute)) == 1 &&
                 candidate->put_byte(static_cast<int>(second)) == 1 &&
                 candidate->put_byte(static_cast<int>(day)) == 1 &&
                 FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: registered handler 0x00B2E680 reads u8, i32, i32.
bool BuildPowerWarEndTimeNotification(PacketBuf& packet,
                                      uint8_t end_type,
                                      int32_t first_time_value,
                                      int32_t second_time_value) {
    const int32_t values[2] = {first_time_value, second_time_value};
    return BuildByteAndInt32FieldsNotification(
        packet, ENUM_NOTIPACKET_POWER_WAR_END_TIME, end_type, values, 2u);
}

// CLIENT_IDA_EVIDENCE: registered handler 0x00B2E6D0 reads one i32.
bool BuildPowerWarProlongNotification(PacketBuf& packet,
                                      int32_t prolong_value) {
    return BuildInt32FieldsNotification(
        packet, ENUM_NOTIPACKET_POWER_WAR_PROLONG, &prolong_value, 1u);
}

// CLIENT_IDA_EVIDENCE: registered handler 0x00B32870 reads u8 count; each
// record is sized character name, three u8 fields, sized guild name, i32
// guild id, and exactly twelve i32 equipment item ids.
bool BuildPowerWarRewardCharacterRankingNotification(
    PacketBuf& packet,
    const RewardCharacterRankingRecord* records,
    size_t record_count) {
    if (record_count > 255u || (record_count != 0u && !records)) {
        return false;
    }
    size_t body_size = kByteWireBytes;
    for (size_t index = 0; index < record_count; ++index) {
        if (!ValidateByteString(records[index].character_name, &body_size) ||
            !AddBodyBytes(&body_size, 3u * kByteWireBytes) ||
            !ValidateByteString(records[index].guild_name, &body_size) ||
            !AddBodyBytes(&body_size, kInt32WireBytes) ||
            !AddBodyBytes(&body_size,
                          kPowerWarStatueEquipmentSlotCount *
                              kInt32WireBytes)) {
            return false;
        }
    }

    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built = BeginNotification(
                     *candidate,
                     ENUM_NOTIPACKET_POWER_WAR_REWARD_CHARACTER_RANKING,
                     body_size) &&
                 candidate->put_byte(static_cast<int>(record_count)) == 1;
    for (size_t index = 0; built && index < record_count; ++index) {
        const RewardCharacterRankingRecord& record = records[index];
        built = PutByteString(*candidate, record.character_name) &&
                candidate->put_byte(static_cast<int>(record.job)) == 1 &&
                candidate->put_byte(static_cast<int>(record.level)) == 1 &&
                candidate->put_byte(static_cast<int>(record.grow_type)) == 1 &&
                PutByteString(*candidate, record.guild_name) &&
                candidate->put_int(static_cast<int>(record.guild_id)) == 1 &&
                PutInt32Fields(*candidate,
                               record.equipment_item_ids,
                               kPowerWarStatueEquipmentSlotCount);
    }
    if (built) {
        built = FinalizeCandidate(*candidate, body_size);
    }
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: registered handler 0x00B2E740 reads one u8.
bool BuildPowerWarWinnerSideNotification(PacketBuf& packet,
                                         uint8_t winner_side) {
    return BuildSingleByteNotification(
        packet, ENUM_NOTIPACKET_POWER_WAR_WINNER_SIDE, winner_side);
}

// CLIENT_IDA_EVIDENCE: registered handler 0x00B2E780 reads one u8.
bool BuildPowerWarPointAfterAssaultNotification(PacketBuf& packet,
                                                uint8_t point_result) {
    return BuildSingleByteNotification(
        packet, ENUM_NOTIPACKET_POWER_WAR_POINT_AFTER_ASSAULT, point_result);
}

// CLIENT_IDA_EVIDENCE: registered handler 0x00B2E7B0 reads five i32 values.
bool BuildPowerWarProcessInfoNotification(PacketBuf& packet,
                                          const int32_t process_values[5]) {
    return BuildInt32FieldsNotification(
        packet, ENUM_NOTIPACKET_POWER_WAR_PROCESS_INFO, process_values, 5u);
}

// CLIENT_IDA_EVIDENCE: registered handler 0x00B2EC50 reads one i32.
bool BuildPowerWarPowerUpTimeNotification(PacketBuf& packet,
                                          int32_t remaining_time) {
    return BuildInt32FieldsNotification(
        packet, ENUM_NOTIPACKET_POWER_WAR_POWER_UP_TIME, &remaining_time, 1u);
}

// CLIENT_IDA_EVIDENCE: registered handler 0x00B2EC80 reads two i32 values.
bool BuildPowerWarPowerUpInfoNotification(PacketBuf& packet,
                                          int32_t first_value,
                                          int32_t second_value) {
    const int32_t values[2] = {first_value, second_value};
    return BuildInt32FieldsNotification(
        packet, ENUM_NOTIPACKET_POWER_WAR_POWER_UP_INFO, values, 2u);
}

// CLIENT_IDA_EVIDENCE: registered handler 0x00B2ECC0 reads u8 then six i32.
bool BuildPowerWarResultNotification(PacketBuf& packet,
                                     uint8_t result_type,
                                     const int32_t result_values[6]) {
    return BuildByteAndInt32FieldsNotification(
        packet, ENUM_NOTIPACKET_POWER_WAR_RESULT, result_type,
        result_values, 6u);
}

// CLIENT_IDA_EVIDENCE: registered handler 0x00B3C9E0 reads u8 member count,
// count sized strings, i32 straight victories, then u8 power side.
bool BuildPowerWarStraightVictoriesNotification(
    PacketBuf& packet,
    const ByteString* member_names,
    size_t member_count,
    int32_t straight_victories,
    uint8_t power_side) {
    size_t body_size = kByteWireBytes;
    if (!ValidateByteStringList(member_names, member_count, &body_size) ||
        !AddBodyBytes(&body_size, kInt32WireBytes + kByteWireBytes)) {
        return false;
    }
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built = BeginNotification(
                     *candidate,
                     ENUM_NOTIPACKET_POWER_WAR_STRAIGHT_VICTORIES,
                     body_size) &&
                 candidate->put_byte(static_cast<int>(member_count)) == 1;
    for (size_t index = 0; built && index < member_count; ++index) {
        built = PutByteString(*candidate, member_names[index]);
    }
    if (built) {
        built = candidate->put_int(static_cast<int>(straight_victories)) == 1 &&
                candidate->put_byte(static_cast<int>(power_side)) == 1 &&
                FinalizeCandidate(*candidate, body_size);
    }
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: registered handler 0x00B66430 reads two i32 values.
bool BuildPowerWarUserJoinInfoNotification(PacketBuf& packet,
                                           int32_t first_value,
                                           int32_t second_value) {
    const int32_t values[2] = {first_value, second_value};
    return BuildInt32FieldsNotification(
        packet, ENUM_NOTIPACKET_POWER_WAR_USER_JOIN_INFO, values, 2u);
}

// CLIENT_IDA_EVIDENCE: registered handler 0x00B2EEB0 reads four i32 values.
bool BuildPowerWarVictoryBonusNotification(PacketBuf& packet,
                                           int32_t victories,
                                           int32_t penalty,
                                           int32_t broken_victories,
                                           int32_t break_bonus) {
    const int32_t values[4] = {
        victories, penalty, broken_victories, break_bonus};
    return BuildInt32FieldsNotification(
        packet, ENUM_NOTIPACKET_POWER_WAR_VICTORY_BONUS, values, 4u);
}

// CLIENT_IDA_EVIDENCE: registered handler 0x00B58650 reads u8 side, i32
// victories, u8 winner count and sized winner strings, then u8 loser count
// and sized loser strings.
bool BuildHoldVictoryNotification(PacketBuf& packet,
                                  uint8_t winner_power_side,
                                  int32_t victories,
                                  const ByteString* winner_names,
                                  size_t winner_count,
                                  const ByteString* loser_names,
                                  size_t loser_count) {
    size_t body_size = kByteWireBytes + kInt32WireBytes + kByteWireBytes;
    if (!ValidateByteStringList(winner_names, winner_count, &body_size) ||
        !AddBodyBytes(&body_size, kByteWireBytes) ||
        !ValidateByteStringList(loser_names, loser_count, &body_size)) {
        return false;
    }
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built = BeginNotification(
                     *candidate, ENUM_NOTIPACKET_HOLD_VICTORY, body_size) &&
                 candidate->put_byte(
                     static_cast<int>(winner_power_side)) == 1 &&
                 candidate->put_int(static_cast<int>(victories)) == 1 &&
                 candidate->put_byte(static_cast<int>(winner_count)) == 1;
    for (size_t index = 0; built && index < winner_count; ++index) {
        built = PutByteString(*candidate, winner_names[index]);
    }
    if (built) {
        built = candidate->put_byte(static_cast<int>(loser_count)) == 1;
    }
    for (size_t index = 0; built && index < loser_count; ++index) {
        built = PutByteString(*candidate, loser_names[index]);
    }
    if (built) {
        built = FinalizeCandidate(*candidate, body_size);
    }
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: registered handler 0x00B66AD0 reads two i32 values.
bool BuildVictoryInfoNotification(PacketBuf& packet,
                                  int32_t power_a_victories,
                                  int32_t power_b_victories) {
    const int32_t values[2] = {power_a_victories, power_b_victories};
    return BuildInt32FieldsNotification(
        packet, ENUM_NOTIPACKET_VICTORY_INFO, values, 2u);
}

// CLIENT_IDA_EVIDENCE: registered handler 0x00B2EF10 reads one u16.
bool BuildProperDungeonClearCountNotification(PacketBuf& packet,
                                              uint16_t clear_count) {
    const size_t body_size = kUInt16WireBytes;
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    bool built = BeginNotification(
                     *candidate,
                     ENUM_NOTIPACKET_PROPER_DUNGEON_CLEAR_COUNT,
                     body_size) &&
                 candidate->put_short(static_cast<int>(clear_count)) == 1 &&
                 FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

}  // namespace power_war_notification_protocol
