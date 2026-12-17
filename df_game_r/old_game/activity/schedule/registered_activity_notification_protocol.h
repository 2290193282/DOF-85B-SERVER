#ifndef OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_REGISTERED_ACTIVITY_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_REGISTERED_ACTIVITY_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace registered_activity_protocol {

struct PuzzleState { uint8_t bytes[8]; };

bool BuildServerBroadcastTimeMessageNotification(
    PacketGuard& destination, int32_t time_value,
    const char* primary_text, size_t primary_length,
    const char* secondary_text, size_t secondary_length);
bool BuildEventLoginAndGiftNotification(PacketGuard& destination,
                                        int32_t state);
bool BuildEventPlantTreeNotification(PacketGuard& destination, int32_t state);
bool BuildChristmasPackagesPurchaseCountNotification(PacketGuard& destination,
                                                     uint16_t count);
bool BuildAcceptDevilQuestNotification(PacketGuard& destination,
                                       int32_t state);
bool BuildFirstTimeLoginNotification(PacketGuard& destination);
bool BuildDailyRewardLoginNotification(PacketGuard& destination,
                                       uint8_t reward_index);
bool BuildHitBallSeedNotification(PacketGuard& destination, int32_t seed);
bool BuildPunishShowTipsNotification(
    PacketGuard& destination,
    const uint8_t* title_utf16le, size_t title_length,
    const char* detail_cp936, size_t detail_length);
bool BuildPuzzleStateInfoNotification(PacketGuard& destination,
                                      const PuzzleState& state);
bool BuildFirstLoginInfoNotification(PacketGuard& destination,
                                     uint8_t kind, uint8_t value);
bool BuildEventReturnUserInfoNotification(PacketGuard& destination,
                                          uint8_t enabled,
                                          int32_t value);

}  // namespace registered_activity_protocol
#endif
