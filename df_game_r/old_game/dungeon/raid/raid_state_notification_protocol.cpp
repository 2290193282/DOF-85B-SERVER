#include "old_game/dungeon/raid/raid_state_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <limits.h>
#include <new>

namespace raid {
namespace {

const size_t kWireInt32Size = 4u;
const size_t kWireInt16Size = 2u;
const size_t kWireByteSize = 1u;
const size_t kRaidMessageMaximumByteLength = 255u;
const size_t kRaidBuffArgumentMaximumByteLength = 255u;
const int32_t kMaximumParticipationOperation = 4;
// NOTI586 writes the state before its 0..4 side-effect switch. Native timer
// board 0x53F2A0 consumes state 5 (break); RequestStartRaid also reads 6.
const int32_t kMaximumRaidState = 6;

PacketBuf* BeginNotification(ENUM_NOTIPACKET packet_id) {
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate || candidate->clear() == 0 ||
        candidate->put_header(ENUM_PACKETCLASS_NOTIPACKET, packet_id) != 1) {
        delete candidate;
        return 0;
    }
    return candidate;
}

bool BodySizeFits(size_t body_size) {
    return body_size <=
           static_cast<size_t>(PacketBuf::PACKET_BUFFER_LIMIT -
                               PacketBuf::PACKET_HEADER_SIZE);
}

bool AddRepeatedWireSize(size_t* body_size,
                         size_t count,
                         size_t record_size) {
    if (!body_size ||
        count > (static_cast<size_t>(PacketBuf::PACKET_BUFFER_LIMIT) -
                 *body_size) /
                    record_size) {
        return false;
    }
    *body_size += count * record_size;
    return BodySizeFits(*body_size);
}

bool FinishNotification(PacketBuf& destination,
                        PacketBuf* candidate,
                        size_t expected_body_size,
                        bool fields_written) {
    bool built = destination.getLastError() ==
                     PacketBuf::PACKETBUF_ERROR_NONE &&
                 candidate && fields_written &&
                 BodySizeFits(expected_body_size) &&
                 candidate->get_index() ==
                     PacketBuf::PACKET_HEADER_SIZE +
                         static_cast<int>(expected_body_size) &&
                 candidate->getLastError() ==
                     PacketBuf::PACKETBUF_ERROR_NONE &&
                 candidate->finalize(true) != 0 &&
                 candidate->is_finallized() &&
                 candidate->getLastError() ==
                     PacketBuf::PACKETBUF_ERROR_NONE;
    if (built) {
        destination.copy(*candidate);
        built = destination.is_finallized() &&
                destination.getLastError() ==
                    PacketBuf::PACKETBUF_ERROR_NONE;
    }
    delete candidate;
    return built;
}

bool ContainsEmbeddedNull(const char* value, size_t length) {
    if (!value) {
        return false;
    }
    for (size_t index = 0u; index < length; ++index) {
        if (value[index] == '\0') {
            return true;
        }
    }
    return false;
}

}  // namespace

static_assert(sizeof(int32_t) == kWireInt32Size,
              "Raid notification int32 wire width changed");
static_assert(sizeof(uint16_t) == kWireInt16Size,
              "Raid notification uint16 wire width changed");
static_assert(sizeof(uint8_t) == kWireByteSize,
              "Raid notification byte wire width changed");
static_assert(ENUM_NOTIPACKET_RAID_DO_BEHAVIOR == 581,
              "Raid behavior notification id changed");
static_assert(ENUM_NOTIPACKET_RAID_SET_SYMBOL == 582,
              "Raid symbol notification id changed");
static_assert(ENUM_NOTIPACKET_RAID_DUNGEON_PARTICIPATION_INFO == 583,
              "Raid participation notification id changed");
static_assert(ENUM_NOTIPACKET_RAID_DUNGEON_STATE == 584,
              "Raid dungeon-state notification id changed");
static_assert(ENUM_NOTIPACKET_RAID_CHANGE_DUNGEON_STATE == 585,
              "Raid dungeon-state change notification id changed");
static_assert(ENUM_NOTIPACKET_RAID_STATE == 586,
              "Raid state notification id changed");
static_assert(ENUM_NOTIPACKET_RAID_MESSAGE == 587,
              "Raid message notification id changed");
static_assert(ENUM_NOTIPACKET_RAID_MEMBER_STATE == 588,
              "Raid member-state notification id changed");
static_assert(ENUM_NOTIPACKET_RAID_SET_TIMER == 595,
              "Raid set-timer notification id changed");
static_assert(ENUM_NOTIPACKET_RAID_REMAIN_TIME == 596,
              "Raid remain-time notification id changed");
static_assert(ENUM_NOTIPACKET_CLEAR_RAID_BUFF == 622,
              "Raid clear-buff notification id changed");

bool BuildRaidDoBehaviorNotification(PacketBuf& destination,
                                     int32_t target_object_id,
                                     int32_t behavior_id) {
    const size_t body_size = 2u * kWireInt32Size;
    PacketBuf* const candidate =
        BeginNotification(ENUM_NOTIPACKET_RAID_DO_BEHAVIOR);
    const bool written = candidate &&
                         candidate->put_int(target_object_id) == 1 &&
                         candidate->put_int(behavior_id) == 1;
    return FinishNotification(destination, candidate, body_size, written);
}

bool BuildRaidSetSymbolNotification(PacketBuf& destination,
                                    const RaidSymbolValue* symbols,
                                    size_t symbol_count) {
    size_t body_size = kWireInt32Size;
    if ((symbol_count != 0u && !symbols) ||
        symbol_count > static_cast<size_t>(INT_MAX) ||
        !AddRepeatedWireSize(&body_size, symbol_count,
                             2u * kWireInt32Size)) {
        return false;
    }
    for (size_t index = 0u; index < symbol_count; ++index) {
        if (symbols[index].symbol_id == 0 &&
            symbols[index].symbol_value == 0) {
            return false;
        }
    }

    PacketBuf* const candidate =
        BeginNotification(ENUM_NOTIPACKET_RAID_SET_SYMBOL);
    bool written = candidate &&
                   candidate->put_int(static_cast<int>(symbol_count)) == 1;
    for (size_t index = 0u; written && index < symbol_count; ++index) {
        written = candidate->put_int(symbols[index].symbol_id) == 1 &&
                  candidate->put_int(symbols[index].symbol_value) == 1;
    }
    return FinishNotification(destination, candidate, body_size, written);
}

bool BuildRaidClearSymbolsNotification(PacketBuf& destination) {
    const size_t body_size = 3u * kWireInt32Size;
    PacketBuf* const candidate =
        BeginNotification(ENUM_NOTIPACKET_RAID_SET_SYMBOL);
    const bool written = candidate && candidate->put_int(1) == 1 &&
                         candidate->put_int(0) == 1 &&
                         candidate->put_int(0) == 1;
    return FinishNotification(destination, candidate, body_size, written);
}

bool BuildRaidDungeonParticipationInfoNotification(
    PacketBuf& destination,
    const RaidDungeonParticipationEntry* entries,
    size_t entry_count) {
    size_t body_size = kWireInt32Size;
    if ((entry_count != 0u && !entries) ||
        entry_count > static_cast<size_t>(INT_MAX) ||
        !AddRepeatedWireSize(&body_size, entry_count,
                             3u * kWireInt32Size)) {
        return false;
    }
    for (size_t entry_index = 0u; entry_index < entry_count;
         ++entry_index) {
        const RaidDungeonParticipationEntry& entry = entries[entry_index];
        if (entry.operation < 0 ||
            entry.operation > kMaximumParticipationOperation ||
            (entry.member_count != 0u && !entry.member_user_ids) ||
            entry.member_count > static_cast<size_t>(INT_MAX) ||
            !AddRepeatedWireSize(&body_size, entry.member_count,
                                 kWireInt32Size)) {
            return false;
        }
    }

    PacketBuf* const candidate = BeginNotification(
        ENUM_NOTIPACKET_RAID_DUNGEON_PARTICIPATION_INFO);
    bool written = candidate &&
                   candidate->put_int(static_cast<int>(entry_count)) == 1;
    for (size_t entry_index = 0u; written && entry_index < entry_count;
         ++entry_index) {
        const RaidDungeonParticipationEntry& entry = entries[entry_index];
        written = candidate->put_int(entry.dungeon_id) == 1 &&
                  candidate->put_int(entry.operation) == 1 &&
                  candidate->put_int(
                      static_cast<int>(entry.member_count)) == 1;
        for (size_t member_index = 0u;
             written && member_index < entry.member_count;
             ++member_index) {
            written = candidate->put_int(
                          entry.member_user_ids[member_index]) == 1;
        }
    }
    return FinishNotification(destination, candidate, body_size, written);
}

bool BuildRaidDungeonStateNotification(
    PacketBuf& destination,
    const RaidDungeonStateEntry* states,
    size_t state_count) {
    size_t body_size = 2u * kWireInt32Size;
    if ((state_count != 0u && !states) ||
        state_count > static_cast<size_t>(INT_MAX) ||
        !AddRepeatedWireSize(&body_size, state_count,
                             2u * kWireInt32Size)) {
        return false;
    }

    PacketBuf* const candidate =
        BeginNotification(ENUM_NOTIPACKET_RAID_DUNGEON_STATE);
    bool written = candidate && candidate->put_int(0) == 1 &&
                   candidate->put_int(static_cast<int>(state_count)) == 1;
    for (size_t index = 0u; written && index < state_count; ++index) {
        written = candidate->put_int(states[index].dungeon_id) == 1 &&
                  candidate->put_int(states[index].dungeon_state) == 1;
    }
    return FinishNotification(destination, candidate, body_size, written);
}

bool BuildRaidChangeDungeonStateNotification(PacketBuf& destination,
                                             int32_t dungeon_id,
                                             int32_t dungeon_state) {
    const size_t body_size = 3u * kWireInt32Size;
    PacketBuf* const candidate = BeginNotification(
        ENUM_NOTIPACKET_RAID_CHANGE_DUNGEON_STATE);
    const bool written = candidate && candidate->put_int(dungeon_id) == 1 &&
                         candidate->put_int(0) == 1 &&
                         candidate->put_int(dungeon_state) == 1;
    return FinishNotification(destination, candidate, body_size, written);
}

bool BuildRaidStateNotification(PacketBuf& destination,
                                int32_t raid_state,
                                int32_t state_argument) {
    if (raid_state < 0 || raid_state > kMaximumRaidState) {
        return false;
    }
    const size_t body_size = 2u * kWireInt32Size;
    PacketBuf* const candidate =
        BeginNotification(ENUM_NOTIPACKET_RAID_STATE);
    const bool written = candidate && candidate->put_int(raid_state) == 1 &&
                         candidate->put_int(state_argument) == 1;
    return FinishNotification(destination, candidate, body_size, written);
}

bool BuildRaidMessageNotification(PacketBuf& destination,
                                  uint8_t message_type,
                                  const char* encoded_text,
                                  size_t encoded_length) {
    const size_t body_size = kWireByteSize + kWireInt32Size +
                             encoded_length;
    if (encoded_length > kRaidMessageMaximumByteLength ||
        (encoded_length != 0u && !encoded_text) ||
        ContainsEmbeddedNull(encoded_text, encoded_length) ||
        !BodySizeFits(body_size)) {
        return false;
    }

    PacketBuf* const candidate =
        BeginNotification(ENUM_NOTIPACKET_RAID_MESSAGE);
    bool written = candidate &&
                   candidate->put_byte(static_cast<int>(message_type)) == 1 &&
                   candidate->put_int(static_cast<int>(encoded_length)) == 1;
    if (written && encoded_length != 0u) {
        written = candidate->put_binary(
                      encoded_text, static_cast<int>(encoded_length)) == 1;
    }
    return FinishNotification(destination, candidate, body_size, written);
}

bool BuildRaidMemberStateNotification(PacketBuf& destination,
                                      uint16_t member_user_id,
                                      uint8_t member_state) {
    const size_t body_size = kWireInt16Size + kWireByteSize;
    PacketBuf* const candidate =
        BeginNotification(ENUM_NOTIPACKET_RAID_MEMBER_STATE);
    const bool written = candidate &&
                         candidate->put_short(
                             static_cast<int>(member_user_id)) == 1 &&
                         candidate->put_byte(
                             static_cast<int>(member_state)) == 1;
    return FinishNotification(destination, candidate, body_size, written);
}

bool BuildRaidSetTimerNotification(PacketBuf& destination,
                                   int32_t timer_key0,
                                   int32_t timer_key1,
                                   int32_t end_epoch_seconds,
                                   int32_t duration_seconds) {
    if (timer_key0 < 0 || timer_key1 < 0 || end_epoch_seconds <= 0 ||
        duration_seconds <= 0 || duration_seconds > end_epoch_seconds) {
        return false;
    }
    const size_t body_size = 4u * kWireInt32Size;
    PacketBuf* const candidate =
        BeginNotification(ENUM_NOTIPACKET_RAID_SET_TIMER);
    const bool written = candidate &&
                         candidate->put_int(timer_key0) == 1 &&
                         candidate->put_int(timer_key1) == 1 &&
                         candidate->put_int(end_epoch_seconds) == 1 &&
                         candidate->put_int(duration_seconds) == 1;
    return FinishNotification(destination, candidate, body_size, written);
}

bool BuildRaidRemainTimeNotification(PacketBuf& destination,
                                     uint8_t timer_type,
                                     int32_t remaining_seconds) {
    // The target multiplies by 1000 in signed 32-bit arithmetic before
    // adding timeGetTime(), so reject values that would overflow that step.
    if (remaining_seconds <= 0 ||
        remaining_seconds > INT_MAX / 1000) {
        return false;
    }
    const size_t body_size = kWireByteSize + kWireInt32Size;
    PacketBuf* const candidate =
        BeginNotification(ENUM_NOTIPACKET_RAID_REMAIN_TIME);
    const bool written = candidate &&
                         candidate->put_byte(
                             static_cast<int>(timer_type)) == 1 &&
                         candidate->put_int(remaining_seconds) == 1;
    return FinishNotification(destination, candidate, body_size, written);
}

bool BuildClearRaidBuffNotification(PacketBuf& destination,
                                    const char* first_argument_cp936,
                                    size_t first_argument_length,
                                    const char* second_argument_cp936,
                                    size_t second_argument_length) {
    const size_t body_size = 2u * kWireInt32Size +
                             first_argument_length +
                             second_argument_length;
    if (!first_argument_cp936 || !second_argument_cp936 ||
        first_argument_length == 0u || second_argument_length == 0u ||
        first_argument_length > kRaidBuffArgumentMaximumByteLength ||
        second_argument_length > kRaidBuffArgumentMaximumByteLength ||
        ContainsEmbeddedNull(first_argument_cp936, first_argument_length) ||
        ContainsEmbeddedNull(second_argument_cp936,
                             second_argument_length) ||
        !BodySizeFits(body_size)) {
        return false;
    }

    PacketBuf* const candidate =
        BeginNotification(ENUM_NOTIPACKET_CLEAR_RAID_BUFF);
    const bool written = candidate &&
                         candidate->put_int(
                             static_cast<int>(first_argument_length)) == 1 &&
                         candidate->put_str(
                             first_argument_cp936,
                             static_cast<int>(first_argument_length)) == 1 &&
                         candidate->put_int(
                             static_cast<int>(second_argument_length)) == 1 &&
                         candidate->put_str(
                             second_argument_cp936,
                             static_cast<int>(second_argument_length)) == 1;
    return FinishNotification(destination, candidate, body_size, written);
}

}  // namespace raid
