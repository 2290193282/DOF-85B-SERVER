#ifndef OLDSRV_OLD_GAME_SOCIAL_PARTY_SPECIAL_TEAM_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_SOCIAL_PARTY_SPECIAL_TEAM_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace special_team_protocol {

struct Member {
    uint8_t state;
    int32_t value;
    const char* name;
    size_t name_length;
};
struct Team { int32_t team_id; uint16_t team_value; Member members[3]; };
struct UserChoice {
    uint8_t choice_kind;
    uint8_t opaque_01;
    uint8_t choice_value;
    uint8_t reserved_03;
    int32_t metric_a;
    int32_t metric_b;
};

bool BuildMovingChannelSelectingSceneNotification(PacketGuard& destination);
bool BuildSpTeamInfoNotification(PacketGuard& destination,
                                 const Team* teams,
                                 size_t team_count);
bool BuildUpdateSpTeamInfoNotification(PacketGuard& destination,
                                       int32_t team_id,
                                       uint16_t team_value,
                                       uint8_t remove_or_error);
bool BuildUserChoiceInfoNotification(PacketGuard& destination,
                                     const UserChoice& choice);

}  // namespace special_team_protocol
#endif
