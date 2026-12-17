#include "old_game/pvp/battlefield/battle_lifecycle_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <stddef.h>

namespace battle_lifecycle_notification_protocol {
namespace {

static_assert(ENUM_NOTIPACKET_END_ASSAULT == 132,
              "END_ASSAULT notification id changed");
static_assert(ENUM_NOTIPACKET_POWER_WAR_START == 159,
              "POWER_WAR_START notification id changed");

bool HasWriteCapacity(PacketBuf& packet, size_t byte_count) {
    const int index = packet.get_index();
    return index >= 0 && index <= PacketBuf::PACKET_BUFFER_LIMIT &&
           byte_count <= static_cast<size_t>(
                             PacketBuf::PACKET_BUFFER_LIMIT - index);
}

bool BeginNotification(PacketBuf& packet, int packet_id) {
    packet.clear();
    return packet.put_header(ENUM_PACKETCLASS_NOTIPACKET, packet_id) == 1;
}

bool FinalizeNotification(PacketBuf& destination, PacketBuf& scratch) {
    if (scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }

    // The caller-visible packet changes only after the complete scratch frame
    // has been finalized successfully.
    destination.clear();
    destination.copy(scratch);
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: NOTI132's registered handler performs runtime state/UI
// work only and reaches no packet reader; its packet-specific body is empty.
bool AppendEndAssaultNotificationBody(PacketBuf& packet) {
    return HasWriteCapacity(packet, 0u);
}

bool BuildEndAssaultNotification(PacketBuf& packet) {
    PacketBuf scratch;
    if (!BeginNotification(scratch, ENUM_NOTIPACKET_END_ASSAULT) ||
        !AppendEndAssaultNotificationBody(scratch)) {
        return false;
    }
    return FinalizeNotification(packet, scratch);
}

// CLIENT_IDA_EVIDENCE: NOTI159's registered thunk and complete implementation
// have no packet/stream argument and call no packet reader; the body is empty.
bool AppendPowerWarStartNotificationBody(PacketBuf& packet) {
    return HasWriteCapacity(packet, 0u);
}

bool BuildPowerWarStartNotification(PacketBuf& packet) {
    PacketBuf scratch;
    if (!BeginNotification(scratch, ENUM_NOTIPACKET_POWER_WAR_START) ||
        !AppendPowerWarStartNotificationBody(scratch)) {
        return false;
    }
    return FinalizeNotification(packet, scratch);
}

}  // namespace battle_lifecycle_notification_protocol
