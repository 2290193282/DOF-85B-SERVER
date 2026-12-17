#ifndef OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_REWARD_PACKET_PROTOCOL_H_
#define OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_REWARD_PACKET_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketBuf;

namespace raid_reward_protocol {

struct RaidEntryCostInfoRequest {
    uint8_t request_mode;
};

struct RaidMovieSkipRequest {
    uint8_t movie_state;
};

struct RaidRewardCardSelectionRequest {
    uint8_t operation_code;
    uint8_t card_index;
};

// The target client proves the widths and order of these fields.  It does not
// expose stable gameplay names for the two i32 values, so they intentionally
// remain neutral at the transport boundary.
struct RaidEntryCostInfoEntry {
    uint16_t member_key;
    int32_t value_02;
    int32_t value_06;
};

// The target reward-list reader exposes the member/card keys but not stable
// business names for the three i32 values.  Do not assign item/reward meaning
// until an authoritative DNF12 owner proves it.
struct RaidRewardListEntry {
    uint16_t member_key;
    uint8_t card_index;
    int32_t value_03;
    int32_t value_07;
    int32_t value_0b;
};

bool ReadRaidEntryCostInfoRequest(PacketBuf& packet,
                                  RaidEntryCostInfoRequest* request);
bool ReadRaidMovieSkipRequest(PacketBuf& packet,
                              RaidMovieSkipRequest* request);
bool ReadRaidRewardCardSelectionRequest(
    PacketBuf& packet,
    RaidRewardCardSelectionRequest* request);

bool BuildRaidEntryCostInfoResponse(PacketBuf& destination,
                                    bool success,
                                    uint8_t framework_error_code);
bool BuildRaidMovieSkipResponse(PacketBuf& destination,
                                bool success,
                                uint8_t framework_error_code);
bool BuildSelectRaidRewardCardResponse(PacketBuf& destination,
                                       bool success,
                                       uint8_t framework_error_code,
                                       uint8_t packet_error_detail);

bool BuildRaidEntryCostInfoNotification(
    PacketBuf& destination,
    const RaidEntryCostInfoEntry* entries,
    size_t entry_count);
bool BuildRaidMovieSkipNotification(PacketBuf& destination);
bool BuildRaidRewardListNotification(
    PacketBuf& destination,
    int32_t list_type,
    const RaidRewardListEntry* entries,
    size_t entry_count);
bool BuildRaidResultNotification(PacketBuf& destination,
                                 int32_t result_type,
                                 int32_t result_variant,
                                 int32_t value_08,
                                 int32_t value_0c,
                                 int32_t value_10);

}  // namespace raid_reward_protocol

#endif  // OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_REWARD_PACKET_PROTOCOL_H_
