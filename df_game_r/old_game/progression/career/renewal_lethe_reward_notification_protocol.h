#ifndef OLDSRV_OLD_GAME_PROGRESSION_CAREER_RENEWAL_LETHE_REWARD_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PROGRESSION_CAREER_RENEWAL_LETHE_REWARD_NOTIFICATION_PROTOCOL_H_

class PacketGuard;

namespace renewal_lethe_reward_protocol {

// NOTI277: exact empty body.
bool BuildRenewalLetheRewardNotification(PacketGuard& destination);

}  // namespace renewal_lethe_reward_protocol

#endif  // OLDSRV_OLD_GAME_PROGRESSION_CAREER_RENEWAL_LETHE_REWARD_NOTIFICATION_PROTOCOL_H_
