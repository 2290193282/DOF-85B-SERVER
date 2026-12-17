#ifndef OLDSRV_OLD_DATA_DB_DUNGEON_TOD_DAILY_CLEAR_CONTRACT_H_
#define OLDSRV_OLD_DATA_DB_DUNGEON_TOD_DAILY_CLEAR_CONTRACT_H_

#include <stdint.h>

namespace tod_daily_clear {

enum {
    // Taiwan inner codes 38/39/40 are already owned by raid/lucky features.
    kTaiwanInnerCode = 41,
    kMagic = 0x43444f54u,  // "TODC" as a little-endian integer.
    kVersion = 1,
    kDailyMaximum = 3,
};

enum Operation { kLoad = 1, kCommit = 2 };
enum Result {
    kPending = 0,
    kOk = 1,
    kQuota = 2,
    kStaleEpoch = 3,
    kDatabaseFailure = 4,
    kConflict = 5,
};

#pragma pack(push, 4)
// Pointer-free request and reply. The outer Taiwan envelope uses user_idx=-1;
// reply_uid/session_id/generation/serial must be checked by the game owner
// before applying an asynchronous ACK to a possibly recycled CUser slot.
struct Message {
    uint32_t magic;
    uint16_t version;
    uint16_t operation;
    uint32_t result;
    uint32_t account_id;
    uint32_t charac_no;
    int32_t server_group;
    int32_t reply_uid;
    uint32_t session_id;
    uint32_t generation;
    uint32_t serial;
    uint32_t day_epoch;
    // kCommit: the actual dungeon floor cleared, 1..100. This equals the
    // post-ClearLayer TOD last_clear_layer, including the 100 -> 1 wrap.
    uint32_t cleared_layer;
    // kCommit: post-ClearLayer server epoch; never client-provided.
    uint32_t clear_time;
    // kCommit: stable per-clear idempotency key. All zero is forbidden.
    uint32_t clear_token[4];
    // Request: completed_count=0, last_clear_layer=cleared_layer for commit,
    // last_clear_time=0. Reply: all three are DB-authoritative state.
    uint32_t completed_count;
    uint32_t last_clear_layer;
    uint32_t last_clear_time;
};
#pragma pack(pop)

static_assert(sizeof(Message) == 80u, "TOD daily clear request/reply ABI drift");

inline bool HasToken(const uint32_t (&token)[4]) {
    return (token[0] | token[1] | token[2] | token[3]) != 0u;
}

inline bool ValidRequest(const Message& message) {
    if (message.magic != kMagic || message.version != kVersion ||
        message.result != kPending || !message.account_id ||
        !message.charac_no || message.server_group < 0 ||
        message.server_group >= 18 || message.reply_uid < 0 ||
        !message.generation || !message.serial || !message.day_epoch ||
        message.completed_count || message.last_clear_time) {
        return false;
    }
    if (message.operation == kLoad) {
        return !message.cleared_layer && !message.clear_time &&
               !message.last_clear_layer && !HasToken(message.clear_token);
    }
    return message.operation == kCommit &&
           message.cleared_layer >= 1u && message.cleared_layer <= 100u &&
           message.last_clear_layer == message.cleared_layer &&
           message.clear_time != 0u && HasToken(message.clear_token);
}

inline bool ValidReply(const Message& message) {
    return message.magic == kMagic && message.version == kVersion &&
           (message.operation == kLoad || message.operation == kCommit) &&
           message.result >= kOk && message.result <= kConflict &&
           message.account_id && message.charac_no &&
           message.server_group >= 0 && message.server_group < 18 &&
           message.reply_uid >= 0 && message.generation && message.serial &&
           message.day_epoch && message.completed_count <= kDailyMaximum &&
           message.last_clear_layer <= 100u;
}

}  // namespace tod_daily_clear

#endif  // OLDSRV_OLD_DATA_DB_DUNGEON_TOD_DAILY_CLEAR_CONTRACT_H_
