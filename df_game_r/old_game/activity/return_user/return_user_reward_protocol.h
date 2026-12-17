#ifndef OLDSRV_OLD_GAME_ACTIVITY_RETURN_USER_RETURN_USER_REWARD_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ACTIVITY_RETURN_USER_RETURN_USER_REWARD_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;
class PacketGuard;

namespace return_user_reward {

bool ReadRewardRequest(PacketBuf& packet);
bool BuildRewardResponse(PacketGuard& destination,
                         bool is_success,
                         uint8_t error_code);
bool BuildRewardStateNotification(PacketGuard& destination,
                                  uint8_t reward_state);
bool BuildReturnUserRemainingTimeNotification(PacketGuard& destination,
                                              uint32_t remaining_seconds);
bool BuildReturnUserLoginNotification(PacketGuard& destination);

}  // namespace return_user_reward

#endif  // OLDSRV_OLD_GAME_ACTIVITY_RETURN_USER_RETURN_USER_REWARD_PROTOCOL_H_
