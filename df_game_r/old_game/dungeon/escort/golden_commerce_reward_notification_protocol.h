#ifndef OLDSRV_OLD_GAME_DUNGEON_ESCORT_GOLDEN_COMMERCE_REWARD_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_DUNGEON_ESCORT_GOLDEN_COMMERCE_REWARD_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace golden_commerce {

// Builds the registered target ENUM_NOTIPACKET_GOLDEN_COMMERCE_REWARD frame:
// u32 reward gold, u8 authoritative percentage, u32 server result token.
// Failure leaves destination unchanged.
bool BuildGoldenCommerceRewardNotification(
    PacketGuard& destination,
    uint32_t reward_gold,
    uint8_t authoritative_percent,
    uint32_t server_result_token);

}  // namespace golden_commerce

#endif  // OLDSRV_OLD_GAME_DUNGEON_ESCORT_GOLDEN_COMMERCE_REWARD_NOTIFICATION_PROTOCOL_H_
