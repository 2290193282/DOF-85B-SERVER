#ifndef CN12_JUMPING_CREATION_STORE_H_
#define CN12_JUMPING_CREATION_STORE_H_

#include <stdint.h>
#include <stddef.h>
#include <string>
#include <vector>

namespace cn12_jumping_creation_store {

static const uint64_t kCampaign = UINT64_C(2026092710028);
enum { kPlanVersion = 1, kMaximumPlanBytes = 131072, kChunkBytes = 4096,
       kLegacyPayloadBytes = 0x5cdc, kMaximumSlots = 36 };
typedef std::vector<uint8_t> Bytes;
typedef std::vector<std::string> Row;
typedef std::vector<Row> Rows;

enum Table { kInfo, kStat, kInventory, kExpand, kSkill, kPvp, kQuest,
             kNpc, kMemberDungeon, kTableCount };

// Values have a fixed, allowlisted positional schema (see ColumnNames).
// Numbers are canonical decimal strings, blobs/names are exact byte strings.
// No table names, column names or SQL expressions can enter the journal.
struct Plan {
    uint32_t version;
    uint32_t account_id;
    uint32_t job;
    uint32_t slot_limit;
    uint32_t created_at;
    Row values[kTableCount];
    Bytes original_payload; // Frozen legacy SIG plus validated extension.
    Plan();
};

const char* ColumnNames(Table table);
bool ValidatePlan(const Plan& plan);
bool EncodePlan(const Plan& plan, Bytes* output);
bool DecodePlan(const Bytes& input, Plan* output);

// Query must copy every requested column before another query replaces the
// result. SQL NULL is rejected. Execute reports the immediate affected count.
// Implementations may reconnect; all writes also contain a connection/lock
// predicate so a transparently retried write cannot escape its pinned owner.
class Database {
public:
    virtual ~Database() {}
    virtual bool Execute(const std::string& sql, uint64_t* affected) = 0;
    virtual bool Query(const std::string& sql, size_t columns, Rows* rows) = 0;
    virtual bool Sha256(const Bytes& bytes, std::string* digest32) = 0;
    virtual void ResetUncertainSession() = 0;
};

struct Routes {
    std::string game_schema;
    std::string inventory_schema;
    std::string quota_schema; // Account-global, not one independent quota per shard.
    Routes(const std::string& game, const std::string& inventory,
           const std::string& quota = "taiwan_login");
    bool Valid() const;
};

// Root integration must explicitly establish each contract. Default is off;
// a table existing does not imply that all load/cache/delete guards are ready.
struct IntegrationGate {
    bool schema_verified;
    bool ready_filters_installed;
    bool ordinary_create_uses_same_account_lock;
    bool pending_delete_and_save_guards_installed;
    bool versioned_view_publication_and_recovery_installed;
    IntegrationGate();
    bool Ready() const;
};

// Reuse this exact lease around ordinary count+insert and jumping reservation.
// Uses one advisory lock per game schema/account, not per activity. Caller
// must not perform unrelated queries on its shared DB connection concurrently.
class AccountCreationLease {
public:
    AccountCreationLease(Database& db, const Routes& routes, uint32_t account);
    ~AccountCreationLease();
    bool Acquire();
    bool StillOwned();
    std::string GuardPredicate() const;
    uint32_t connection_id() const { return connection_id_; }
private:
    AccountCreationLease(const AccountCreationLease&);
    AccountCreationLease& operator=(const AccountCreationLease&);
    Database& db_;
    std::string lock_name_;
    uint32_t connection_id_;
    bool attempted_;
    bool held_;
};

// Must durably merge/rebuild charac_view from ready characters under the
// account lease and fence stale whole-blob writers. Repeated calls for the
// same charac_no must be idempotent; true means the durable view is verified.
// Do not send packets or enqueue ordinary create-gift mail in this callback.
class Publisher {
public:
    virtual ~Publisher() {}
    virtual bool PublishReady(const Plan& plan, uint32_t charac_no,
                              AccountCreationLease& lease) = 0;
};

enum Status {
    kSuccess, kNotReady, kInvalidPlan, kBusy, kDatabaseFailure,
    kQuotaUsed, kPendingOtherRequest, kConflict, kPublicationPending
};
struct Result {
    Status status;
    uint32_t charac_no;
    bool newly_reserved;
    bool already_ready;
    Bytes frozen_payload; // Success only; legacy SIG + strict extension.
    Result(Status s = kDatabaseFailure, uint32_t c = 0)
        : status(s), charac_no(c), newly_reserved(false), already_ready(false) {}
};

class Store {
public:
    Store(Database& db, const Routes& routes, const IntegrationGate& gate,
          Publisher* publisher);
    Result CreateOrResume(const Plan& requested);
    Result Recover(uint32_t account_id);
    // A pending journal occupies the one opportunity, but is resumable and is
    // never represented as a successful character. No deletion refunds quota.
    bool ReadEligibility(uint32_t account_id, bool* remaining,
                         bool* pending, uint32_t* charac_no);
private:
    Result Run(uint32_t account_id, const Plan* requested);
    Database& db_;
    Routes routes_;
    IntegrationGate gate_;
    Publisher* publisher_;
};

} // namespace cn12_jumping_creation_store
#endif
