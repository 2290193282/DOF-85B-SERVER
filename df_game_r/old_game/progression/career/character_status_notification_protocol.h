#ifndef OLDSRV_OLD_GAME_PROGRESSION_CAREER_CHARACTER_STATUS_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PROGRESSION_CAREER_CHARACTER_STATUS_NOTIFICATION_PROTOCOL_H_

class PacketGuard;

namespace character_status_notification_protocol {

// NOTI403 is an empty-body recalculation trigger.  This function only owns
// the target wire envelope; the authoritative gameplay producer and replay
// timing are intentionally outside the codec and remain fail-closed.
bool BuildCharacterStatusNotification(PacketGuard& destination);

}  // namespace character_status_notification_protocol

#endif  // OLDSRV_OLD_GAME_PROGRESSION_CAREER_CHARACTER_STATUS_NOTIFICATION_PROTOCOL_H_
