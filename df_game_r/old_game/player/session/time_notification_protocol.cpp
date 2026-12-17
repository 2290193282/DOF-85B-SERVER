#include "old_game/player/session/time_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace session_time {
namespace {

static_assert(ENUM_NOTIPACKET_TIME_SYNC == 303,
              "TIME_SYNC notification id changed");
static_assert(ENUM_NOTIPACKET_PC_ROOM_PLAY_TIME == 425,
              "PC_ROOM_PLAY_TIME notification id changed");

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

// CLIENT_IDA_EVIDENCE: registered NOTI303 handler VA 0x00B45750 calls
// Packet_ReadInt16 twice and returns immediately after the second read.
bool BuildTimeSyncNotification(PacketGuard& destination,
                               uint16_t first_time_value,
                               uint16_t second_time_value) {
    if (!destination.get()) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_TIME_SYNC) != 1 ||
        scratch.put_short(first_time_value) != 1 ||
        scratch.put_short(second_time_value) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: registered NOTI425 handler VA 0x00B66EE0 reaches no
// Packet_Read* call; it only dispatches local UI event resource 0x5C.
bool BuildPcRoomPlayTimeNotification(PacketGuard& destination) {
    if (!destination.get()) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_PC_ROOM_PLAY_TIME) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace session_time
