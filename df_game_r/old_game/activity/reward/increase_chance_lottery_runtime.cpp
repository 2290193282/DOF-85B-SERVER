#include "old_game/activity/reward/increase_chance_lottery_runtime.h"
#include "common/config.h"
#include "old_game/activity/reward/increase_chance_lottery_protocol.h"
#include "old_data/db/event/db_increase_chance_lottery.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/core/lottery_transaction_effect_journal.h"
#include "old_game/player/core/exchange_server_character_cache.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/inventory/item_list.h"
#include "old_game/appearance/pet/creature.h"
#include "old_game/appearance/avatar/avatar_emblem_mutation_runtime.h"
#include "old_game/activity/schedule/lottery_info.h"
#include "old_data/PVF/data/data_manager.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/mt_rand.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/log/format/log_manager.h"

#include <atomic>
#include <chrono>
#include <ctime>
#include <cstring>
#include <map>
#include <memory>

bool CStackableItem::roll_lottery_weight(uint32_t total, uint32_t* value) const {
    if (!value || !total || total > 1000000000u || !limit_cube_random_) return false;
    const unsigned long roll = limit_cube_random_->randInt(total - 1u);
    if (roll >= total) return false;
    *value = static_cast<uint32_t>(roll);
    return true;
}

namespace increase_chance_lottery {
namespace {
namespace db = increase_chance_lottery_db;
namespace wire = increase_chance_lottery_protocol;

struct Pending {
    db::Header header;
    Pool pool;
    InventoryMemory expected_memory, desired_memory;
    CInventory expected, desired;
    lottery_transaction::InventoryEffectJournal effects;
    std::unique_ptr<db::ApplyRequest> request;
    PacketBuf response, state_response, money_response, reset_response;
    CUser* owner;
    uint32_t session_unique_id;
    bool applying, finalizing, terminal_failure;
    std::chrono::steady_clock::time_point started_at;
    Pending() : owner(0), session_unique_id(0), applying(false), finalizing(false),
                terminal_failure(false), started_at(std::chrono::steady_clock::now()) {
        std::memset(&header, 0, sizeof(header));
    }
    bool Snapshot(const CInventory& live) {
        if (!expected.SetInventoryMemory(&expected_memory) ||
            !desired.SetInventoryMemory(&desired_memory) ||
            !expected.copy_transaction_state(live) ||
            !desired.copy_transaction_state(expected)) return false;
        desired.set_parent(0);
        return true;
    }
};
// Transient DB_Q ownership only; the round and deduplication authority are in
// the database, never in a process-lifetime map of acquired item identifiers.
typedef std::map<int, std::unique_ptr<Pending> > PendingMap;
PendingMap pending_by_user;
std::atomic<uint32_t> operation_sequence(1u);
const uint32_t process_nonce = static_cast<uint32_t>(
    std::chrono::high_resolution_clock::now().time_since_epoch().count()) ^
    static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&operation_sequence));

uint64_t NewToken() {
    uint32_t sequence = operation_sequence.fetch_add(1u);
    if (!sequence) sequence = operation_sequence.fetch_add(1u);
    return (static_cast<uint64_t>(std::time(0)) << 32) |
        static_cast<uint64_t>(sequence * 0x9e3779b9u ^ process_nonce);
}

void Trace(const char* stage, const db::Header& h, int result) {
    LogManager::logFormat(1, __FILE__, "FuryLottery", __LINE__,
        "[FURY_LOTTERY] stage=%s char=%u group=%d action=%u result=%d",
        stage, h.charac_no, h.server_group, h.action, result);
}

bool Identity(CUser* user, const db::Header& h) {
    return user && user->GetUID() == h.user_idx &&
        static_cast<uint32_t>(user->get_acc_id()) == h.account_id &&
        static_cast<uint32_t>(user->getCurCharacNo()) == h.charac_no &&
        user->GetServerGroup() == h.server_group;
}

void FailClosed(CUser* user) {
    if (!user) return;
    (void)user->lock4DataLoad();
    user->DisConnSig(static_cast<DISCONN_SIG>(6), false, 0);
}

void FailPending(CUser* user, Pending& p) {
    p.terminal_failure = true;
    FailClosed(user);
    // Retain the live fence until trusted ResetCurCharac/log_out. If native
    // disconnect queue allocation fails, the DispatchThread tick retries and
    // neither another command nor a generic save can use the old graph.
}

bool ReadPool(Pool& pool) {
    std::memset(&pool, 0, sizeof(pool));
    CDataManager* const data = G_CDataManager();
    CItem* const item = data ? data->find_item(kBoxItemId) : 0;
    if (!item || item->is_stackable() != 1) return false;
    const CStackableItem* const source = static_cast<const CStackableItem*>(item);
    if (source->GetItemType() != 13 ||
        !source->verifyStackableAction(static_cast<StackableAction::Type>(kActionType)))
        return false;
    const std::vector<int>& action = source->action_values();
    const LotteryInfo& lottery = source->lottery_info_;
    if (action.size() != 3 || lottery.second_dword != 0 ||
        lottery.pair_values.size() != kPrizeCount ||
        lottery.int_values.size() != kPrizeCount) return false;
    pool.box_item_id = kBoxItemId;
    pool.action_kind = action[0]; pool.reset_after = action[1]; pool.reset_gold = action[2];
    for (unsigned int i = 0; i < kPrizeCount; ++i) {
        pool.prizes[i].item_id = lottery.pair_values[i].first;
        pool.prizes[i].weight = lottery.pair_values[i].second;
        pool.prizes[i].count = lottery.int_values[i];
        CItem* const reward = data->find_item(pool.prizes[i].item_id);
        // Current 10 prizes are stackable vouchers/boxes, not direct avatars
        // or creatures with a separately persisted child-state owner.
        if (!reward || reward->is_stackable() != 1) return false;
    }
    return ValidPool(pool);
}

bool Ready(CUser* user) {
    return user && user->GetUID() >= 0 && user->get_unique_id() != 0 && user->get_acc_id() > 0 &&
        user->getCurCharacNo() > 0 && user->GetServerGroup() >= 0 &&
        user->GetServerGroup() < 18 && !user->isLocked4DataLoad() &&
        user->get_state() == 3 && user->getCurCharacInvenR();
}

int SourceError(CUser* user, int slot) {
    if (!Ready(user) || slot < 1 || slot >= oldsrv::config::kMainInventoryItemCount)
        return 21;
    const Inven_Item& item = user->getCurCharacInvenR()->GetInvenSlot(1, slot);
    if (item.item_id_ != kBoxItemId || item.get_add_info() < 1) return 21;
    CItem* const source = G_CDataManager()->find_item(kBoxItemId);
    if (!source) return 17;
    if (source->getUsableLevel() > user->get_charac_level()) return 14;
    return 0;
}

bool SendPacket(CUser* user, PacketBuf& buffer) {
    PacketGuard packet(&buffer);
    return user && packet.is_finallized() && !packet.getLastError() && user->Send(packet) != 0;
}

void SendError(CUser* user, const db::Header& h, int error) {
    if (!Identity(user, h) || h.action == db::kDisplay) return;
    if (h.action == db::kDraw) {
        (void)user->SendCmdErrorPacket(ENUM_CMDPACKET_USE_LOTTERY_ITEM, error);
    } else {
        PacketGuard response;
        if (wire::BuildResetReply(response, false, false, h.source_slot,
                                  static_cast<uint8_t>(error))) (void)user->Send(response);
    }
}

int Begin(CUser* user, db::Action action, int slot) {
    if (!Ready(user) || pending_by_user.count(user->GetUID()) ||
        avatar_emblem_mutation::HasPendingUser(user->GetUID())) return 17;
    std::unique_ptr<Pending> p(new Pending);
    if (!ReadPool(p->pool) || !p->Snapshot(*user->getCurCharacInvenR())) return 17;
    p->header.magic = db::kMagic; p->header.version = db::kVersion;
    p->header.operation = db::kLoad; p->header.action = action;
    p->header.token = NewToken(); p->header.user_idx = user->GetUID();
    p->header.server_group = user->GetServerGroup();
    p->header.account_id = user->get_acc_id(); p->header.charac_no = user->getCurCharacNo();
    p->header.source_slot = slot;
    p->owner = user;
    p->session_unique_id = static_cast<uint32_t>(user->get_unique_id());
    db::LoadRequest request;
    request.header = p->header; request.pool = p->pool;
    // Put the current dirty native image into the SAME FIFO before fencing
    // future saves. Merely waiting for previously queued saves is not enough.
    if (action != db::kDisplay && user->SaveInventory() != 1) return 17;
    if (action != db::kDisplay) InvalidateCharacterCache(user);
    const int uid = p->header.user_idx;
    pending_by_user.insert(std::make_pair(uid, std::move(p)));
    if (!db::QueueLoad(request)) { pending_by_user.erase(uid); return 17; }
    return 0;
}

bool PersistenceProjection(CUser& user, const CInventory& snapshot,
                           uint8_t (&bytes)[db::kInventoryBytes]) {
    const Inven_Item* const source = snapshot.GetInvenStart(1);
    if (!source) return false;
    Inven_Item equipment[oldsrv::config::kEquipmentTransferItemCount];
    Inven_Item items[oldsrv::config::kMainInventoryItemCount];
    for (int i = 0; i < oldsrv::config::kEquipmentTransferItemCount; ++i) {
        const Inven_Item* const item = snapshot.GetEquipmentSlotR(i);
        if (!item) return false;
        equipment[i] = *item;
    }
    std::memcpy(items, source, sizeof(items));
    CInventory::RemoveKCItem(equipment, items);
    if (user.get_state() == 10) CInventory::RemoveFPItem(equipment, items);
    // Match SaveInventory's persisted projection, while leaving temporary
    // KC/FP/rental objects in the detached live CAS graph. The existing
    // removeRentalItemInfoFromInvenBuf also rewrites rental flags and logs
    // the full bag on inconsistencies, so use its read-only source relation.
    for (int type = 1; type <= 2; ++type) {
        std::vector<InstanceRentalSystem::RentalInfo> rentals;
        if (user.getCurrentCharacRentalInfo(rentals, type) != 1) continue;
        for (size_t i = 0; i < rentals.size(); ++i) {
            int slot = 0; bool equipped = false;
            if (snapshot.CheckExistItemInInventoryOrEquipment(
                    rentals[i].item_id, slot, equipped) != 1 || equipped) continue;
            if (slot < 0 || slot >= oldsrv::config::kMainInventoryItemCount) return false;
            items[slot].reset();
        }
    }
    std::memcpy(bytes, items, sizeof(items));
    return true;
}

int Prepare(CUser* user, Pending& p, const Progress& before) {
    if (!ValidProgress(before) || SourceError(user, p.header.source_slot)) return 17;
    p.request.reset(new db::ApplyRequest);
    db::ApplyRequest& r = *p.request;
    std::memset(&r, 0, sizeof(r));
    r.header = p.header; r.header.operation = db::kApply;
    r.pool = p.pool; r.before = before;
    const int money = p.expected.get_money();
    if (money < 0) return 17;
    r.before_money = money; r.after_money = money;
    PacketGuard response(&p.response);
    if (p.header.action == db::kDraw) {
        const uint32_t total = RemainingWeight(p.pool, before);
        bool automatic = false;
        const CStackableItem* const source = static_cast<const CStackableItem*>(
            G_CDataManager()->find_item(kBoxItemId));
        uint32_t roll = 0;
        if (!source || !source->roll_lottery_weight(total, &roll) ||
            !AdvanceDraw(p.pool, before, roll,
            r.after, r.selected, automatic)) return 17;
        r.automatic_reset = automatic ? 1 : 0;
        const Prize& prize = p.pool.prizes[r.selected - 1];
        Inven_Item reward;
        // Inven_Item::reset deliberately preserves GUID; a newly constructed
        // local has no prior identity. Do not persist indeterminate stack
        // bytes in the immutable reward record before native item creation.
        (void)reward.globally_unique_id_.reset();
        reward.item_id_ = prize.item_id;
        G_CDataManager()->get_item_list()->create_item(
            static_cast<ENUM_ITEM_CREATE_TYPE>(2), reward, prize.count);
        if (reward.item_id_ != static_cast<int>(prize.item_id) ||
            reward.get_add_info() != static_cast<int>(prize.count) ||
            reward.isAvatarItemType() || reward.IsCreatureItemType()) return 17;
        if (!lottery_transaction::PreviewDeleteInventoryItem(p.desired,
            static_cast<INVEN_TYPE>(1), p.header.source_slot, 1,
            static_cast<eItemDelReason>(3), p.effects)) return 17;
        const int slot = lottery_transaction::PreviewInsertInventoryItem(p.desired,
            reward, static_cast<eItemAddReason>(3), p.effects);
        if (slot < 0) return 4;
        std::memcpy(r.reward, &reward, sizeof(reward));
        if (!lottery_transaction::BuildPreparedRewardResponse(response, *user,
            p.header.source_slot, slot, reward, reward.get_add_info())) return 17;
    } else {
        if (r.before_money < p.pool.reset_gold) return 10;
        if (!AdvanceReset(p.pool, before, r.before_money, r.after, r.after_money)) return 17;
        p.desired.set_money(r.after_money);
        p.effects.RecordMoneySubtract(r.after_money, p.pool.reset_gold,
                                       p.pool.reset_gold, 45);
        if (!wire::BuildResetReply(response, true, false, p.header.source_slot)) return 17;
        PacketGuard money_packet(&p.money_response);
        money_packet.put_header(0, ENUM_NOTIPACKET_UPDATE_ITEM_LIST);
        money_packet.put_byte(0); money_packet.put_short(1);
        if (!p.desired.MakeItemPacket(static_cast<INVEN_TYPE>(1), 0, money_packet) ||
            money_packet.getLastError() || !money_packet.finalize(true)) return 17;
    }
    PacketGuard state(&p.state_response);
    if (!wire::BuildState(state, r.after.order,
        r.header.action == db::kDraw && !r.automatic_reset ? r.selected : -1)) return 17;
    if (r.automatic_reset) {
        PacketGuard reset(&p.reset_response);
        if (!wire::BuildResetReply(reset, true, true, p.header.source_slot)) return 17;
    }
    if (!p.effects.Prepare(*user)) return 17;
    if (!PersistenceProjection(*user, p.expected, r.before_inventory) ||
        !PersistenceProjection(*user, p.desired, r.after_inventory)) return 17;
    return db::ValidApply(r) ? 0 : 17;
}

bool Publish(CUser* user, Pending& p) {
    CInventory* const inventory = user->getCurCharacInvenW();
    WongWork::CAvatarItemMgr replaced;
    if (!inventory || !inventory->commit_transaction_state_reversible(
            p.expected, p.desired, replaced)) { FailPending(user, p); return false; }
    if (!SendPacket(user, p.response)) {
        (void)inventory->rollback_transaction_state(p.desired, p.expected, replaced);
        FailPending(user, p); return false;
    }
    // Effects publish only after the durable result and native response were
    // accepted. A later socket failure retains the DB post-image, not a reroll.
    p.effects.Publish(*user);
    bool sent = SendPacket(user, p.state_response);
    if (p.header.action == db::kReset) sent = SendPacket(user, p.money_response) && sent;
    if (p.request->automatic_reset) sent = SendPacket(user, p.reset_response) && sent;
    // The fence must survive until the Finalize SQL ACK, not merely its
    // queue acceptance. Otherwise a later generic save can change state-1's
    // post-image before crash recovery has a trustworthy completion marker.
    p.finalizing = sent;
    if (sent) sent = db::QueueFinalize(p.request->header);
    if (!sent) FailPending(user, p);
    Trace("published", p.header, sent ? 0 : 1);
    return sent;
}

}  // namespace

bool HasPendingUser(int user_idx) { return pending_by_user.count(user_idx) != 0; }

void TickPendingFailures() {
    CGameManager* const manager = G_CGameManager();
    if (!manager) return;
    const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
    for (PendingMap::iterator it = pending_by_user.begin(); it != pending_by_user.end(); ++it) {
        Pending& p = *it->second;
        if (!p.terminal_failure && now - p.started_at < std::chrono::seconds(30)) continue;
        CUser* const user = manager->getUser(p.header.user_idx, 0);
        if (Identity(user, p.header) && user == p.owner &&
            static_cast<uint32_t>(user->get_unique_id()) == p.session_unique_id)
            FailPending(user, p);
    }
}

void ClearLiveSidecar(CUser* user) {
    if (!user) return;
    PendingMap::iterator found = pending_by_user.find(user->GetUID());
    if (found != pending_by_user.end() && found->second->owner == user)
        pending_by_user.erase(found);
}

void InvalidateCharacterCache(CUser* user) {
    if (!user || user->getCurCharacNo() <= 0) return;
    user->SetValidLastLoginCharac(false);
    user->SetLoadRentalInfoFromExchange(false);
    exchange_server::CCacheCharacterMgr* const cache =
        exchange_server::GetInstanceCacheCharacterMgr();
    CACHE_CHARACTER_TYPE* old = 0;
    if (cache && cache->GetCacheCharacter(user->getCurCharacNo(), &old, true) == 1 && old)
        exchange_server::FreeCharacterMemory(old);
}

int Draw(CUser* user, unsigned short phase, int slot) {
    // Current UI's draw button writes phase 0; no alternate action 117 mode
    // is inferred from generic lottery's legacy phase-1 compatibility.
    if (phase != 0) return 17;
    const int error = SourceError(user, slot);
    return error ? error : Begin(user, db::kDraw, slot);
}

void LoadState(CUser* user) {
    if (!user) return;
    // Called once after this selection's final data-load unlock. Replace any
    // disconnected selection's transient owner even for the SAME character.
    // Its old DB result cannot match the newly allocated token/generation.
    pending_by_user.erase(user->GetUID());
    if (Ready(user)) {
        const int result = Begin(user, db::kDisplay, -1);
        if (result) {
            db::Header h = {}; h.charac_no = user->getCurCharacNo();
            h.server_group = user->GetServerGroup(); Trace("load-queue-failed", h, result);
        }
    }
}

int ResetDispatcher::dispatch_sig(CUser* user, PacketBuf& packet) {
    wire::ResetRequest request;
    if (!wire::ReadResetRequest(packet, &request)) return 0;
    int error = request.item_id == kBoxItemId ? SourceError(user, request.slot) : 21;
    if (!error) error = Begin(user, db::kReset, request.slot);
    if (error && user) {
        PacketGuard response;
        if (wire::BuildResetReply(response, false, false, request.slot,
                                  static_cast<uint8_t>(error))) (void)user->Send(response);
    }
    return 0;
}
int ResetDispatcher::read(PacketBuf&, MSG_BASE&) { return 0; }
int ResetDispatcher::process(CUser*, MSG_BASE&, ParamBase&) { return 0; }

}  // namespace increase_chance_lottery

int increase_chance_lottery_db::Reply::dispatch_sig(CUser*, char* payload, int length) {
    using namespace increase_chance_lottery;
    if (!payload || length != static_cast<int>(sizeof(Result))) return 0;
    Result result; std::memcpy(&result, payload, sizeof(result));
    if ((result.header.operation != kLoad && result.header.operation != kApply &&
         result.header.operation != kFinalize) ||
        !ValidHeader(result.header, static_cast<Operation>(result.header.operation)) ||
        result.code > kRecoveryPending) return 0;
    PendingMap::iterator found = pending_by_user.find(result.header.user_idx);
    if (found == pending_by_user.end()) return 0;
    Pending& p = *found->second;
    if (p.terminal_failure) return 0;
    Header expected = p.header;
    expected.operation = p.finalizing ? kFinalize : p.applying ? kApply : kLoad;
    if (std::memcmp(&expected, &result.header, sizeof(expected)) != 0) return 0;
    CGameManager* const manager = G_CGameManager();
    CUser* const user = manager ? manager->getUser(p.header.user_idx, 0) : 0;
    if (!Identity(user, p.header) || user != p.owner ||
        static_cast<uint32_t>(user->get_unique_id()) != p.session_unique_id) {
        pending_by_user.erase(found); return 0;
    }
    // ResetCurCharac removes the old owner and new network sessions have a
    // different native unique id. A STILL matching owner that changed state
    // mid-operation must reload; silently releasing its fence is not safe.
    if (!Ready(user)) { FailPending(user, p); return 0; }
    if (result.code != kSuccess) {
        Trace("db-rejected", p.header, result.code);
        if (p.finalizing || result.code == kConflict || result.code == kInvalid || result.code == kRecoveryPending)
            FailPending(user, p);
        else SendError(user, p.header, 17);
        if (!p.terminal_failure) pending_by_user.erase(found);
        return 0;
    }
    if (!ValidProgress(result.progress)) {
        FailPending(user, p); return 0;
    }
    if (p.header.action == kDisplay) {
        PacketGuard state(&p.state_response);
        if (!increase_chance_lottery_protocol::BuildState(state, result.progress.order, -1) ||
            !SendPacket(user, p.state_response)) FailPending(user, p);
        if (!p.terminal_failure) pending_by_user.erase(found);
        return 0;
    }
    if (!p.applying) {
        const int error = Prepare(user, p, result.progress);
        if (error) { SendError(user, p.header, error); pending_by_user.erase(found); return 0; }
        p.applying = true;
        if (!QueueApply(*p.request)) {
            SendError(user, p.header, 17); pending_by_user.erase(found);
        }
        return 0;
    }
    if (!p.request || !SameProgress(result.progress, p.request->after)) FailPending(user, p);
    else if (!p.finalizing && Publish(user, p)) return 0;
    if (!p.terminal_failure) pending_by_user.erase(found);
    return 0;
}
