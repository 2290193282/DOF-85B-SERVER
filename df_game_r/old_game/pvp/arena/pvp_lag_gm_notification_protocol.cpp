#include "old_game/pvp/arena/pvp_lag_gm_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <new>
#include <stddef.h>

namespace pvp {
namespace arena {
namespace {

enum {
    kPacketIntegrityReserveBytes = 4,
    kPvpLagUserPenaltyBaseBytes = 3,
    kPvpLagUserPenaltyOptionalBytes = 4,
    kGmPvpMatchingRatingBytes = 2,
};

bool HasNotificationBodyCapacity(size_t body_size) {
    const size_t maximum_body_size = static_cast<size_t>(
        PacketBuf::PACKET_BUFFER_LIMIT - PacketBuf::PACKET_HEADER_SIZE -
        kPacketIntegrityReserveBytes);
    return body_size <= maximum_body_size;
}

bool FinalizeCandidate(PacketBuf& candidate, size_t expected_body_size) {
    if (candidate.get_index() !=
            PacketBuf::PACKET_HEADER_SIZE +
                static_cast<int>(expected_body_size) ||
        candidate.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        candidate.finalize(true) == 0 || !candidate.is_finallized() ||
        candidate.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    return true;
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

bool BeginNotification(PacketBuf& candidate, int packet_id,
                       size_t body_size) {
    return HasNotificationBodyCapacity(body_size) &&
           candidate.clear() != 0 &&
           candidate.put_header(ENUM_PACKETCLASS_NOTIPACKET, packet_id) == 1;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: registered target NOTI418 consumes no notification
// body.  Its five-instruction handler starts empty CMD482 and tail-jumps to
// the common client finalizer; that client action is not a server writer field.
bool BuildVerifyPvpLagUserNotification(PacketBuf& packet) {
    const size_t body_size = 0u;
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }

    const bool built =
        BeginNotification(*candidate,
                          ENUM_NOTIPACKET_VERIFY_PVP_LAG_USER,
                          body_size) &&
        FinalizeCandidate(*candidate, body_size);
    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: registered target NOTI419 reads u8, u16, and one i32
// only when an external state/feature gate is active.  The explicit caller
// boolean controls that wire branch without inventing a lag-penalty owner.
bool BuildPvpLagUserPenaltyNotification(
    PacketBuf& packet,
    uint8_t wire_byte_0,
    uint16_t wire_short_1,
    bool optional_value_gate_enabled,
    int32_t wire_optional_int_2) {
    const size_t body_size = static_cast<size_t>(
        kPvpLagUserPenaltyBaseBytes +
        (optional_value_gate_enabled ? kPvpLagUserPenaltyOptionalBytes : 0));
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }

    bool built = BeginNotification(
        *candidate, ENUM_NOTIPACKET_PVP_LAG_USER_PENALTY, body_size);
    if (built) {
        built = candidate->put_byte(static_cast<int>(wire_byte_0)) == 1 &&
                candidate->put_short(static_cast<int>(wire_short_1)) == 1;
    }
    if (built && optional_value_gate_enabled) {
        built = candidate->put_int(
                    static_cast<int>(wire_optional_int_2)) == 1;
    }
    if (built) {
        built = FinalizeCandidate(*candidate, body_size);
    }

    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

// CLIENT_IDA_EVIDENCE: registered target NOTI502 reads exactly one u16 and
// performs no later Packet_Read operation in its handler.
bool BuildGmPvpMatchingRatingNotification(PacketBuf& packet,
                                          uint16_t matching_rating) {
    const size_t body_size = static_cast<size_t>(kGmPvpMatchingRatingBytes);
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }

    bool built = BeginNotification(
        *candidate, ENUM_NOTIPACKET_GM_PVP_MATCHING_RATING, body_size);
    if (built) {
        built = candidate->put_short(static_cast<int>(matching_rating)) == 1;
    }
    if (built) {
        built = FinalizeCandidate(*candidate, body_size);
    }

    const bool committed = built && CommitCandidate(packet, candidate);
    delete candidate;
    return committed;
}

}  // namespace arena
}  // namespace pvp
