#ifndef OLDSRV_OLD_GAME_ECONOMY_INVENTORY_ACCOUNT_ITEM_STATE_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ECONOMY_INVENTORY_ACCOUNT_ITEM_STATE_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace account_item_state_protocol {

struct PairRecord { int32_t key; int32_t value; };

bool BuildLimitItemInfoNotification(PacketGuard& destination,
                                    int32_t value_0,
                                    int32_t value_1,
                                    int32_t value_2);
bool BuildBuyRestrictItemListNotification(PacketGuard& destination,
                                          const PairRecord* records,
                                          size_t record_count);
bool BuildPremiumExpireNotification(PacketGuard& destination,
                                    const PairRecord* records,
                                    size_t record_count);
bool BuildUpgradeCarryGoldNotification(PacketGuard& destination,
                                       uint8_t upgrade_state);

}  // namespace account_item_state_protocol

#endif
