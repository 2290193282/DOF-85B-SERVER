#ifndef OLDSRV_OLD_GAME_APPEARANCE_AVATAR_AVATAR_CONDITION_DROP_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_APPEARANCE_AVATAR_AVATAR_CONDITION_DROP_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace appearance {

bool BuildEquipAvatarConditionDropInfoNotification(
    PacketGuard& destination,
    int32_t condition_drop_index);

}  // namespace appearance

#endif  // OLDSRV_OLD_GAME_APPEARANCE_AVATAR_AVATAR_CONDITION_DROP_NOTIFICATION_PROTOCOL_H_
