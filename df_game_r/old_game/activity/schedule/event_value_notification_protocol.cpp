#include "old_game/activity/schedule/event_value_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace activity {
namespace event_value {
namespace {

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

// CLIENT_IDA_EVIDENCE: HandleNotiEventValueToClient @ 0x00B46940 reads
// exactly five i32 fields.  event_key 431 additionally drives event panel
// 167 using the zero/nonzero state of value_04.
bool BuildEventValueToClientNotification(
    PacketGuard& destination,
    const EventValueToClientNotification& notification) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_EVENT_VALUE_TO_CLIENT) != 1 ||
        scratch.put_int(notification.event_key) != 1 ||
        scratch.put_int(notification.value_04) != 1 ||
        scratch.put_int(notification.value_08) != 1 ||
        scratch.put_int(notification.value_0c) != 1 ||
        scratch.put_int(notification.value_10) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiEventRouletteBuff @ 0x009CEE20 reads
// result_code:u8 and, only when it equals zero, roulette_result_id:i32.
// The recovered reward table uses the proven result-id domain 1..3.
bool BuildEventRouletteBuffSuccessNotification(
    PacketGuard& destination,
    int32_t roulette_result_id) {
    if (!destination.get() || roulette_result_id < 1 ||
        roulette_result_id > 3) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_EVENT_ROULETTE_BUFF) != 1 ||
        scratch.put_byte(0) != 1 ||
        scratch.put_int(roulette_result_id) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

bool BuildEventRouletteBuffFailureNotification(
    PacketGuard& destination,
    uint8_t result_code) {
    if (!destination.get() || result_code == 0u) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_EVENT_ROULETTE_BUFF) != 1 ||
        scratch.put_byte(static_cast<int>(result_code)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace event_value
}  // namespace activity
