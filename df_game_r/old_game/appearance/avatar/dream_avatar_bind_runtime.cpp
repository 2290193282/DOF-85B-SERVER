#include "old_game/appearance/avatar/dream_avatar_bind_runtime.h"

#include "common/config.h"
#include "common/manager/game_manager.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/system_time.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_data/db/avatar_aura/dream_avatar_bind_db.h"
#include "old_game/appearance/avatar/dream_avatar_bind_catalog.h"
#include "old_game/appearance/pet/creature.h"
#include "old_game/economy/equipment/cn_rental_runtime.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/player/core/cuser.h"

#include <atomic>
#include <chrono>
#include <climits>
#include <cstring>
#include <ctime>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <vector>

namespace dream_avatar_bind {
namespace {

enum { kMainInventory = 1, kAvatarInventory = 2, kTimeoutSeconds = 30,
       kMaximumPending = 1024, kGenericFailure = 1 };
enum Phase { kPrepared, kAwaitApply, kAwaitFinalize, kIsolated, kFinished };

struct Pending {


    Pending()
        : owner(0), result_slot(0), queued_at(0u), finalize_queued(false),
          phase(kPrepared), response_sent(false) {
        std::memset(&db, 0, sizeof(db));
        std::memset(&request, 0, sizeof(request));
    }


    std::recursive_mutex gate;
    InventoryMemory expected_memory;
    InventoryMemory desired_memory;
    CInventory expected;
    CInventory desired;
    WongWork::CAvatarItemMgr committed_token;
    WongWork::CAvatarItemMgr replaced_manager;
    dream_avatar_bind_db::ApplyRequest db;
    dream_avatar_bind_protocol::Request request;
    CUser* owner;
    int result_slot;
    uint32_t queued_at;
    bool finalize_queued;
    Phase phase;
    bool response_sent;
};

typedef std::shared_ptr<Pending> PendingPtr;
std::mutex g_map_gate;
std::map<int, PendingPtr> g_pending;
std::atomic<uint32_t> g_sequence(1u);


uint32_t ProcessNonce() {
    const uint64_t ticks = static_cast<uint64_t>(
        std::chrono::high_resolution_clock::now().time_since_epoch().count());
    const uintptr_t address = reinterpret_cast<uintptr_t>(&g_sequence);
    const uint32_t value = static_cast<uint32_t>(ticks) ^
                          static_cast<uint32_t>(ticks >> 32u) ^
                          static_cast<uint32_t>(address);
    return value == 0u ? 0x9e3779b9u : value;
}

const uint32_t g_nonce = ProcessNonce();


uint32_t NextGeneration() {
    uint32_t value = g_sequence.fetch_add(1u, std::memory_order_relaxed);
    if (value == 0u) value = g_sequence.fetch_add(1u, std::memory_order_relaxed);
    return value;
}


PendingPtr Find(int user_idx) {
    std::lock_guard<std::mutex> guard(g_map_gate);
    const std::map<int, PendingPtr>::const_iterator found = g_pending.find(user_idx);
    return found == g_pending.end() ? PendingPtr() : found->second;
}


void Remove(const PendingPtr& pending) {
    std::lock_guard<std::mutex> guard(g_map_gate);
    const std::map<int, PendingPtr>::iterator found =
        g_pending.find(pending->db.header.owner_user_idx);
    if (found != g_pending.end() && found->second == pending) g_pending.erase(found);
}


bool SameOwner(CUser* user, const Pending& pending) {
    return user && user == pending.owner &&
           user->GetUID() == pending.db.header.owner_user_idx &&
           user->get_acc_id() > 0 && user->getCurCharacNo() > 0 &&
           static_cast<uint32_t>(user->get_acc_id()) == pending.db.header.account_id &&
           static_cast<uint32_t>(user->getCurCharacNo()) == pending.db.header.charac_no &&
           user->GetServerGroup() == pending.db.header.server_group;
}


CUser* OnlineOwner(const Pending& pending) {
    CGameManager* const manager = G_CGameManager();
    CUser* const user = manager ? manager->getUser(pending.db.header.owner_user_idx, 0) : 0;
    return SameOwner(user, pending) ? user : 0;
}


void Isolate(const PendingPtr& pending) {
    // Retain the pending save fence until teardown. An unknown DB result is
    // never exposed as an ordinary retryable failure or a second grant.
    pending->phase = kIsolated;
    CUser* const user = OnlineOwner(*pending);
    if (user) {
        (void)user->lock4DataLoad();
        user->DisConnSig(static_cast<DISCONN_SIG>(6), false, 0);
    }
}


bool CompoundEnabled(const CItem* item) {
    typedef bool (*AvatarFunctionSlot)(const CItem*, ENUM_AVATAR_FUNC_FILTER);
    if (!item || !item->vtable_) return false;
    const AvatarFunctionSlot enabled = reinterpret_cast<AvatarFunctionSlot>(
        item->vtable_->slots_6_through_9[3]);
    return enabled && enabled(item, static_cast<ENUM_AVATAR_FUNC_FILTER>(1));
}


bool CopyAgency(const char* source, char* target) {
    if (!source || !target) return false;
    size_t length = 0u;
    while (length < dream_avatar_bind_db::kAgencyBytes && source[length] != '\0') ++length;
    if (length >= dream_avatar_bind_db::kAgencyBytes) return false;
    std::memset(target, 0, dream_avatar_bind_db::kAgencyBytes);
    std::memcpy(target, source, length);
    return true;
}


bool FillMaterial(CUser* user, const CInventory& inventory,
                  const dream_avatar_bind_protocol::Material& supplied,
                  dream_avatar_bind_db::Material& output) {
    if (inventory.CheckValidSlot(kAvatarInventory, supplied.slot) != 1) return false;
    const Inven_Item* const item = inventory.GetInvenRef(kAvatarInventory, supplied.slot);
    if (!item || !item->isAvatarItemType() || item->item_id_ <= 0 ||
        static_cast<uint32_t>(item->item_id_) != supplied.item_id ||
        item->get_add_info() <= 0 || item->seal_or_state_ != 0u ||
        item->amplify_option_.GetLock() != 0 ||
        item->upgrade_separate_.IsTradeRestriction() ||
        WongWork::CAvatarItemMgr::IsTempKey(item->get_add_info())) return false;
    if (user->CheckItemLock(kAvatarInventory, supplied.slot)) return false;
    CItem* const prototype = G_CDataManager()->find_item(item->item_id_);
    if (!prototype || !prototype->vtable_ || !prototype->vtable_->is_avatar_item(prototype) ||
        prototype->get_grade() != 2 || prototype->get_rarity() < 0 ||
        prototype->get_rarity() > 1 ||
        !prototype->check_job_type(static_cast<char>(user->get_charac_job())) ||
        prototype->GetRentalServiceType() != 0 ||
        cn_rental::IsRentalItem(item->item_id_) ||
        cn_rental::HasRegisteredLease(user, supplied.item_id) ||
        !CompoundEnabled(prototype)) return false;
    const int part = prototype->vtable_->get_item_type(prototype);
    if (part < 0 || part >= dream_avatar_bind_catalog::kPartCount) return false;
    const WongWork::CAvatarItemMgr* const manager = inventory.GetAvatarItemMgrR();
    if (!manager || manager->GetExpireDate(item->get_add_info()) != 0 ||
        manager->GetRegistTime(item->get_add_info()) < 0) return false;
    // Every selected item must be in the bag and not referenced by equipped
    // avatar slots, even if an inconsistent image repeats the same DB UI id.
    for (int slot = 0; slot < oldsrv::config::kAvatarEquipmentTypeCount; ++slot) {
        const Inven_Item* const equipped = inventory.GetInvenRef(0, slot);
        if (equipped && equipped->isAvatarItemType() && equipped->item_id_ &&
            equipped->get_add_info() == item->get_add_info()) return false;
    }
    output.ui_id = static_cast<uint32_t>(item->get_add_info());
    output.item_id = supplied.item_id;
    output.slot = static_cast<uint16_t>(supplied.slot + oldsrv::config::kAvatarInventorySlotBase);
    output.stat = 0u;
    output.item_lock_key = 0u;
    output.expire_date = 0;
    return CopyAgency(manager->GetIPGAgencyNo(item->get_add_info()), output.ipg_agency_no);
}


bool Prepare(CUser* user, const dream_avatar_bind_protocol::Request& request,
             Pending& pending) {
    if (!user || user->get_state() != 3 || !user->getCurCharacR() ||
        user->CheckInTrade() || user->GetUID() < 0 || user->get_acc_id() <= 0 ||
        user->getCurCharacNo() <= 0 || user->GetServerGroup() < 0 ||
        user->GetServerGroup() >= 18 || request.mode != 0u ||
        request.material_count != dream_avatar_bind_db::kMaterialCount ||
        request.option > 0xffu || !G_CDataManager()) return false;
    CInventory* const inventory = user->getCurCharacInvenW();
    if (!inventory || inventory->CheckValidSlot(kMainInventory, request.recipe_slot) != 1) return false;
    const Inven_Item* const recipe = inventory->GetInvenRef(kMainInventory, request.recipe_slot);
    if (!recipe || recipe->item_id_ != dream_avatar_bind_catalog::kRecipeItem ||
        recipe->get_add_info() <= 0 || recipe->amplify_option_.GetLock() != 0 ||
        recipe->upgrade_separate_.IsTradeRestriction()) return false;
    if (user->CheckItemLock(kMainInventory, request.recipe_slot)) return false;
    CItem* const raw_recipe = G_CDataManager()->find_item(recipe->item_id_);
    if (!raw_recipe || raw_recipe->is_stackable() != 1) return false;
    const CStackableItem* const recipe_prototype = static_cast<const CStackableItem*>(raw_recipe);
    const int exact_values[5] = {0, 8, 2, 0, 0};
    const std::vector<int>& values = recipe_prototype->action_values();
    if (recipe_prototype->stackable_action_type_ != dream_avatar_bind_catalog::kActionType ||
        values.size() != 5u) return false;
    for (size_t index = 0u; index < 5u; ++index) {
        if (values[index] != exact_values[index]) return false;
    }
    int result_part = -1;
    if (!dream_avatar_bind_catalog::FindResult(user->get_charac_job(), request.result_item,
                                              &result_part)) return false;
    CItem* const raw_result = G_CDataManager()->find_item(static_cast<int>(request.result_item));
    if (!raw_result || !raw_result->vtable_ || !raw_result->vtable_->is_avatar_item(raw_result) ||
        raw_result->get_rarity() != 2 || raw_result->get_grade() != 3 ||
        raw_result->vtable_->get_item_type(raw_result) != result_part ||
        !raw_result->check_job_type(static_cast<char>(user->get_charac_job())) ||
        raw_result->getUsablePeriod() != 0 || raw_result->getExpirationDate() != 0 ||
        raw_result->GetRentalServiceType() != 0 || raw_result->IsHiddenOption()) return false;
    const CEquipItem* const result = static_cast<const CEquipItem*>(raw_result);
    if ((result->getAvatarOptionSize() == 0 && request.option != 0u) ||
        (result->getAvatarOptionSize() > 0 &&
         !result->IsAvatarOptionValid(static_cast<char>(request.option)))) return false;

    pending.owner = user;
    pending.request = request;
    dream_avatar_bind_db::Header& header = pending.db.header;
    header.magic = dream_avatar_bind_db::kMagic;
    header.version = dream_avatar_bind_db::kVersion;
    header.operation = dream_avatar_bind_db::kApply;
    header.owner_user_idx = user->GetUID();
    header.account_id = static_cast<uint32_t>(user->get_acc_id());
    header.charac_no = static_cast<uint32_t>(user->getCurCharacNo());
    header.server_group = user->GetServerGroup();
    header.session_generation = NextGeneration();
    header.operation_token = (static_cast<uint64_t>(std::time(0)) << 32u) |
        static_cast<uint64_t>(header.session_generation * 0x9e3779b9u ^ g_nonce);
    if (header.operation_token == 0ULL) return false;
    std::set<uint16_t> slots;
    std::set<uint32_t> identities;
    for (int index = 0; index < dream_avatar_bind_db::kMaterialCount; ++index) {
        if (!slots.insert(request.materials[index].slot).second ||
            !FillMaterial(user, *inventory, request.materials[index], pending.db.materials[index]) ||
            !identities.insert(pending.db.materials[index].ui_id).second) return false;
    }
    if (!pending.expected.SetInventoryMemory(&pending.expected_memory) ||
        !pending.desired.SetInventoryMemory(&pending.desired_memory) ||
        !pending.expected.copy_transaction_state(*inventory) ||
        !pending.desired.copy_transaction_state(*inventory)) return false;
    pending.expected.detach_transaction_observers();
    pending.desired.detach_transaction_observers();
    for (int index = 0; index < dream_avatar_bind_db::kMaterialCount; ++index) {
        Inven_Item* const item = pending.desired.GetInvenRef(kAvatarInventory,
                                                          request.materials[index].slot);
        if (!item || pending.desired.GetAvatarItemMgrW()->UnRegistItem(item->get_add_info()) != 1)
            return false;
        item->reset();
    }
    Inven_Item* const desired_recipe = pending.desired.GetInvenRef(kMainInventory, request.recipe_slot);
    if (!desired_recipe) return false;
    if (desired_recipe->get_add_info() == 1) desired_recipe->reset();
    else desired_recipe->set_add_info(desired_recipe->get_add_info() - 1);
    pending.result_slot = request.materials[0].slot;
    Inven_Item* const created = pending.desired.GetInvenRef(kAvatarInventory, pending.result_slot);
    if (!created || created->item_id_ != 0) return false;
    created->reset();
    created->item_category_ = 8u;
    created->item_id_ = static_cast<int32_t>(request.result_item);
    created->avatar_select_ = request.option;
    created->ResetItemAttr();
    pending.db.created.item_id = request.result_item;
    pending.db.created.slot = static_cast<uint16_t>(pending.result_slot + oldsrv::config::kAvatarInventorySlotBase);
    pending.db.created.option = request.option;
    // A permanent result is accepted only after its real prototype above
    // proves both usable period and absolute expiry are zero.
    pending.db.created.expire_date = raw_result->getUsablePeriod();
    pending.db.created.emblem.init();
    result->getAvatarSocket(static_cast<int>(request.option), pending.db.created.emblem);
    pending.db.created.expansion.init();
    if (!dream_avatar_bind_db::MakeAgencyNo(header, pending.db.created.ipg_agency_no)) return false;
    pending.db.recipe_slot = request.recipe_slot;
    pending.db.recipe_item_id = static_cast<uint32_t>(recipe->item_id_);
    const int expansion = inventory->get_avatar_inventory_expansion_slot_count();
    if (expansion < 0 || expansion > oldsrv::config::kAvatarInventoryMaximumExpansionSlotCount)
        return false;
    pending.db.avatar_expansion_slot_count = static_cast<uint16_t>(expansion);
    const Inven_Item* const expected_bag = pending.expected.GetInvenStart(kMainInventory);
    const Inven_Item* const desired_bag = pending.desired.GetInvenStart(kMainInventory);
    if (!expected_bag || !desired_bag) return false;
    std::memcpy(pending.db.expected_inventory, expected_bag, sizeof(pending.db.expected_inventory));
    std::memcpy(pending.db.desired_inventory, desired_bag, sizeof(pending.db.desired_inventory));
    return dream_avatar_bind_db::ValidateRequest(pending.db) &&
           inventory->transaction_state_equals(pending.expected);
}


bool MatchingResult(const dream_avatar_bind_db::Result& result, const Pending& pending) {
    const dream_avatar_bind_db::Header& expected = pending.db.header;
    const dream_avatar_bind_db::Header& actual = result.header;
    return actual.magic == expected.magic && actual.version == expected.version &&
           actual.reserved == 0u && actual.operation_token == expected.operation_token &&
           actual.owner_user_idx == expected.owner_user_idx &&
           actual.server_group == expected.server_group &&
           actual.account_id == expected.account_id && actual.charac_no == expected.charac_no &&
           actual.session_generation == expected.session_generation &&
           result.result <= dream_avatar_bind_db::kUnsupportedSchema &&
           result.reserved[0] == 0u && result.reserved[1] == 0u && result.reserved[2] == 0u;
}

}  // namespace


bool HasPendingUser(int user_idx) {
    return static_cast<bool>(Find(user_idx));
}


bool Handle(CUser* user, const dream_avatar_bind_protocol::Request& request) {
    if (!user || HasPendingUser(user->GetUID())) return false;
    PendingPtr pending;
    try {
        pending.reset(new Pending);
        if (!Prepare(user, request, *pending)) {
            dream_avatar_bind_protocol::SendFailure(user, kGenericFailure);
            return false;
        }
        std::lock_guard<std::recursive_mutex> owner_guard(pending->gate);
        // Presave the exact live pre-image before establishing the mutation
        // fence. FIFO alone would not flush previously dirty bag contents.
        if (!SameOwner(user, *pending) ||
            !user->getCurCharacInvenR()->transaction_state_equals(pending->expected) ||
            user->SaveInventory() != 1) {
            dream_avatar_bind_protocol::SendFailure(user, kGenericFailure);
            return false;
        }
        bool capacity_rejected = false;
        {
            std::lock_guard<std::mutex> map_guard(g_map_gate);
            capacity_rejected = g_pending.size() >= kMaximumPending;
            if (!capacity_rejected &&
                !g_pending.insert(std::make_pair(user->GetUID(), pending)).second) return false;
        }
        if (capacity_rejected) {
            dream_avatar_bind_protocol::SendFailure(user, kGenericFailure);
            return false;
        }
        pending->queued_at = static_cast<uint32_t>(GlobalData::s_systemTime_.getCurSec());
        pending->phase = kAwaitApply;
        if (!dream_avatar_bind_db::QueueApply(pending->db)) {
            pending->phase = kFinished;
            Remove(pending);
            dream_avatar_bind_protocol::SendFailure(user, kGenericFailure);
            return false;
        }
        return true;
    } catch (...) {
        // If QueueApply throws, a DB enqueue may have happened. Never erase
        // an owned fence and then advertise a safe retry in that case.
        if (pending && HasPendingUser(user->GetUID())) Isolate(pending);
        else dream_avatar_bind_protocol::SendFailure(user, kGenericFailure);
        return false;
    }
}


void OnDatabaseResult(const dream_avatar_bind_db::Result& result) {
    const PendingPtr pending = Find(result.header.owner_user_idx);
    if (!pending) return;
    std::lock_guard<std::recursive_mutex> guard(pending->gate);
    if (!MatchingResult(result, *pending) || pending->phase == kIsolated ||
        pending->phase == kFinished) return;
    if (result.header.operation == dream_avatar_bind_db::kFinalize) {
        if (pending->phase != kAwaitFinalize || !pending->finalize_queued) return;
        if (result.result != dream_avatar_bind_db::kSuccess) {
            Isolate(pending);
            return;
        }
        pending->phase = kFinished;
        Remove(pending);
        return;
    }
    if (result.header.operation != dream_avatar_bind_db::kApply ||
        pending->phase != kAwaitApply) return;
    CUser* const user = OnlineOwner(*pending);
    if (result.result != dream_avatar_bind_db::kSuccess) {
        if (result.result == dream_avatar_bind_db::kDatabaseFailure ||
            result.result == dream_avatar_bind_db::kUnsupportedSchema ||
            result.result == dream_avatar_bind_db::kInvalidRequest) {
            // DB contract: these codes prove that no durable owner exists.
            pending->phase = kFinished;
            Remove(pending);
            if (user) dream_avatar_bind_protocol::SendFailure(user, kGenericFailure);
        } else {
            // A state conflict means live may be stale; do not let a later
            // normal save overwrite the authoritative image.
            Isolate(pending);
        }
        return;
    }
    if (!user || result.created_ui_id == 0u || result.created_ui_id > INT_MAX ||
        result.created_reg_date <= 0 ||
        WongWork::CAvatarItemMgr::IsTempKey(static_cast<int>(result.created_ui_id))) {
        Isolate(pending);
        return;
    }
    try {
        CInventory* const live = user->getCurCharacInvenW();
        Inven_Item* const created = pending->desired.GetInvenRef(kAvatarInventory, pending->result_slot);
        const dream_avatar_bind_db::CreatedAvatar& saved = pending->db.created;
        if (!live || !created || created->item_id_ != static_cast<int32_t>(saved.item_id) ||
            !live->transaction_state_equals(pending->expected) ||
            pending->desired.GetAvatarItemMgrW()->RegistItem(
                static_cast<int>(result.created_ui_id), saved.expire_date,
                result.created_reg_date, saved.ipg_agency_no, saved.emblem,
                saved.expansion, false) != 1) {
            Isolate(pending);
            return;
        }
        created->set_add_info(static_cast<int>(result.created_ui_id));
        if (!pending->desired.prepare_avatar_transaction_token(pending->committed_token) ||
            !live->commit_prepared_transaction_state(pending->expected, pending->desired,
                pending->committed_token, pending->replaced_manager)) {
            Isolate(pending);
            return;
        }
        pending->phase = kAwaitFinalize;
        pending->queued_at = static_cast<uint32_t>(GlobalData::s_systemTime_.getCurSec());
        uint16_t removed[dream_avatar_bind_db::kMaterialCount];
        for (int index = 0; index < dream_avatar_bind_db::kMaterialCount; ++index)
            removed[index] = pending->request.materials[index].slot;
        pending->response_sent = true;
        // DB has already committed. A failed encode/send must NEVER restore
        // the old eight avatars or repeat the newly assigned DB insert.
        if (!dream_avatar_bind_protocol::SendSuccess(user, pending->result_slot,
                saved.item_id, saved.option, removed) ||
            user->SendUpdateItem(static_cast<CUser::eSendTarget>(1),
                static_cast<ENUM_ITEMSPACE>(0), pending->request.recipe_slot) != 1) {
            Isolate(pending);
            return;
        }
        pending->finalize_queued = dream_avatar_bind_db::QueueFinalize(pending->db.header);
    } catch (...) {
        Isolate(pending);
    }
}


void EndSession(CUser* user) {
    if (!user) return;
    const PendingPtr pending = Find(user->GetUID());
    if (!pending) return;
    std::lock_guard<std::recursive_mutex> guard(pending->gate);
    if (!SameOwner(user, *pending)) return;
    // Do NOT erase the fence before the old selected inventory is unbound:
    // UpdateData may still try to save that stale bag during logout/reset.
    // Root's native teardown/recovery integration must explicitly release
    // the detached owner only after that old graph can no longer be saved.
    pending->phase = kIsolated;
    (void)user->lock4DataLoad();
}


bool ReleaseAfterInventoryUnbound(CUser* user) {
    if (!user || user->getCurCharacR()) return false;
    const PendingPtr pending = Find(user->GetUID());
    if (!pending) return true;
    std::lock_guard<std::recursive_mutex> guard(pending->gate);
    if (user != pending->owner || user->GetUID() != pending->db.header.owner_user_idx ||
        user->getCurCharacR()) return false;
    pending->phase = kFinished;
    Remove(pending);
    return true;
}


void Tick(uint32_t now_seconds) {
    std::vector<PendingPtr> snapshot;
    try {
        std::lock_guard<std::mutex> guard(g_map_gate);
        for (std::map<int, PendingPtr>::const_iterator it = g_pending.begin();
             it != g_pending.end(); ++it) snapshot.push_back(it->second);
    } catch (...) {
        // Allocation failure must not unwind the main clock or release any
        // still-owned save fence. A later tick can retry the bounded scan.
        return;
    }
    for (size_t index = 0u; index < snapshot.size(); ++index) {
        const PendingPtr pending = snapshot[index];
        std::lock_guard<std::recursive_mutex> guard(pending->gate);
        if (pending->phase == kFinished || pending->phase == kIsolated) continue;
        if (now_seconds - pending->queued_at >= kTimeoutSeconds) {
            Isolate(pending);
            continue;
        }
        if (pending->phase == kAwaitFinalize && !pending->finalize_queued) {
            try {
                pending->finalize_queued = dream_avatar_bind_db::QueueFinalize(pending->db.header);
            } catch (...) {
                Isolate(pending);
            }
        }
    }
}


InterDreamAvatarBind::InterDreamAvatarBind()
    : TaiwanInterfaceInterDispatcher(static_cast<TaiwanInternalPack::T>(dream_avatar_bind_db::kTaiwanInnerCode)) {}


InterDreamAvatarBind::~InterDreamAvatarBind() {}


int InterDreamAvatarBind::dispatch_sig(CUser* user, char* payload, int payload_size) {
    (void)user;
    if (!payload || payload_size != static_cast<int>(sizeof(dream_avatar_bind_db::Result))) return 0;
    dream_avatar_bind_db::Result result;
    std::memcpy(&result, payload, sizeof(result));
    OnDatabaseResult(result);
    return 0;
}

}  // namespace dream_avatar_bind
