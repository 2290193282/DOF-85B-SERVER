#include "old_game/dungeon/raid/raid_reward_packet_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <limits.h>
#include <new>

namespace raid_reward_protocol {
namespace {

enum {
    kPacketIntegrityReserveBytes = 4,
    kInt32WireBytes = 4,
    kRaidEntryCostRecordWireBytes = 10,
    kRaidRewardListRecordWireBytes = 15,
};

static_assert(sizeof(int) == 4, "PacketBuf i32 writer requires 32-bit int");
static_assert(ENUM_CMDPACKET_RAID_ENTRY_COST_INFO == 659,
              "RAID_ENTRY_COST_INFO command id changed");
static_assert(ENUM_CMDPACKET_RAID_MOVIE_SKIP == 660,
              "RAID_MOVIE_SKIP command id changed");
static_assert(ENUM_CMDPACKET_SELECT_RAID_REWARD_CARD == 661,
              "SELECT_RAID_REWARD_CARD command id changed");
static_assert(ENUM_NOTIPACKET_RAID_ENTRY_COST_INFO == 597,
              "RAID_ENTRY_COST_INFO notification id changed");
static_assert(ENUM_NOTIPACKET_RAID_MOVIE_SKIP == 598,
              "RAID_MOVIE_SKIP notification id changed");
static_assert(ENUM_NOTIPACKET_RAID_REWARD_LIST == 599,
              "RAID_REWARD_LIST notification id changed");
static_assert(ENUM_NOTIPACKET_RAID_RESULT == 600,
              "RAID_RESULT notification id changed");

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

bool BeginPacket(PacketBuf& candidate,
                 int packet_class,
                 int packet_id,
                 size_t body_size) {
    return body_size <= MaximumBodySize() && candidate.clear() != 0 &&
           candidate.put_header(packet_class, packet_id) == 1;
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
    if (!candidate ||
        destination.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.copy(*candidate);
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

PacketBuf* AllocateCandidate() {
    return new (std::nothrow) PacketBuf;
}

bool IsRecognizedRewardCardFailureDetail(uint8_t detail) {
    return detail == 3u || detail == 8u || detail == 18u || detail == 19u ||
           detail == 21u || detail == 22u;
}

bool BuildCommonRaidCommandResponse(PacketBuf& destination,
                                    int command_id,
                                    bool success,
                                    uint8_t framework_error_code) {
    if ((success && framework_error_code != 0u) ||
        (!success && framework_error_code == 0u)) {
        return false;
    }

    const size_t body_size = success ? 1u : 2u;
    PacketBuf* const candidate = AllocateCandidate();
    if (!candidate) {
        return false;
    }
    const bool built =
        BeginPacket(*candidate,
                    ENUM_PACKETCLASS_CMDPACKET,
                    command_id,
                    body_size) &&
        candidate->put_byte(success ? 1 : 0) == 1 &&
        (success || candidate->put_byte(framework_error_code) == 1) &&
        FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(destination, candidate);
    delete candidate;
    return committed;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: writer 0x00695850 emits mode 1 at 0x006959C9;
// writer 0x009BDFA0 emits mode 0 at 0x009BDFE6.  Both finalize immediately.
bool ReadRaidEntryCostInfoRequest(PacketBuf& packet,
                                  RaidEntryCostInfoRequest* request) {
    if (!request) {
        return false;
    }
    unsigned char request_mode = 0xFFu;
    if (packet.get_byte(request_mode) != 1 ||
        !packet.is_business_read_complete() || request_mode > 1u) {
        return false;
    }
    RaidEntryCostInfoRequest decoded;
    decoded.request_mode = static_cast<uint8_t>(request_mode);
    *request = decoded;
    return true;
}

// CLIENT_IDA_EVIDENCE: writer 0x0054B7B0 emits state 1 and writer
// 0x0054B7F0 emits state 0.  Both bodies end after the single byte.
bool ReadRaidMovieSkipRequest(PacketBuf& packet,
                              RaidMovieSkipRequest* request) {
    if (!request) {
        return false;
    }
    unsigned char movie_state = 0xFFu;
    if (packet.get_byte(movie_state) != 1 ||
        !packet.is_business_read_complete() || movie_state > 1u) {
        return false;
    }
    RaidMovieSkipRequest decoded;
    decoded.movie_state = static_cast<uint8_t>(movie_state);
    *request = decoded;
    return true;
}

// CLIENT_IDA_EVIDENCE: writer 0x00559730 emits operation codes 1, 0 and
// optionally 2; every operation is followed by the same u8 card index.  Its
// callers 0x005599D0/0x00559B60 obtain that index from four UI entries.
bool ReadRaidRewardCardSelectionRequest(
    PacketBuf& packet,
    RaidRewardCardSelectionRequest* request) {
    if (!request) {
        return false;
    }
    unsigned char operation_code = 0xFFu;
    unsigned char card_index = 0xFFu;
    if (packet.get_byte(operation_code) != 1 ||
        packet.get_byte(card_index) != 1 ||
        !packet.is_business_read_complete() || operation_code > 2u || card_index > 3u) {
        return false;
    }
    RaidRewardCardSelectionRequest decoded;
    decoded.operation_code = static_cast<uint8_t>(operation_code);
    decoded.card_index = static_cast<uint8_t>(card_index);
    *request = decoded;
    return true;
}

// CLIENT_IDA_EVIDENCE: CMD659 and CMD660 share the one-byte client handler at
// 0x0198F4D0.  The common parser consumes success and failure error_code;
// neither command has a packet-specific response tail.
bool BuildRaidEntryCostInfoResponse(PacketBuf& destination,
                                    bool success,
                                    uint8_t framework_error_code) {
    return BuildCommonRaidCommandResponse(
        destination,
        ENUM_CMDPACKET_RAID_ENTRY_COST_INFO,
        success,
        framework_error_code);
}

bool BuildRaidMovieSkipResponse(PacketBuf& destination,
                                bool success,
                                uint8_t framework_error_code) {
    return BuildCommonRaidCommandResponse(
        destination,
        ENUM_CMDPACKET_RAID_MOVIE_SKIP,
        success,
        framework_error_code);
}

// CLIENT_IDA_EVIDENCE: handler 0x00B06410 reads no success tail.  On failure
// the common parser has already supplied framework_error_code, after which the
// handler reads one additional u8 packet_error_detail.
bool BuildSelectRaidRewardCardResponse(PacketBuf& destination,
                                       bool success,
                                       uint8_t framework_error_code,
                                       uint8_t packet_error_detail) {
    if ((success &&
         (framework_error_code != 0u || packet_error_detail != 0u)) ||
        (!success &&
         (framework_error_code == 0u ||
          !IsRecognizedRewardCardFailureDetail(packet_error_detail)))) {
        return false;
    }

    const size_t body_size = success ? 1u : 3u;
    PacketBuf* const candidate = AllocateCandidate();
    if (!candidate) {
        return false;
    }
    const bool built =
        BeginPacket(*candidate,
                    ENUM_PACKETCLASS_CMDPACKET,
                    ENUM_CMDPACKET_SELECT_RAID_REWARD_CARD,
                    body_size) &&
        candidate->put_byte(success ? 1 : 0) == 1 &&
        (success ||
         (candidate->put_byte(framework_error_code) == 1 &&
          candidate->put_byte(packet_error_detail) == 1)) &&
        FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(destination, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: NOTI597 handler 0x00B44250 reads i32 count followed
// by count * {u16, i32, i32}, with no later Packet_Read call.
bool BuildRaidEntryCostInfoNotification(
    PacketBuf& destination,
    const RaidEntryCostInfoEntry* entries,
    size_t entry_count) {
    size_t body_size = kInt32WireBytes;
    if (entry_count > static_cast<size_t>(INT_MAX) ||
        (entry_count != 0u && !entries) ||
        entry_count > MaximumBodySize() / kRaidEntryCostRecordWireBytes ||
        !AddBodyBytes(&body_size,
                      entry_count * kRaidEntryCostRecordWireBytes)) {
        return false;
    }

    PacketBuf* const candidate = AllocateCandidate();
    if (!candidate) {
        return false;
    }
    bool built =
        BeginPacket(*candidate,
                    ENUM_PACKETCLASS_NOTIPACKET,
                    ENUM_NOTIPACKET_RAID_ENTRY_COST_INFO,
                    body_size) &&
        candidate->put_int(static_cast<int>(entry_count)) == 1;
    for (size_t index = 0u; built && index < entry_count; ++index) {
        built = candidate->put_short(
                    static_cast<int>(entries[index].member_key)) == 1 &&
                candidate->put_int(
                    static_cast<int>(entries[index].value_02)) == 1 &&
                candidate->put_int(
                    static_cast<int>(entries[index].value_06)) == 1;
    }
    if (built) {
        built = FinalizeCandidate(*candidate, body_size);
    }
    const bool committed = built && CommitCandidate(destination, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: NOTI598 handler 0x00B4E7C0 contains no Packet_Read
// call.  The target packet-specific body is empty; the 86JP two-u32 writer is
// intentionally not reused.
bool BuildRaidMovieSkipNotification(PacketBuf& destination) {
    PacketBuf* const candidate = AllocateCandidate();
    if (!candidate) {
        return false;
    }
    const bool built =
        BeginPacket(*candidate,
                    ENUM_PACKETCLASS_NOTIPACKET,
                    ENUM_NOTIPACKET_RAID_MOVIE_SKIP,
                    0u) &&
        FinalizeCandidate(*candidate, 0u);
    const bool committed = built && CommitCandidate(destination, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: NOTI599 handler 0x00B62CB0 reads two i32 prefix
// fields followed by count * {u16,u8,i32,i32,i32}; no tail field is read.
bool BuildRaidRewardListNotification(
    PacketBuf& destination,
    int32_t list_type,
    const RaidRewardListEntry* entries,
    size_t entry_count) {
    size_t body_size = 2u * kInt32WireBytes;
    if (entry_count > static_cast<size_t>(INT_MAX) ||
        (entry_count != 0u && !entries) ||
        entry_count > MaximumBodySize() / kRaidRewardListRecordWireBytes ||
        !AddBodyBytes(&body_size,
                      entry_count * kRaidRewardListRecordWireBytes)) {
        return false;
    }

    PacketBuf* const candidate = AllocateCandidate();
    if (!candidate) {
        return false;
    }
    bool built =
        BeginPacket(*candidate,
                    ENUM_PACKETCLASS_NOTIPACKET,
                    ENUM_NOTIPACKET_RAID_REWARD_LIST,
                    body_size) &&
        candidate->put_int(static_cast<int>(list_type)) == 1 &&
        candidate->put_int(static_cast<int>(entry_count)) == 1;
    for (size_t index = 0u; built && index < entry_count; ++index) {
        built = candidate->put_short(
                    static_cast<int>(entries[index].member_key)) == 1 &&
                candidate->put_byte(
                    static_cast<int>(entries[index].card_index)) == 1 &&
                candidate->put_int(
                    static_cast<int>(entries[index].value_03)) == 1 &&
                candidate->put_int(
                    static_cast<int>(entries[index].value_07)) == 1 &&
                candidate->put_int(
                    static_cast<int>(entries[index].value_0b)) == 1;
    }
    if (built) {
        built = FinalizeCandidate(*candidate, body_size);
    }
    const bool committed = built && CommitCandidate(destination, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: NOTI600 handler 0x00B56D10 performs exactly five
// consecutive i32 reads.  It does not consume the extra reward-option byte
// present in the 86JP reference writer.
bool BuildRaidResultNotification(PacketBuf& destination,
                                 int32_t result_type,
                                 int32_t result_variant,
                                 int32_t value_08,
                                 int32_t value_0c,
                                 int32_t value_10) {
    if (result_type < 0 || result_type > 3) {
        return false;
    }
    const size_t body_size = 5u * kInt32WireBytes;
    PacketBuf* const candidate = AllocateCandidate();
    if (!candidate) {
        return false;
    }
    const bool built =
        BeginPacket(*candidate,
                    ENUM_PACKETCLASS_NOTIPACKET,
                    ENUM_NOTIPACKET_RAID_RESULT,
                    body_size) &&
        candidate->put_int(static_cast<int>(result_type)) == 1 &&
        candidate->put_int(static_cast<int>(result_variant)) == 1 &&
        candidate->put_int(static_cast<int>(value_08)) == 1 &&
        candidate->put_int(static_cast<int>(value_0c)) == 1 &&
        candidate->put_int(static_cast<int>(value_10)) == 1 &&
        FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(destination, candidate);
    delete candidate;
    return committed;
}

}  // namespace raid_reward_protocol
