#include "old_game/appearance/fashion/premium_name_tag_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace appearance {
namespace {

static_assert(ENUM_NOTIPACKET_CHARAC_PREMIUM_NAME_TAG == 650,
              "CHARAC_PREMIUM_NAME_TAG notification id changed");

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

// CLIENT_IDA_EVIDENCE: HandleCharacPremiumNameTagNotification @ 0x00B6BE30
// reads one fixed 8-byte block.  Only its high u32 is interpreted, as an
// absolute Unix expiration time; the low u32 remains opaque.
bool BuildCharacterPremiumNameTagNotification(
    PacketGuard& destination,
    uint32_t opaque_low_value,
    uint32_t absolute_expiration_epoch) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_CHARAC_PREMIUM_NAME_TAG) != 1 ||
        scratch.put_int(static_cast<int>(opaque_low_value)) != 1 ||
        scratch.put_int(static_cast<int>(absolute_expiration_epoch)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace appearance
