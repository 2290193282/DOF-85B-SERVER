#include "old_game/economy/inventory/limit_item_usage_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace limit_item_usage_protocol {
namespace {

static_assert(ENUM_NOTIPACKET_LIMIT_ITEM_USAGE == 290,
              "limit-item-usage notification id changed");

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

// CLIENT_IDA_EVIDENCE: HandleNotiLimitItemUsage @ 0x00B4B710 consumes three
// consecutive i32 values and performs no additional packet read.
bool BuildNotification(PacketGuard& destination,
                       int32_t item_id,
                       int32_t usage_limit,
                       int32_t used_count) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_LIMIT_ITEM_USAGE) != 1 ||
        scratch.put_int(item_id) != 1 ||
        scratch.put_int(usage_limit) != 1 ||
        scratch.put_int(used_count) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace limit_item_usage_protocol
