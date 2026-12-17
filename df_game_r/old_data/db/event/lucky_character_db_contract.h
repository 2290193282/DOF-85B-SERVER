#ifndef OLDSRV_OLD_DATA_DB_EVENT_LUCKY_CHARACTER_DB_CONTRACT_H_
#define OLDSRV_OLD_DATA_DB_EVENT_LUCKY_CHARACTER_DB_CONTRACT_H_

#include <stdint.h>

namespace lucky_character_db {

enum {
    // 38 and 39 are existing raid reward owners outside the old common enum.
    kTaiwanInnerCode = 40,
    kMessageMagic = 0x4b43554cu,  // "LUCK" in little-endian memory.
    kMessageVersion = 1,
    kMaximumSnapshotRows = 128,
};

#pragma pack(push, 4)

// Entirely process-global: Taiwan's outer DB_Q/DISPATCH_Q envelopes both use
// user_idx=-1.  No CUser pointer, account id or player-owned data crosses
// this boundary.  Token rejects reordered timer replies.
struct Header {
    uint32_t magic;
    uint16_t version;
    uint16_t reserved;
    uint32_t token;
    int32_t server_group;
    uint64_t now_epoch;
};

struct Request {
    Header header;
};

struct Row {
    int16_t job_id;
    // -1 covers every advancement; 0 is base class, 1..15 select a transfer
    // and include its awakenings according to the existing grow-type owner.
    int16_t grow_type;
    uint64_t starts_at_epoch;
    uint64_t ends_at_epoch;
};

struct Result {
    Header header;
    // 1 means a complete, validated snapshot.  Failure never publishes a
    // partial set; row_count is zero and the game owner retains/ages its last
    // known snapshot until the next minute's DB_Q refresh.
    uint8_t success;
    uint8_t reserved;
    uint16_t row_count;
    Row rows[kMaximumSnapshotRows];
};

#pragma pack(pop)

static_assert(sizeof(Header) == 24u, "lucky schedule header ABI drift");
static_assert(sizeof(Request) == 24u, "lucky schedule request ABI drift");
static_assert(sizeof(Row) == 20u, "lucky schedule row ABI drift");
static_assert(sizeof(Result) == 2588u, "lucky schedule result ABI drift");

inline bool IsValidServerGroup(int group) {
    return (group >= 0 && group < 18) || group == 99 || group == 100;
}

inline bool IsValidHeader(const Header& header) {
    return header.magic == kMessageMagic &&
           header.version == kMessageVersion && header.reserved == 0u &&
           header.token != 0u && IsValidServerGroup(header.server_group) &&
           header.now_epoch != 0u;
}

inline bool IsValidRequest(const Request& request) {
    return IsValidHeader(request.header);
}

inline bool IsValidRow(const Row& row, uint64_t now_epoch) {
    return row.job_id >= 0 && row.job_id <= 12 &&
           row.grow_type >= -1 && row.grow_type <= 15 &&
           row.starts_at_epoch < row.ends_at_epoch &&
           row.starts_at_epoch <= now_epoch && now_epoch < row.ends_at_epoch;
}

inline bool IsValidResult(const Result& result) {
    if (!IsValidHeader(result.header) || result.success > 1u ||
        result.reserved != 0u || result.row_count > kMaximumSnapshotRows ||
        (!result.success && result.row_count != 0u)) {
        return false;
    }
    for (uint16_t index = 0; index < result.row_count; ++index) {
        if (!IsValidRow(result.rows[index], result.header.now_epoch)) {
            return false;
        }
    }
    return true;
}

}  // namespace lucky_character_db

#endif  // OLDSRV_OLD_DATA_DB_EVENT_LUCKY_CHARACTER_DB_CONTRACT_H_
