#include "old_game/activity/reward/buy_count_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace buy_count_notification_protocol {
namespace {

static_assert(ENUM_NOTIPACKET_BUY_COUNT_INFO == 843,
              "BUY_COUNT_INFO notification id changed");
static_assert(ENUM_NOTIPACKET_BUY_COUNT_INFO_SECOND == 854,
              "BUY_COUNT_INFO_SECOND notification id changed");

bool BuildSingleCount(PacketGuard& destination,
                      int packet_id,
                      int32_t count) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET, packet_id) != 1 ||
        scratch.put_int(static_cast<int>(count)) != 1 ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: HandleNotiBuyCountInfo @ 0x00B46670 reads one i32.
bool BuildBuyCountInfoNotification(PacketGuard& destination,
                                   int32_t buy_count) {
    return BuildSingleCount(destination,
                            ENUM_NOTIPACKET_BUY_COUNT_INFO,
                            buy_count);
}

// CLIENT_IDA_EVIDENCE: HandleNotiBuyCountInfoSecond @ 0x00B46640 reads one
// i32 into the second buy-count global and then returns.
bool BuildBuyCountInfoSecondNotification(PacketGuard& destination,
                                         int32_t secondary_buy_count) {
    return BuildSingleCount(destination,
                            ENUM_NOTIPACKET_BUY_COUNT_INFO_SECOND,
                            secondary_buy_count);
}

}  // namespace buy_count_notification_protocol
