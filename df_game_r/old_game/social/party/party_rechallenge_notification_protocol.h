#ifndef OLDSRV_OLD_GAME_SOCIAL_PARTY_PARTY_RECHALLENGE_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_SOCIAL_PARTY_PARTY_RECHALLENGE_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;

namespace party_rechallenge_notification {

bool BuildEplpRechallengeNotification(PacketBuf& destination,
                                      uint8_t retry_fail_reason);

}  // namespace party_rechallenge_notification

#endif  // OLDSRV_OLD_GAME_SOCIAL_PARTY_PARTY_RECHALLENGE_NOTIFICATION_PROTOCOL_H_
