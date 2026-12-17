#include "old_game/player/session/anti_addiction_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace anti_addiction {
namespace {

static_assert(ENUM_NOTIPACKET_AA_STARTINFO == 165,
              "AA_STARTINFO notification id changed");
static_assert(ENUM_NOTIPACKET_AA_TIME == 166,
              "AA_TIME notification id changed");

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

// CLIENT_IDA_EVIDENCE: registered NOTI165 handler VA 0x00B4AAB0 reads
// start_status with Packet_ReadByte at 0x00B4AADA and time_tier with
// Packet_ReadByte at 0x00B4AAE8.  No later instruction consumes packet data.
bool BuildStartInfoNotification(PacketGuard& destination,
                                uint8_t start_status,
                                uint8_t time_tier) {
    if (!destination.get()) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_AA_STARTINFO) != 1 ||
        scratch.put_byte(start_status) != 1 ||
        scratch.put_byte(time_tier) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: registered NOTI166 handler VA 0x00B4AC60 performs its
// sole Packet_ReadByte at 0x00B4AC83.  Its debug format still contains two %d
// placeholders, but only this one byte is read and used by the client.
bool BuildTimeNotification(PacketGuard& destination, uint8_t time_tier) {
    if (!destination.get()) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_AA_TIME) != 1 ||
        scratch.put_byte(time_tier) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace anti_addiction
