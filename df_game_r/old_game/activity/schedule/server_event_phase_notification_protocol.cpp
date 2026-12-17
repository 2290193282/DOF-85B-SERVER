#include "old_game/activity/schedule/server_event_phase_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <new>

namespace server_event_phase_notification_protocol {
namespace {

enum { kBodySize = 3 };

static_assert(ENUM_NOTIPACKET_SERVER_EVENT_PHASE == 187,
              "server-event phase notification id changed");

bool FinalizeAndCommit(PacketBuf& destination, PacketBuf* candidate) {
    if (!candidate ||
        candidate->get_index() != PacketBuf::PACKET_HEADER_SIZE + kBodySize ||
        candidate->getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        candidate->finalize(true) == 0 || !candidate->is_finallized() ||
        candidate->getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.clear();
    destination.copy(*candidate);
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: registered NOTI187 handler VA 0x00B44DD0 performs
// exactly three sequential Packet_ReadByte calls at 0x00B44DDA, 0x00B44DE5,
// and 0x00B44DF0, then returns without another packet read.
bool BuildServerEventPhaseNotification(
    PacketBuf& destination,
    const ServerEventPhaseFields& fields) {
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built =
        candidate->clear() != 0 &&
        candidate->put_header(ENUM_PACKETCLASS_NOTIPACKET,
                              ENUM_NOTIPACKET_SERVER_EVENT_PHASE) == 1 &&
        candidate->put_byte(static_cast<int>(fields.phase_field_0)) == 1 &&
        candidate->put_byte(static_cast<int>(fields.phase_field_1)) == 1 &&
        candidate->put_byte(static_cast<int>(fields.phase_field_2)) == 1 &&
        FinalizeAndCommit(destination, candidate);
    delete candidate;
    return built;
}

}  // namespace server_event_phase_notification_protocol
