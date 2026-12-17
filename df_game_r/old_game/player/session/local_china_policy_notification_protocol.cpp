#include "old_game/player/session/local_china_policy_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace local_china_policy {
namespace {

static_assert(ENUM_NOTIPACKET_PUNISH_END_TIME == 222,
              "PUNISH_END_TIME notification id changed");
static_assert(ENUM_NOTIPACKET_LOCK_IN_SERIA_ROOM_MESSAGE == 232,
              "LOCK_IN_SERIA_ROOM_MESSAGE notification id changed");
static_assert(ENUM_NOTIPACKET_LIMIT_IPGNO == 649,
              "LIMIT_IPGNO notification id changed");
static_assert(ENUM_NOTIPACKET_PUNISH_CHATTING == 661,
              "PUNISH_CHATTING notification id changed");

bool FinalizeAndCommit(PacketGuard& destination, PacketGuard& scratch) {
    if (!destination.get() || !scratch.get() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: HandlePunishEndTimeNotification @ 0x00B46FC0 reads
// two i32, three u16 and one u8 in this order.  The handler exposes a
// presentation row but does not prove stable server-side meanings, so the
// transport intentionally keeps neutral field names.
bool BuildPunishEndTimeNotification(
    PacketGuard& destination,
    const PunishEndTimeNotification& notification) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_PUNISH_END_TIME) != 1 ||
        scratch.put_int(notification.value_i32_0) != 1 ||
        scratch.put_int(notification.value_i32_1) != 1 ||
        scratch.put_short(static_cast<int>(notification.value_u16_0)) != 1 ||
        scratch.put_short(static_cast<int>(notification.value_u16_1)) != 1 ||
        scratch.put_short(static_cast<int>(notification.value_u16_2)) != 1 ||
        scratch.put_byte(static_cast<int>(notification.state_flag)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: registered handler 0x00B66460 has no Packet_Read call;
// it only displays the local lock-in-Seria-room message.
bool BuildLockInSeriaRoomMessageNotification(PacketGuard& destination) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_LOCK_IN_SERIA_ROOM_MESSAGE) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: handler 0x00B67480 reads u8 count and count i32
// values, then returns at the exact tail.
bool BuildLimitIpgnoNotification(PacketGuard& destination,
                                 const int32_t* values,
                                 size_t value_count) {
    if (!destination.get() || value_count > 0xffu ||
        (value_count != 0u && !values)) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_LIMIT_IPGNO) != 1 ||
        scratch.put_byte(static_cast<int>(value_count)) != 1) {
        return false;
    }
    for (size_t index = 0u; index < value_count; ++index) {
        if (scratch.put_int(values[index]) != 1) return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: handler 0x00B45720 reads one i32 and stops.
bool BuildPunishChattingNotification(PacketGuard& destination,
                                     int32_t punishment_value) {
    if (!destination.get()) return false;
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_PUNISH_CHATTING) != 1 ||
        scratch.put_int(punishment_value) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace local_china_policy
