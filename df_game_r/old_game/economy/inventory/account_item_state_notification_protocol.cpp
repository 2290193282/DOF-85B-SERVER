#include "old_game/economy/inventory/account_item_state_notification_protocol.h"

#include <limits.h>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace account_item_state_protocol {
namespace {
bool Finish(PacketGuard& out, PacketGuard& scratch) {
    if (!out.get() || !scratch.get() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized()) return false;
    out.get()->copy(*scratch.get());
    return out.is_finallized() &&
           out.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}
bool Begin(PacketGuard& p, int id) {
    return p.get() && p.put_header(ENUM_PACKETCLASS_NOTIPACKET, id) == 1;
}
bool PutPairs(PacketGuard& p, const PairRecord* records, size_t count) {
    if (count > static_cast<size_t>(INT_MAX) || (count && !records) ||
        p.put_int(static_cast<int>(count)) != 1) return false;
    for (size_t i = 0; i < count; ++i)
        if (p.put_int(records[i].key) != 1 ||
            p.put_int(records[i].value) != 1) return false;
    return true;
}
}

bool BuildLimitItemInfoNotification(PacketGuard& out, int32_t a,
                                    int32_t b, int32_t c) {
    PacketBuf s; PacketGuard p(&s);
    if (!Begin(p, ENUM_NOTIPACKET_LIMIT_ITEM_INFO) ||
        p.put_int(a) != 1 || p.put_int(b) != 1 || p.put_int(c) != 1)
        return false;
    return Finish(out, p);
}
bool BuildBuyRestrictItemListNotification(PacketGuard& out,
                                          const PairRecord* records,
                                          size_t count) {
    PacketBuf s; PacketGuard p(&s);
    if (!Begin(p, ENUM_NOTIPACKET_BUY_RESTRICT_ITEM_LIST) ||
        !PutPairs(p, records, count)) return false;
    return Finish(out, p);
}
bool BuildPremiumExpireNotification(PacketGuard& out,
                                    const PairRecord* records,
                                    size_t count) {
    PacketBuf s; PacketGuard p(&s);
    if (!Begin(p, ENUM_NOTIPACKET_PREMIUM_EXPIRE_NOTI) ||
        !PutPairs(p, records, count)) return false;
    return Finish(out, p);
}
bool BuildUpgradeCarryGoldNotification(PacketGuard& out, uint8_t state) {
    PacketBuf s; PacketGuard p(&s);
    if (!Begin(p, ENUM_NOTIPACKET_UPGRADE_CARRY_GOLD) ||
        p.put_byte(static_cast<int>(state)) != 1) return false;
    return Finish(out, p);
}
}  // namespace account_item_state_protocol
