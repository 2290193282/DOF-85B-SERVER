#include "old_game/activity/schedule/aura_cooltime_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace aura_cooltime_notification_protocol {

static_assert(ENUM_NOTIPACKET_AURA_TYPE_COOLTIME == 379,
              "AURA_TYPE_COOLTIME notification id changed");

// CLIENT_IDA_EVIDENCE: HandleNotiAuraTypeCooltime @ 0x00B45A00 reads u8
// count and count repetitions of {u8 aura_type,i32 cooldown_value}.
bool BuildAuraTypeCooltimeNotification(PacketGuard& destination,
                                       const AuraCooltimeEntry* entries,
                                       size_t entry_count) {
    if (!destination.get() || entry_count > 255u ||
        (entry_count != 0u && !entries)) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    bool built = scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                                    ENUM_NOTIPACKET_AURA_TYPE_COOLTIME) == 1 &&
                 scratch.put_byte(static_cast<int>(entry_count)) == 1;
    for (size_t index = 0u; built && index < entry_count; ++index) {
        built = scratch.put_byte(
                    static_cast<int>(entries[index].aura_type)) == 1 &&
                scratch.put_int(
                    static_cast<int>(entries[index].cooldown_value)) == 1;
    }
    if (!built || scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace aura_cooltime_notification_protocol
