#include "old_game/dungeon/escort/golden_commerce_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace golden_commerce {
namespace {

static_assert(ENUM_NOTIPACKET_GOLDEN_COMMERCE_START == 482,
              "GOLDEN_COMMERCE_START notification id changed");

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

// CLIENT_IDA_EVIDENCE: the registered NOTI482 handler at VA 0x00C3B3A0
// reaches no Packet_Read* call and returns after triggering local event 0x24C.
bool BuildGoldenCommerceStartNotification(PacketGuard& destination) {
    if (!destination.get()) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_GOLDEN_COMMERCE_START) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace golden_commerce
