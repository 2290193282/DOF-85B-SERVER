#ifndef OLDSRV_OLD_GAME_APPEARANCE_AVATAR_AVATAR_SPEC_EVENT_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_APPEARANCE_AVATAR_AVATAR_SPEC_EVENT_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace avatar_spec_event_notification_protocol {

enum {
    kMaximumAvatarSpecNameBytes = 127,
};

bool BuildAvatarSpecEventStateNotification(PacketGuard& destination,
                                           uint8_t state);

bool BuildAvatarSpecEventInfoNotification(PacketGuard& destination,
                                          uint8_t spec_type,
                                          const char* name_cp936,
                                          size_t name_length);

}  // namespace avatar_spec_event_notification_protocol

#endif  // OLDSRV_OLD_GAME_APPEARANCE_AVATAR_AVATAR_SPEC_EVENT_NOTIFICATION_PROTOCOL_H_
