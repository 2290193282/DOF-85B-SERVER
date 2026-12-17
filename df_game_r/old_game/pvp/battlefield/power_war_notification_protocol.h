#ifndef OLDSRV_OLD_GAME_PVP_BATTLEFIELD_POWER_WAR_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PVP_BATTLEFIELD_POWER_WAR_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketBuf;

namespace power_war_notification_protocol {

enum {
    kPowerWarStatueEquipmentSlotCount = 12,
};

struct ByteString {
    const char* data;
    size_t size;
};

struct RewardCharacterRankingRecord {
    ByteString character_name;
    uint8_t job;
    uint8_t level;
    uint8_t grow_type;
    ByteString guild_name;
    int32_t guild_id;
    int32_t equipment_item_ids[kPowerWarStatueEquipmentSlotCount];
};

bool BuildTotalPowerWarPointNotification(PacketBuf& packet,
                                         int32_t power_a_point,
                                         int32_t power_b_point);

// NOTI160: u8 winner side; u16 reward-count; reward-count * u16 reward.
bool AppendPowerWarEndNotificationBody(PacketBuf& packet,
                                       uint8_t winner_side,
                                       const uint16_t* rewards,
                                       size_t reward_count);
bool BuildPowerWarEndNotification(PacketBuf& packet,
                                  uint8_t winner_side,
                                  const uint16_t* rewards,
                                  size_t reward_count);

bool BuildPowerWarStartTimeNotification(PacketBuf& packet,
                                        uint8_t hour,
                                        uint8_t minute,
                                        uint8_t second,
                                        uint8_t day);
bool BuildPowerWarEndTimeNotification(PacketBuf& packet,
                                      uint8_t end_type,
                                      int32_t first_time_value,
                                      int32_t second_time_value);
bool BuildPowerWarProlongNotification(PacketBuf& packet,
                                      int32_t prolong_value);

bool BuildPowerWarRewardCharacterRankingNotification(
    PacketBuf& packet,
    const RewardCharacterRankingRecord* records,
    size_t record_count);

bool BuildPowerWarWinnerSideNotification(PacketBuf& packet,
                                         uint8_t winner_side);
bool BuildPowerWarPointAfterAssaultNotification(PacketBuf& packet,
                                                uint8_t point_result);
bool BuildPowerWarProcessInfoNotification(PacketBuf& packet,
                                          const int32_t process_values[5]);
bool BuildPowerWarPowerUpTimeNotification(PacketBuf& packet,
                                          int32_t remaining_time);
bool BuildPowerWarPowerUpInfoNotification(PacketBuf& packet,
                                          int32_t first_value,
                                          int32_t second_value);
bool BuildPowerWarResultNotification(PacketBuf& packet,
                                     uint8_t result_type,
                                     const int32_t result_values[6]);

bool BuildPowerWarStraightVictoriesNotification(
    PacketBuf& packet,
    const ByteString* member_names,
    size_t member_count,
    int32_t straight_victories,
    uint8_t power_side);

// NOTI231 transport boundary only.  The target reader proves two i32 values
// and displays their sum, but available official server sources do not prove
// field attribution or publication timing.  Production code must keep this
// exact writer uncalled until that owner is recovered.
bool BuildPowerWarUserJoinInfoNotification(PacketBuf& packet,
                                           int32_t first_value,
                                           int32_t second_value);
bool BuildPowerWarVictoryBonusNotification(PacketBuf& packet,
                                           int32_t victories,
                                           int32_t penalty,
                                           int32_t broken_victories,
                                           int32_t break_bonus);

bool BuildHoldVictoryNotification(PacketBuf& packet,
                                  uint8_t winner_power_side,
                                  int32_t victories,
                                  const ByteString* winner_names,
                                  size_t winner_count,
                                  const ByteString* loser_names,
                                  size_t loser_count);

bool BuildVictoryInfoNotification(PacketBuf& packet,
                                  int32_t power_a_victories,
                                  int32_t power_b_victories);
bool BuildProperDungeonClearCountNotification(PacketBuf& packet,
                                              uint16_t clear_count);

}  // namespace power_war_notification_protocol

#endif  // OLDSRV_OLD_GAME_PVP_BATTLEFIELD_POWER_WAR_NOTIFICATION_PROTOCOL_H_
