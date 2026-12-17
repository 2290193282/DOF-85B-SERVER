#include "old_game/player/session/request_exit_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <new>

namespace request_exit_notification_protocol {
namespace {

enum {
    kBodyBytes = 2,
    kMaximumReasonType = 1,
};

static_assert(ENUM_NOTIPACKET_REQUEST_EXIT == 233,
              "request-exit notification id changed");

}  // namespace

// CLIENT_IDA_EVIDENCE: HandleNotiRequestExit @0x00B451E0 reads exactly two
// bytes.  The old message string and trailing flag are not target fields.
bool BuildRequestExitNotification(PacketBuf& destination,
                                  uint8_t reason_type,
                                  uint8_t exit_code) {
    if (reason_type > kMaximumReasonType) {
        return false;
    }
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built =
        candidate->clear() != 0 &&
        candidate->put_header(ENUM_PACKETCLASS_NOTIPACKET,
                              ENUM_NOTIPACKET_REQUEST_EXIT) == 1 &&
        candidate->put_byte(static_cast<int>(reason_type)) == 1 &&
        candidate->put_byte(static_cast<int>(exit_code)) == 1 &&
        candidate->get_index() == PacketBuf::PACKET_HEADER_SIZE + kBodyBytes &&
        candidate->getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
        candidate->finalize(true) != 0 && candidate->is_finallized() &&
        candidate->getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
    if (built) {
        destination.clear();
        destination.copy(*candidate);
    }
    delete candidate;
    return built && destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace request_exit_notification_protocol
