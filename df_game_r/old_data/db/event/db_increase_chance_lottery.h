#ifndef OLDSRV_DB_INCREASE_CHANCE_LOTTERY_H_
#define OLDSRV_DB_INCREASE_CHANCE_LOTTERY_H_

#include "common/config.h"
#include "old_data/db/core/db_dispatcher.h"
#include "old_data/db/legacy_dispatch/sig_dispatcher.h"
#include "old_game/activity/reward/increase_chance_lottery_policy.h"

namespace increase_chance_lottery_db {
enum { kDbSignal = 802, kMagic = 0x594c5246, kVersion = 1,
       kInventoryBytes = oldsrv::config::kMainInventoryItemCount *
                         oldsrv::config::kInventoryItemRecordSize,
       kItemBytes = oldsrv::config::kInventoryItemRecordSize };
enum Operation { kLoad = 1, kApply = 2, kFinalize = 3 };
enum Action { kDisplay = 0, kDraw = 1, kReset = 2 };
enum Code { kSuccess = 0, kInvalid = 1, kConflict = 2,
            kDatabaseFailure = 3, kRecoveryPending = 4 };

// Pointer-free native DB_Q payloads. Apply is intentionally larger than a
// normal 16 KiB Stream: QueueApply MUST acquire the original BigStreamPool.
#pragma pack(push, 1)
struct Header {
    uint32_t magic, version, operation, action;
    uint64_t token;
    int32_t user_idx, server_group;
    uint32_t account_id, charac_no;
    int32_t source_slot;
};
struct LoadRequest {
    Header header;
    increase_chance_lottery::Pool pool;
};
struct ApplyRequest {
    Header header;
    increase_chance_lottery::Pool pool;
    increase_chance_lottery::Progress before, after;
    uint32_t before_money, after_money;
    uint8_t selected, automatic_reset;
    uint16_t reserved;
    uint8_t reward[kItemBytes];
    uint8_t before_inventory[kInventoryBytes];
    uint8_t after_inventory[kInventoryBytes];
};
struct Result {
    Header header;
    uint32_t code;
    increase_chance_lottery::Progress progress;
};
#pragma pack(pop)
static_assert(sizeof(Header) == 44 && kInventoryBytes == 21472 && kItemBytes == 61,
              "Fury native identity/inventory ABI drift");
static_assert(sizeof(LoadRequest) == 180 && sizeof(ApplyRequest) == 43227 &&
              sizeof(Result) == 63, "Fury version-1 payload extent drift");
static_assert(sizeof(ApplyRequest) > 16384 && sizeof(ApplyRequest) + 8 < 65536,
              "Fury full images require the native BigStream capacity");

bool ValidHeader(const Header& header, Operation operation);
bool ValidApply(const ApplyRequest& request);
bool QueueLoad(const LoadRequest& request);
bool QueueApply(const ApplyRequest& request);
bool QueueFinalize(const Header& applied_header);
// DB_Q login barrier, before inventory is read. Persisted results, never a new
// random draw, repair incomplete MyISAM domain writes; ownership is rechecked.
bool RecoverPendingForCharacter(int server_group, uint32_t charac_no);

class Database : public DBDispatcher {
public:
    virtual bool dispatch(int signal, int user_idx, Stream* stream);
};
class Reply : public ISigDispatcher {
public:
    virtual int dispatch_sig(CUser* user, char* payload, int payload_size);
};
}  // namespace increase_chance_lottery_db
#endif
