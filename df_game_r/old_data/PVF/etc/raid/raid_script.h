#ifndef OLDSRV_OLD_DATA_PVF_ETC_RAID_RAID_SCRIPT_H_
#define OLDSRV_OLD_DATA_PVF_ETC_RAID_RAID_SCRIPT_H_

#include <stdint.h>

#include <map>
#include <string>
#include <vector>

namespace raid {

enum {
    kMaximumMemberCount = 20,
    kMaximumDungeonPartyCount = 5,
    kStatusBoardEntryCount = 14,
    kRankConditionValueCount = 3,
    kRewardValueCount = 4,
};

struct OptionalInt32 {
    bool present;
    int32_t value;
};

struct RaidListEntry {
    int32_t raid_id;
    std::string script_path;
};

struct RaidEntryCost {
    uint32_t item_id;
    uint32_t item_count;
};

// The target importer preserves three positional rank values. Their business
// meaning remains owned by the rank/reward state machine, not by this schema.
struct RaidRankCondition {
    int32_t values[kRankConditionValueCount];
};

// CLIENT_EA: ImportRaidScript @ 0x02148AE0 reads four positional values for
// each reward entry. Keep them lossless until the reward owner is recovered.
struct RaidRewardEntry {
    std::string reward_kind;
    uint32_t values[kRewardValueCount];
};

struct RaidOperation {
    int32_t block_index;
    int32_t operation_ordinal;
    std::string operation_tag;
    std::vector<std::string> raw_arguments;
};

// CLIENT_LAYOUT: size 0x18, reset owner 0x02144710. The server-side semantic
// object is intentionally independent from the client's 32-bit container ABI.
struct RaidDungeonInfo {
    int32_t index;
    std::string initial_state;
    OptionalInt32 party_member_max;
    int32_t party_max;
    std::string hp_symbol;
    int32_t hp_value;
};

// CLIENT_LAYOUT: size 0xAC, constructor 0x02146830.
struct RaidPhase {
    OptionalInt32 world_map;
    std::string phase_name;
    std::string title_image_path;
    int32_t title_image_value;
    std::vector<RaidRankCondition> rank_conditions;
    std::vector<RaidRewardEntry> clear_reward_entries;
    std::vector<RaidDungeonInfo> dungeons;
    std::vector<RaidOperation> triggers;
    std::vector<RaidOperation> behaviors;
};

// CLIENT_LAYOUT: size 0x64, constructor 0x021495D0.
struct RaidScript {
    int32_t phase_max;
    int32_t raid_member_max;
    int32_t raid_start_minimum_member;
    int32_t waiting_room_values[2];
    int32_t waiting_room_npc_values[2];
    int32_t disconnect_member_wait_time;
    int32_t start_delay_time;
    std::vector<int32_t> phase_time_over_values;
    std::vector<int32_t> phase_break_time_values;
    RaidEntryCost entry_cost;
    std::vector<RaidPhase> phases;
};

struct RaidPoint {
    int32_t x;
    int32_t y;
};

struct RaidStatusBoardEntry {
    int32_t dungeon_index;
    uint32_t x_raw;
    uint32_t y_raw;
    int32_t x;
    int32_t y;
};

struct RaidStatusBoard {
    RaidPoint screen_position;
    RaidPoint video_position;
    std::vector<RaidStatusBoardEntry> entries;
};

struct RaidDefinition {
    RaidListEntry list_entry;
    RaidScript script;
    RaidStatusBoard status_board;
    // Parsed from the script's sibling `<script_path>.symbol` file: symbol
    // name -> wire id used by NOTI582.  The client's status board resolves
    // every PVF symbol through this table, so the server must project runtime
    // symbols with the same ids.
    std::map<std::string, int32_t> symbol_ids;
};

}  // namespace raid

#endif  // OLDSRV_OLD_DATA_PVF_ETC_RAID_RAID_SCRIPT_H_
