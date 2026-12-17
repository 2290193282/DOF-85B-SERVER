#include "old_game/dungeon/instance/dungeon_system_message_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace dungeon_system_message_protocol {

static_assert(ENUM_NOTIPACKET_DUNGEON_SYSTEM_MESSAGE == 530,
              "DUNGEON_SYSTEM_MESSAGE notification id changed");

// CLIENT_IDA_EVIDENCE: handler 0x00B2F900 reads one u8 and stops.
bool BuildDungeonSystemMessageNotification(PacketGuard& destination,
                                           uint8_t message_state) {
    if (!destination.get()) return false;
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_DUNGEON_SYSTEM_MESSAGE) != 1 ||
        scratch.put_byte(static_cast<int>(message_state)) != 1 ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace dungeon_system_message_protocol
