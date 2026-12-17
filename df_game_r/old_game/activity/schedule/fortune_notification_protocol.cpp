#include "old_game/activity/schedule/fortune_notification_protocol.h"

#include <limits.h>
#include <string.h>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace fortune_notification_protocol {
namespace {

enum { kMaximumCharacterNameBytes = 255 };

static_assert(ENUM_NOTIPACKET_FORTUNE_DATA == 858,
              "FORTUNE_DATA notification id changed");
static_assert(ENUM_NOTIPACKET_FORTUNE_BROADCAST == 859,
              "FORTUNE_BROADCAST notification id changed");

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

// CLIENT_IDA_EVIDENCE: HandleFortuneDataNotification @ 0x006C6670 reads
// three u16 followed by four u8 and performs no later packet read.
bool BuildFortuneDataNotification(
    PacketGuard& destination,
    const FortuneDataNotification& notification) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_FORTUNE_DATA) != 1 ||
        scratch.put_short(static_cast<int>(notification.value_u16_0)) != 1 ||
        scratch.put_short(static_cast<int>(notification.value_u16_1)) != 1 ||
        scratch.put_short(static_cast<int>(notification.value_u16_2)) != 1 ||
        scratch.put_byte(static_cast<int>(notification.value_u8_0)) != 1 ||
        scratch.put_byte(static_cast<int>(notification.value_u8_1)) != 1 ||
        scratch.put_byte(static_cast<int>(notification.value_u8_2)) != 1 ||
        scratch.put_byte(static_cast<int>(notification.value_u8_3)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleFortuneBroadcastNotification @ 0x006C5EC0
// reads an LP encoded name, three u16, then one u8 and stops.
bool BuildFortuneBroadcastNotification(PacketGuard& destination,
                                       const char* character_name_cp936,
                                       size_t character_name_length,
                                       uint16_t value_u16_0,
                                       uint16_t value_u16_1,
                                       uint16_t value_u16_2,
                                       uint8_t value_u8_0) {
    if (!destination.get() || !character_name_cp936 ||
        character_name_length == 0u ||
        character_name_length > kMaximumCharacterNameBytes ||
        character_name_length > static_cast<size_t>(INT_MAX) ||
        memchr(character_name_cp936, '\0', character_name_length) != 0) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_FORTUNE_BROADCAST) != 1 ||
        scratch.put_int(static_cast<int>(character_name_length)) != 1 ||
        scratch.put_binary(character_name_cp936,
                           static_cast<int>(character_name_length)) != 1 ||
        scratch.put_short(static_cast<int>(value_u16_0)) != 1 ||
        scratch.put_short(static_cast<int>(value_u16_1)) != 1 ||
        scratch.put_short(static_cast<int>(value_u16_2)) != 1 ||
        scratch.put_byte(static_cast<int>(value_u8_0)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace fortune_notification_protocol
