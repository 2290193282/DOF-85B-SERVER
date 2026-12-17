#ifndef OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_ADVANCE_ALTAR_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_ADVANCE_ALTAR_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

#include <map>
#include <vector>

#include "old_game/activity/schedule/advance_altar_data.h"
#include "old_game/activity/schedule/event_value_types.h"
#include "old_game/activity/reward/advance_altar_timeline_parameter.h"
#include "old_game/world/region/world_packet_structs.h"

class PacketGuard;

namespace advancealtar {

bool BuildStageInfoNotification(PacketGuard& destination,
                                int32_t stage_index,
                                int32_t stage_difficulty);

bool BuildStartMapNotification(
    PacketGuard& destination,
    const NOTIPacketStruct::_NotiAdvanceAltarMapInfo& map_info,
    const std::vector<_PhaseSummary>& phases,
    const std::vector<_MapMonsterSummary>& monsters);

bool BuildSpawnUnitNotification(
    PacketGuard& destination,
    const NOTIPacketStruct::_NotiAdvanceAltarSpawnUnit& notification);

bool BuildTestCheckGageNotification(PacketGuard& destination,
                                    int32_t gauge_value_0,
                                    int32_t gauge_value_1);

bool BuildEplpStateNotification(
    PacketGuard& destination,
    const NOTIPacketStruct::_NotiAdvanceAltarEplpState& notification);

bool BuildClearStageNotification(
    PacketGuard& destination,
    const NOTIPacketStruct::_NotiAdvanceAltarClearStage& notification,
    const std::vector<_RewardItem>& rewards,
    const std::vector<_BuyItem>& unlocked_items,
    const std::map<int, _Reward>& achievement_rewards);

bool BuildUpdateRidableNotification(PacketGuard& destination,
                                    uint8_t notice_value,
                                    const AdvanceAltarData& altar_data);

}  // namespace advancealtar

#endif  // OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_ADVANCE_ALTAR_NOTIFICATION_PROTOCOL_H_
