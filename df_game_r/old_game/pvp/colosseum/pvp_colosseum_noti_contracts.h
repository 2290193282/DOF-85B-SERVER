#ifndef OLDSRV_OLD_GAME_PVP_COLOSSEUM_PVP_COLOSSEUM_NOTI_CONTRACTS_H_
#define OLDSRV_OLD_GAME_PVP_COLOSSEUM_PVP_COLOSSEUM_NOTI_CONTRACTS_H_

#include <stdint.h>
#include <vector>

class PacketBuf;

namespace pvp {
namespace colosseum {

struct PvpMissionRecordNotification {
    uint16_t mission_index;
    // HandleNotiUpdatePvpMission stores these two values in the active
    // mission entry and compares the first against the second.  The official
    // CMissionList_Charac owner therefore projects current progress followed
    // by the completion target into these target-width fields.
    int32_t opaque_progress_0;
    int32_t opaque_progress_1;
    bool has_opaque_gated_value;
    int32_t opaque_gated_value;
};

struct PvpMissionListNotification {
    uint8_t count;
    std::vector<PvpMissionRecordNotification> missions;
};

// NOTI323 and NOTI577 consume the optional value only when the target-client
// gate is active and the corresponding per-record presence flag is nonzero.
// The flags are wire-branch inputs supplied by the caller; this reader does
// not perform mission lookup or mutate mission state.  The vector must contain
// exactly one 0/1 flag per record (all flags must be zero when the gate is off).
bool ReadPvpMissionListNotification(
    PacketBuf& packet,
    bool feature_gate_417,
    const std::vector<uint8_t>& gated_field_presence,
    PvpMissionListNotification* notification);

bool ReadUpdatePvpMissionNotification(
    PacketBuf& packet,
    bool feature_gate_417,
    const std::vector<uint8_t>& gated_field_presence,
    PvpMissionListNotification* notification);

// NOTI577 transport codec.  The caller supplies the target-client feature
// gate and one explicit 0/1 optional-field decision per record; this layer
// does not infer either value from mission state.
bool AppendUpdatePvpMissionNotificationBody(
    PacketBuf& packet,
    const PvpMissionListNotification& notification,
    bool feature_gate_417,
    const std::vector<uint8_t>& gated_field_presence);

bool BuildUpdatePvpMissionNotification(
    PacketBuf& packet,
    const PvpMissionListNotification& notification,
    bool feature_gate_417,
    const std::vector<uint8_t>& gated_field_presence);

// NOTI578 has a gate-only wire condition.  Mission lookup affects only the
// client's storage destination after the field has already been consumed.
bool ReadUpdateNewDailyPvpMissionNotification(
    PacketBuf& packet,
    bool feature_gate_417,
    PvpMissionListNotification* notification);

// NOTI578 uses a gate-only wire branch: when the explicit gate is active,
// every record carries the trailing i32.  Mission lookup remains outside the
// transport codec because it controls storage rather than wire consumption.
bool AppendUpdateNewDailyPvpMissionNotificationBody(
    PacketBuf& packet,
    const PvpMissionListNotification& notification,
    bool feature_gate_417);

bool BuildUpdateNewDailyPvpMissionNotification(
    PacketBuf& packet,
    const PvpMissionListNotification& notification,
    bool feature_gate_417);

struct PvpMatchInfoNotification {
    uint16_t opaque_0;
    uint8_t opaque_1;
    uint16_t opaque_2;
    uint16_t opaque_3;
    int32_t opaque_4;
};

bool ReadPvpMatchInfoNotification(PacketBuf& packet,
                                  PvpMatchInfoNotification* notification);

bool AppendPvpMatchInfoNotificationBody(
    PacketBuf& packet,
    const PvpMatchInfoNotification& notification);

bool BuildPvpMatchInfoNotification(
    PacketBuf& packet,
    const PvpMatchInfoNotification& notification);

struct StrongestPvpMemberChannelInfoNotification {
    uint16_t opaque_0;
    uint32_t encoded_name_length;
    std::vector<uint8_t> encoded_name_cp936;
    uint8_t opaque_2;
};

bool ReadStrongestPvpMemberChannelInfoNotification(
    PacketBuf& packet,
    StrongestPvpMemberChannelInfoNotification* notification);

bool AppendStrongestPvpMemberChannelInfoNotificationBody(
    PacketBuf& packet,
    const StrongestPvpMemberChannelInfoNotification& notification);

bool BuildStrongestPvpMemberChannelInfoNotification(
    PacketBuf& packet,
    const StrongestPvpMemberChannelInfoNotification& notification);

struct PvpSeasonScalarNotification {
    uint8_t opaque_0;
    int32_t opaque_1;
};

bool ReadPvpSeasonRewardNotification(PacketBuf& packet,
                                     PvpSeasonScalarNotification* notification);

bool AppendPvpSeasonRewardNotificationBody(
    PacketBuf& packet,
    const PvpSeasonScalarNotification& notification);

bool BuildPvpSeasonRewardNotification(
    PacketBuf& packet,
    const PvpSeasonScalarNotification& notification);

bool ReadPvpSeasonWarmUpFinishNotification(
    PacketBuf& packet,
    PvpSeasonScalarNotification* notification);

bool AppendPvpSeasonWarmUpFinishNotificationBody(
    PacketBuf& packet,
    const PvpSeasonScalarNotification& notification);

bool BuildPvpSeasonWarmUpFinishNotification(
    PacketBuf& packet,
    const PvpSeasonScalarNotification& notification);

struct PvpColosseumContextNotification {
    uint16_t opaque_0;
    uint8_t opaque_1;
    uint8_t opaque_2;
    uint8_t opaque_3;
    uint8_t opaque_4;
    int32_t opaque_5;
};

bool ReadPvpColosseumContextNotification(
    PacketBuf& packet,
    PvpColosseumContextNotification* notification);

bool AppendPvpColosseumContextNotificationBody(
    PacketBuf& packet,
    const PvpColosseumContextNotification& notification);

bool BuildPvpColosseumContextNotification(
    PacketBuf& packet,
    const PvpColosseumContextNotification& notification);

struct PvpColosseumRewardRecordNotification {
    int32_t opaque_0;
    int32_t opaque_1;
    int32_t opaque_2;
};

struct PvpColosseumRewardNotification {
    int32_t count;
    std::vector<PvpColosseumRewardRecordNotification> rewards;
};

bool ReadPvpColosseumRewardNotification(
    PacketBuf& packet,
    PvpColosseumRewardNotification* notification);

bool AppendPvpColosseumRewardNotificationBody(
    PacketBuf& packet,
    const PvpColosseumRewardNotification& notification);

bool BuildPvpColosseumRewardNotification(
    PacketBuf& packet,
    const PvpColosseumRewardNotification& notification);

// NOTI611 has no packet-specific body bytes.
bool ReadPvpDisconnectNotification(PacketBuf& packet);

bool AppendPvpDisconnectNotificationBody(PacketBuf& packet);

bool BuildPvpDisconnectNotification(PacketBuf& packet);

struct UseGoldCountForPvpSkillNotification {
    int32_t gold_count;
};

bool ReadUseGoldCountForPvpSkillNotification(
    PacketBuf& packet,
    UseGoldCountForPvpSkillNotification* notification);

bool AppendUseGoldCountForPvpSkillNotificationBody(
    PacketBuf& packet,
    const UseGoldCountForPvpSkillNotification& notification);

bool BuildUseGoldCountForPvpSkillNotification(
    PacketBuf& packet,
    const UseGoldCountForPvpSkillNotification& notification);

struct UpdatePvpSeason2Notification {
    uint8_t opaque_bytes[4];
};

bool ReadUpdatePvpSeason2Notification(
    PacketBuf& packet,
    UpdatePvpSeason2Notification* notification);

bool AppendUpdatePvpSeason2NotificationBody(
    PacketBuf& packet,
    const UpdatePvpSeason2Notification& notification);

bool BuildUpdatePvpSeason2Notification(
    PacketBuf& packet,
    const UpdatePvpSeason2Notification& notification);

}  // namespace colosseum
}  // namespace pvp

#endif  // OLDSRV_OLD_GAME_PVP_COLOSSEUM_PVP_COLOSSEUM_NOTI_CONTRACTS_H_
