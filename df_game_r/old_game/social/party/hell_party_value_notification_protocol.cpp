#include "old_game/social/party/hell_party_value_notification_protocol.h"

#include <new>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace hell_party_value_notification_protocol {
namespace {

enum { kHellPartyValueBodyBytes = 4 };

static_assert(ENUM_NOTIPACKET_HELLPARTY_VALUE == 207,
              "hell-party value notification id changed");
static_assert(sizeof(int32_t) == 4,
              "hell-party value notification requires a 32-bit field");

bool FinalizeCandidate(PacketBuf& candidate) {
    return candidate.get_index() ==
               PacketBuf::PACKET_HEADER_SIZE + kHellPartyValueBodyBytes &&
           candidate.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           candidate.finalize(true) != 0 && candidate.is_finallized() &&
           candidate.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool CommitCandidate(PacketGuard& destination, const PacketBuf& candidate) {
    if (!destination.get()) {
        return false;
    }
    destination.clear();
    destination.get()->copy(candidate);
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace

bool ComputeHellPartyProgressPercent(float accumulated_value,
                                     int maximum_value,
                                     int32_t* percentage_out) {
    if (!percentage_out || maximum_value <= 0 ||
        !(accumulated_value >= 0.0f) ||
        accumulated_value > static_cast<float>(maximum_value)) {
        return false;
    }

    const int32_t percentage = static_cast<int32_t>(
        static_cast<long double>(accumulated_value) * 100.0L /
        static_cast<long double>(maximum_value));
    if (percentage < kMinimumProgressPercent ||
        percentage > kMaximumProgressPercent) {
        return false;
    }

    *percentage_out = percentage;
    return true;
}

// CLIENT_IDA_EVIDENCE: registered NOTI207 handler VA 0x00B32D30
// (HandleNotiHellPartyValue) performs exactly one Packet_ReadInt32 at
// 0x00B32D42.  It publishes that value as the guarded hell-party progress
// percentage and performs no conditional or trailing packet read.
bool BuildHellPartyValueNotification(PacketGuard& destination,
                                     float accumulated_value,
                                     int maximum_value) {
    if (!destination.get()) {
        return false;
    }

    int32_t percentage = 0;
    if (!ComputeHellPartyProgressPercent(
            accumulated_value, maximum_value, &percentage)) {
        return false;
    }

    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built =
        candidate->clear() != 0 &&
        candidate->put_header(ENUM_PACKETCLASS_NOTIPACKET,
                              ENUM_NOTIPACKET_HELLPARTY_VALUE) == 1 &&
        candidate->put_int(static_cast<int>(percentage)) == 1 &&
        FinalizeCandidate(*candidate);
    const bool committed = built && CommitCandidate(destination, *candidate);
    delete candidate;
    return committed;
}

}  // namespace hell_party_value_notification_protocol
