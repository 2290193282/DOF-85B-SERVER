#ifndef OLDSRV_OLD_GAME_PLAYER_CORE_WALLET_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PLAYER_CORE_WALLET_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace wallet_notification_protocol {

// NOTI51: reason:u8, current_money:u32, requested_money:u32.
bool BuildMoneyFullNotification(PacketGuard& destination,
                                uint8_t reason,
                                uint32_t current_money,
                                uint32_t requested_money);

// NOTI53: update_flag:u8, cera:i32, mileage:i32, cera_point:i32.
// The observed IPG failure route deliberately uses update_flag=1 and three
// zero values; this codec does not assign a stronger UI/business meaning.
bool BuildCeraWalletNotification(PacketGuard& destination,
                                 uint8_t update_flag,
                                 int32_t cera,
                                 int32_t mileage,
                                 int32_t cera_point);

}  // namespace wallet_notification_protocol

#endif  // OLDSRV_OLD_GAME_PLAYER_CORE_WALLET_NOTIFICATION_PROTOCOL_H_
