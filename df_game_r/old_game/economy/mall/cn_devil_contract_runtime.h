#ifndef OLDSRV_OLD_GAME_ECONOMY_MALL_CN_DEVIL_CONTRACT_RUNTIME_H_
#define OLDSRV_OLD_GAME_ECONOMY_MALL_CN_DEVIL_CONTRACT_RUNTIME_H_

#include <stdint.h>

class CUser;
class Stream;
class ItemVendingMachine;
struct stCeraShopIPGRequest_t;
namespace WongWork { namespace IPG { struct SIPGData; } }

namespace cn_devil_contract_db {
struct Message;
}

namespace cn_devil_contract {

enum Service {
    kGoldCard = 0, kDoubleLottery = 1, kQuestHelper = 2, kBuff = 3,
    kHpMpRecovery = 4, kStaminaRecovery = 5, kAutoRepair = 6,
    kFastLottery = 7, kDailyQuest = 8
};

// These helpers read a server-owned snapshot. CanUse is only a UI/preflight
// hint: a paid limited effect must acquire RequestUse's durable DB claim.
bool IsServiceActive(const CUser* user, unsigned int service);
bool CanUse(const CUser* user, unsigned int service);
bool IsUsePending(const CUser* user, unsigned int service);
uint32_t CurrentGeneration(const CUser* user);
bool HasLoadedSession(const CUser* user);
bool IsServiceActiveAt(const CUser* user, unsigned int service,
                       uint32_t at_time);

// Main-thread callback, once per accepted request. Return true only when the
// gameplay effect has committed, even if a subsequent network send failed.
// Return false after a grant only if NO gameplay mutation occurred; the owner
// can then release that exact receipt. Never retry the original effect here.
typedef bool (*UseCompletion)(CUser*, bool granted, void* context);
typedef void (*DestroyUseContext)(void* context);
// Ownership of context transfers only when this returns true. A caller must
// preserve ordinary paid paths when the contract does not apply. An explicit
// automatic/free request must never fall back to charging money on denial.
bool RequestUse(CUser* user, unsigned int service, uint64_t action_context,
                UseCompletion completion, void* context,
                DestroyUseContext destroy_context);
// A new actual dungeon entry advances this server-owned context. Room changes
// must not call it. Services3/4 (and a free gold card) may use it for deduplication.
void BeginDungeon(CUser* user);
uint64_t CurrentDungeonContext(const CUser* user);

enum PurchaseFlow { kNotContract = 0, kPurchaseDeferred = 1, kPurchaseCommitted = 2 };
PurchaseFlow HandlePurchase(ItemVendingMachine* machine, CUser* user,
    WongWork::IPG::SIPGData* request, WongWork::IPG::SIPGData* response,
    const stCeraShopIPGRequest_t& record, int callback_price);

// Queues the account/region snapshot when a character enters a game channel.
// The successful DB reply always publishes a snapshot, including the all-zero
// inactive image required to clear stale client state after channel changes.
bool BeginSession(CUser* user);
void EndSession(CUser* user);

// Called only after the existing cash transaction has succeeded.  Goods,
// item, group and duration are re-resolved from the server PVF catalog; the
// billing order ID is the idempotency key.
bool BeginPurchasedDailyQuest(CUser* user,
                              uint32_t goods_no,
                              uint32_t item_id,
                              int group_index,
                              uint16_t stack_count,
                              uint8_t gift,
                              const char* order_id);

bool ApplyDatabaseResult(CUser* user,
                         const cn_devil_contract_db::Message& response);

// Main-thread timer hook.  Publishes one all-zero snapshot at expiry and
// removes stale sessions without dereferencing a recycled CUser pointer.
void Tick(uint32_t current_time);

// Dispatch-thread-only short-period purchase driver. Keep ordinary snapshot /
// usage maintenance on the existing minute timer rather than polling all SQL.
void TickPendingPurchases(uint32_t current_time);

// Existing IPGResult -> Inter_IPGResult -> ItemVendingMachine callback. No new
// socket/thread/Inter signal. Its Stream carries the existing DB Message for
// identity/generation fencing; only the DB may authorize the entitlement.
void HandleIPGConfirmation(CUser* user,
    const WongWork::IPG::SIPGData* request,
    const WongWork::IPG::SIPGData* response, Stream* callback);

bool IsDailyQuestActive(const CUser* user, uint32_t current_time);

// Returns false only for a DevilContract authorization/mutual-exclusion
// failure.  The caller completes the existing CMD31 request with its normal
// failure envelope; the still-unproven NOTI720 body is intentionally unused.
bool CanAcceptDailyQuest(CUser* user,
                         int quest_id,
                         uint32_t current_time);

}  // namespace cn_devil_contract

#endif  // OLDSRV_OLD_GAME_ECONOMY_MALL_CN_DEVIL_CONTRACT_RUNTIME_H_
