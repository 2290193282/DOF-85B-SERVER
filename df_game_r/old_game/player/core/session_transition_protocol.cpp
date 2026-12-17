#include "old_game/player/core/session_transition_protocol.h"

#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace session_transition_protocol {
namespace {

bool IsAtPacketEnd(PacketBuf& packet) {
    return packet.is_business_read_complete();
}

bool FinishPacket(PacketGuard& packet) {
    if (!packet.get() || packet.getLastError()) {
        return false;
    }
    return packet.finalize(true) != 0 && packet.is_finallized() &&
           !packet.getLastError();
}

}  // namespace

bool ReadExitRequest(PacketBuf& packet, uint8_t* login_out_state) {
    if (!login_out_state) {
        return false;
    }

    const int request_start = packet.get_index();
    unsigned char value = 0;
    if (packet.get_byte(value) != 1 || !IsAtPacketEnd(packet)) {
        packet.set_index(request_start);
        return false;
    }

    *login_out_state = value;
    return true;
}

bool ReadReturnSelectCharacterRequest(PacketBuf& packet) {
    return IsAtPacketEnd(packet);
}

bool BuildCommandSuccess(PacketGuard& packet, ENUM_CMDPACKET command) {
    packet.clear();
    packet.put_header(ENUM_PACKETCLASS_CMDPACKET, command);
    packet.put_byte(1);
    return FinishPacket(packet);
}

bool BuildCommandFailure(PacketGuard& packet,
                         ENUM_CMDPACKET command,
                         uint8_t error_code) {
    packet.clear();
    packet.put_header(ENUM_PACKETCLASS_CMDPACKET, command);
    packet.put_byte(0);
    packet.put_byte(error_code);
    return FinishPacket(packet);
}

bool BuildUserStateNotification(PacketGuard& packet,
                                const UserStateEntry* entries,
                                size_t entry_count) {
    if (entry_count > 0xffu || (entry_count != 0u && !entries)) {
        return false;
    }

    packet.clear();
    packet.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                      ENUM_NOTIPACKET_USER_STATE);
    packet.put_byte(static_cast<uint8_t>(entry_count));
    for (size_t index = 0; index < entry_count; ++index) {
        packet.put_short(entries[index].unique_id);
        packet.put_byte(entries[index].state);
    }
    return FinishPacket(packet);
}

bool BuildUserLeaveNotification(PacketGuard& packet, uint16_t unique_id) {
    if (!packet.get()) {
        return false;
    }
    packet.clear();
    return packet.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                             ENUM_NOTIPACKET_USER_LEAVE) == 1 &&
           packet.put_short(unique_id) == 1 && FinishPacket(packet);
}

}  // namespace session_transition_protocol
