#ifndef OLDSRV_OLD_GAME_ECONOMY_TRADE_SECURE_INPUT_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ECONOMY_TRADE_SECURE_INPUT_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;

namespace secure_input_notification {

bool BuildSecureInputMessageTradingNotification(PacketBuf& destination,
                                                 uint8_t required);

}  // namespace secure_input_notification

#endif  // OLDSRV_OLD_GAME_ECONOMY_TRADE_SECURE_INPUT_NOTIFICATION_PROTOCOL_H_
