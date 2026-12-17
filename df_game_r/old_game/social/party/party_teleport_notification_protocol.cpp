#include "old_game/social/party/party_teleport_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace party_teleport_notification_protocol {
namespace {

static_assert(ENUM_NOTIPACKET_PARTY_TELEPORT_STATUS == 378,
              "PARTY_TELEPORT_STATUS notification id changed");
static_assert(ENUM_NOTIPACKET_SHOW_EFFECT == 380,
              "SHOW_EFFECT notification id changed");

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

bool IsSupportedEffectType(uint8_t effect_type) {
    return effect_type >= 1u && effect_type <= 3u;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: HandleNotiPartyTeleportStatus @ 0x00B6AEE0 reads
// two u8 values, exactly eight {u16,u8} member slots, then one u8 error.
bool BuildPartyTeleportStatusNotification(
    PacketGuard& destination,
    uint8_t teleport_village,
    uint8_t teleport_state,
    const PartyTeleportMemberStatus
        members[kPartyTeleportClientSeatCount],
    uint8_t error_code) {
    if (!destination.get() || !members) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    bool built = scratch.put_header(
                     ENUM_PACKETCLASS_NOTIPACKET,
                     ENUM_NOTIPACKET_PARTY_TELEPORT_STATUS) == 1 &&
                 scratch.put_byte(static_cast<int>(teleport_village)) == 1 &&
                 scratch.put_byte(static_cast<int>(teleport_state)) == 1;
    for (size_t seat = 0u;
         built && seat < kPartyTeleportClientSeatCount;
         ++seat) {
        built = scratch.put_short(
                    static_cast<int>(members[seat].unique_id)) == 1 &&
                scratch.put_byte(
                    static_cast<int>(members[seat].member_state)) == 1;
    }
    if (!built || scratch.put_byte(static_cast<int>(error_code)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiShowEffect @ 0x00B47560 reads u8 type,
// u8 count, and for effect types 1/2/3 exactly count u16 unique ids.
bool BuildShowEffectNotification(PacketGuard& destination,
                                 uint8_t effect_type,
                                 const uint16_t* target_unique_ids,
                                 size_t target_count) {
    if (!destination.get() || !IsSupportedEffectType(effect_type) ||
        target_count > kMaximumEffectTargets ||
        (target_count != 0u && !target_unique_ids)) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    bool built = scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                                    ENUM_NOTIPACKET_SHOW_EFFECT) == 1 &&
                 scratch.put_byte(static_cast<int>(effect_type)) == 1 &&
                 scratch.put_byte(static_cast<int>(target_count)) == 1;
    for (size_t index = 0u; built && index < target_count; ++index) {
        built = scratch.put_short(
                    static_cast<int>(target_unique_ids[index])) == 1;
    }
    return built && FinalizeAndCommit(destination, scratch);
}

}  // namespace party_teleport_notification_protocol
