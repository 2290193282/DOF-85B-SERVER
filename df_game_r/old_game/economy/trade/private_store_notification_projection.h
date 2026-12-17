#ifndef OLDSRV_OLD_GAME_ECONOMY_TRADE_PRIVATE_STORE_NOTIFICATION_PROJECTION_H_
#define OLDSRV_OLD_GAME_ECONOMY_TRADE_PRIVATE_STORE_NOTIFICATION_PROJECTION_H_

#include "old_game/economy/trade/private_store_notifications.h"

namespace private_store {

struct SIG_PRIVATE_STORE;

// Converts the fixed 0828 persistence ABI into the target-client NOTI85 wire
// projection.  output is published only after every listed item is captured.
bool ProjectPrivateStoreInfoNotification(
    const SIG_PRIVATE_STORE& store,
    PrivateStoreInfoNotification* output);

}  // namespace private_store

#endif
