#include "old_game/dungeon/progress/dragon_channel_buff_notification_protocol.h"

#include <limits.h>
#include <string.h>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace dragon_channel_buff_notification_protocol {
namespace {

enum { kMaximumMessageBytes = 63 };

static_assert(ENUM_NOTIPACKET_DRAGON_DUNGEON_CHANNEL_BUFF_INFO == 845,
              "DRAGON_DUNGEON_CHANNEL_BUFF_INFO notification id changed");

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

// CLIENT_IDA_EVIDENCE: HandleNotiDragonDungeonChannelBuffInfo @ 0x00B56BE0
// reads i32, i32, then one length-prefixed encoded string into wchar_t[64].
bool BuildDragonDungeonChannelBuffInfoNotification(
    PacketGuard& destination,
    int32_t value_i32_0,
    int32_t value_i32_1,
    const char* message_cp936,
    size_t message_length) {
    if (!destination.get() || !message_cp936 || message_length == 0u ||
        message_length > kMaximumMessageBytes ||
        message_length > static_cast<size_t>(INT_MAX) ||
        memchr(message_cp936, '\0', message_length) != 0) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (scratch.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_DRAGON_DUNGEON_CHANNEL_BUFF_INFO) != 1 ||
        scratch.put_int(static_cast<int>(value_i32_0)) != 1 ||
        scratch.put_int(static_cast<int>(value_i32_1)) != 1 ||
        scratch.put_int(static_cast<int>(message_length)) != 1 ||
        scratch.put_binary(message_cp936,
                           static_cast<int>(message_length)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace dragon_channel_buff_notification_protocol
