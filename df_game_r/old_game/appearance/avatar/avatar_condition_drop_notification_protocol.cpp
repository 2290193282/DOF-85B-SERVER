#include "old_game/appearance/avatar/avatar_condition_drop_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace appearance {

// CLIENT_IDA_EVIDENCE: HandleNotiEquipAvatarConditionDropInfo @ 0x00B469F0
// consumes exactly one i32.  -1 disables the client condition-drop view;
// every other value enables it before the panel refreshes.
bool BuildEquipAvatarConditionDropInfoNotification(
    PacketGuard& destination,
    int32_t condition_drop_index) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_EQUIP_AVATAR_CONDITION_DROP_INFO) != 1 ||
        scratch.put_int(condition_drop_index) != 1 ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace appearance
