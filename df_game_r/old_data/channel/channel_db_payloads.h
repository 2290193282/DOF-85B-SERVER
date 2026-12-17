#ifndef OLDSRV_OLD_DATA_CHANNEL_CHANNEL_DB_PAYLOADS_H_
#define OLDSRV_OLD_DATA_CHANNEL_CHANNEL_DB_PAYLOADS_H_

#include <stddef.h>
#include <stdint.h>

#include "common/config.h"

#pragma pack(push, 1)

// IDA wire type: SIG_INSERT_CHANNEL (0x5c).
struct SIG_INSERT_CHANNEL {
    int32_t gc_no;
    uint8_t reserved_04[2];
    char gc_ip[16];
    uint16_t gc_port;
    int16_t gc_max;
    char gc_game;
    char gc_channel[30];
    int16_t gc_ch_group;
    char gc_channeltype[25];
    int32_t gc_type;
    int32_t server_group;
};

// The recovered 0828 signal was 0x3a with seven named job counters and four
// reserved dwords.  The local DNF12 producer/consumer contract carries all 13
// counters and is 0x42 bytes; this signal never crosses the client boundary.
struct SIG_UPDATE_CHANNEL {
    int32_t gc_no;
    int16_t gc_now;
    int32_t occupation_counts[oldsrv::config::kCharacterJobCount];
    int32_t hangame_count;
    int32_t nexon_count;
};

// IDA wire type: SIG_DELETE_CHANNEL (0x0c).
struct SIG_DELETE_CHANNEL {
    int32_t gc_no;
    int32_t server_group;
    int32_t reserved_result;
};

// IDA wire type: SIG_UPDATE_DETAIL_CHANNEL (0x10).
struct SIG_UPDATE_DETAIL_CHANNEL {
    int32_t player_status;
    int32_t dungeon_index;
    int32_t channel_no;
    int32_t occ_count;
};

// IDA wire type: SIG_UPDATE_STATISTIC4LEV (0x124).  Index zero is the
// channel number; the original dispatcher reads the configured legacy level
// 2..71 and the occurrence time from dword 72.
struct SIG_UPDATE_STATISTIC4LEV {
    int32_t channel_no;
    int32_t reserved_dword_04;
    int32_t level_counts[oldsrv::config::kChannelLevelStatisticCount];
    int32_t occ_time;
};

#pragma pack(pop)

typedef char SIG_INSERT_CHANNEL_Size_Must_Be_0x5c[
    (sizeof(SIG_INSERT_CHANNEL) == 0x5c) ? 1 : -1];
typedef char SIG_UPDATE_CHANNEL_Size_Must_Match_Job_Count[
    (sizeof(SIG_UPDATE_CHANNEL) ==
     sizeof(int32_t) * (3 + oldsrv::config::kCharacterJobCount) +
         sizeof(int16_t))
        ? 1
        : -1];
typedef char SIG_UPDATE_CHANNEL_Size_Must_Be_0x42[
    (sizeof(SIG_UPDATE_CHANNEL) == 0x42) ? 1 : -1];
typedef char SIG_UPDATE_CHANNEL_Job_Counts_Offset_Must_Be_0x06[
    (offsetof(SIG_UPDATE_CHANNEL, occupation_counts) == 0x06) ? 1 : -1];
typedef char SIG_UPDATE_CHANNEL_Hangame_Offset_Must_Be_0x3A[
    (offsetof(SIG_UPDATE_CHANNEL, hangame_count) == 0x3A) ? 1 : -1];
typedef char SIG_UPDATE_CHANNEL_Nexon_Offset_Must_Be_0x3E[
    (offsetof(SIG_UPDATE_CHANNEL, nexon_count) == 0x3E) ? 1 : -1];
typedef char SIG_DELETE_CHANNEL_Size_Must_Be_0x0c[
    (sizeof(SIG_DELETE_CHANNEL) == 0x0c) ? 1 : -1];
typedef char SIG_UPDATE_DETAIL_CHANNEL_Size_Must_Be_0x10[
    (sizeof(SIG_UPDATE_DETAIL_CHANNEL) == 0x10) ? 1 : -1];
typedef char SIG_UPDATE_STATISTIC4LEV_Size_Must_Match_Config[
    (sizeof(SIG_UPDATE_STATISTIC4LEV) ==
     sizeof(int32_t) *
         (3 + oldsrv::config::kChannelLevelStatisticCount))
        ? 1
        : -1];

#endif  // OLDSRV_OLD_DATA_CHANNEL_CHANNEL_DB_PAYLOADS_H_
