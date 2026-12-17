#include "old_game/economy/inventory/packet_dispatcher_cargo_transport_item.h"

#include <stdint.h>
#include <string.h>
#include <vector>

#include "common/manager/data_manager.h"
#include "common/config.h"
#include "infra/log/format/trace.h"
#include "old_data/PVF/etc/cargo_transport_stone_script.h"
#include "old_data/db/inventory/db_item_growth_state.h"
#include "old_data/db/inventory/db_save_account_cargo.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/inventory/item.h"
#include "old_game/economy/equipment/equipment_growth_runtime.h"
#include "old_game/economy/equipment/item_growth_state.h"
#include "old_game/economy/mail/mail_trade_runtime.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/security/policy/checksum.h"


namespace {

const INVEN_TYPE kCargoTransportInventory = static_cast<INVEN_TYPE>(1);
const eItemDelReason kCargoTransportMaterialDeleteReason =
    static_cast<eItemDelReason>(3);
const eItemDelReason kCargoTransportEquipmentDeleteReason =
    static_cast<eItemDelReason>(37);
const StackableAction::Type kCargoTransportStoneAction =
    static_cast<StackableAction::Type>(62);

const uint8_t kErrorNoAccountCargo = 17;
const uint8_t kErrorMissingItem = 19;
const uint8_t kErrorAccountCargoFull = 4;
const uint8_t kErrorMaterialsInsufficient = 22;
const uint8_t kErrorNotTransportable = 7;
const uint8_t kErrorItemLocked = 213;

struct PendingCargoTransport {
    PendingCargoTransport()
        : correlation(0u),
          user_idx(-1),
          account_id(0),
          charac_no(0),
          server_group(0),
          material_slot(0u),
          equipment_slot(0u),
          required_count(0),
          remaining_count(0),
          account_cargo_slot(0),
          material_snapshot(),
          equipment_snapshot(),
          account_cargo_snapshot(),
          previous_state(),
          error(kErrorNotTransportable) {
        memset(guid, 0, sizeof(guid));
    }

    uint32_t correlation;
    int32_t user_idx;
    int32_t account_id;
    int32_t charac_no;
    int32_t server_group;
    uint16_t material_slot;
    uint16_t equipment_slot;
    int required_count;
    int remaining_count;
    int account_cargo_slot;
    Inven_Item material_snapshot;
    Inven_Item equipment_snapshot;
    Inven_Item account_cargo_snapshot;
    uint8_t guid[item_growth_state::kGuidBytes];
    item_growth_state::State previous_state;
    uint8_t error;
};

uint32_t NextCargoCorrelation() {
    uint32_t correlation = item_growth_db::NextCorrelation() & 0x0fffffffu;
    if (correlation == 0u) {
        correlation = item_growth_db::NextCorrelation() & 0x0fffffffu;
    }
    return correlation;
}

bool MessageIdentityMatches(CUser* user,
                            const item_growth_db::Message& message) {
    return user && message.owner_user_idx == user->GetUID() &&
           message.account_id ==
               static_cast<uint32_t>(user->get_acc_id()) &&
           message.charac_no ==
               static_cast<uint32_t>(user->getCurCharacNo()) &&
           message.server_group == user->GetServerGroup() &&
           item_growth_state::IsValidGuid(message.item_guid);
}

bool QueueCargoState(CUser* user,
                     const PendingCargoTransport& pending,
                     const item_growth_state::State& state,
                     uint8_t write_mode,
                     const item_growth_db::SagaProof* proof = 0) {
    if (!user ||
        !item_growth_state::IsValidGuid(pending.guid)) {
        return false;
    }
    itemGloballyUniqueIdentifier_t guid;
    memcpy(&guid, pending.guid, sizeof(guid));
    return item_growth_db::DB_ItemGrowthState::QueueSave(
        user->GetUID(),
        user->GetServerGroup(),
        guid,
        state,
        write_mode,
        pending.correlation,
        proof);
}

bool HashMainInventory(const CInventory* inventory, uint8_t digest[32]) {
    if (!inventory || !digest) return false;
    std::vector<unsigned char> raw(
        static_cast<size_t>(oldsrv::config::kMainInventoryItemCount) *
        sizeof(Inven_Item));
    for (int slot = 0; slot < oldsrv::config::kMainInventoryItemCount;
         ++slot) {
        const Inven_Item* const item = inventory->GetInvenRef(1, slot);
        if (!item) return false;
        memcpy(&raw[static_cast<size_t>(slot) * sizeof(Inven_Item)],
               item,
               sizeof(Inven_Item));
    }
    CNChecksumSha256 checksum;
    return checksum.MakeChecksumFromMemory(
               &raw[0], static_cast<int>(raw.size()), digest, 32) ==
           CHECKSUM_RESULT_OK;
}

bool HashAccountCargo(CAccountCargo* cargo,
                      int replacement_slot,
                      const Inven_Item* replacement,
                      uint8_t digest[32]) {
    if (!cargo || !digest || replacement_slot < -1 || replacement_slot >= 64)
        return false;
    std::vector<unsigned char> raw(64u * sizeof(Inven_Item), 0u);
    for (int slot = 0; slot < 64; ++slot) {
        Inven_Item item = cargo->GetSlot(slot);
        if (slot == replacement_slot && replacement) item = *replacement;
        memcpy(&raw[static_cast<size_t>(slot) * sizeof(Inven_Item)],
               &item,
               sizeof(item));
    }
    CNChecksumSha256 checksum;
    return checksum.MakeChecksumFromMemory(
               &raw[0], static_cast<int>(raw.size()), digest, 32) ==
           CHECKSUM_RESULT_OK;
}

bool SendCargoTransportError(CUser* user, uint8_t error) {
    return user &&
           user->SendCmdErrorPacket(ENUM_CMDPACKET_CARGO_TRANSPORT_ITEM,
                                    error);
}

void RestoreInventorySnapshots(CInventory* inventory,
                               int material_slot,
                               const Inven_Item& material,
                               bool restore_material,
                               int equipment_slot,
                               const Inven_Item& equipment,
                               bool restore_equipment) {
    if (!inventory) return;
    if (restore_equipment) {
        inventory->update_item(kCargoTransportInventory,
                               equipment_slot,
                               equipment);
    }
    if (restore_material) {
        inventory->update_item(kCargoTransportInventory,
                               material_slot,
                               material);
    }
}

bool IsCargoTransportTradeStateEligible(const CItem& prototype,
                                        const Inven_Item& item) {
    const int attach_type = prototype.GetAttachType();
    // CLIENT_DSTR_EVIDENCE: 35294 is "tradable items cannot be transported"
    // and 35295 is "account-bound items cannot be transported".  This stone
    // intentionally bypasses the ordinary account-cargo rule for character-
    // bound equipment, so the instance trade-restriction bit is not itself a
    // rejection; it can make an otherwise free/sealed item non-tradable.
    if (attach_type == 5) return false;
    if (item.upgrade_separate_.IsTradeRestriction()) return true;
    if (attach_type == 0) return false;
    if ((attach_type == 3 || attach_type == 4) &&
        item.seal_or_state_ == 1) {
        return false;
    }
    if (attach_type == 7 && item.GetTradeLimitCount() > 0) return false;
    // 0828 does not stamp a lifetime "already transported" bit.  The client
    // re-evaluates only this current trade state plus CargoTransportStone.etc;
    // withdrawing the unchanged record can therefore make it eligible for a
    // later, separately paid CMD551 again.
    return true;
}

}  // namespace


Dispatcher_CargoTransportItem::Dispatcher_CargoTransportItem()
    : IPacketDispatcher<MSG_BASE, ParamBase, static_cast<ch_state>(0)>() {}

Dispatcher_CargoTransportItem::~Dispatcher_CargoTransportItem() {}

int Dispatcher_CargoTransportItem::dispatch_sig(CUser* user,
                                                 PacketBuf& packet) {
    uint16_t material_slot = 0;
    uint16_t equipment_slot = 0;
    if (packet.get_short(material_slot) != 1 ||
        packet.get_short(equipment_slot) != 1) {
        SendCargoTransportError(user, kErrorMissingItem);
        return 0;
    }
    // CLIENT_IDA_EVIDENCE: sub_6421F0 emits exactly two u16 ordinary-
    // inventory slots.  The material's `[seria room]` usable-place rule is
    // checked below through the real CStackableItem owner.
    if (!user || !user->getCurCharacR() || user->CheckInTrade() ||
        private_store::GetInstancePrivateStoreMgr()->IsBusyPrivateStore(user)) {
        SendCargoTransportError(user, kErrorNotTransportable);
        return 0;
    }
    if (!user->IsExistAccountCargo()) {
        SendCargoTransportError(user, kErrorNoAccountCargo);
        return 0;
    }
    if (material_slot == equipment_slot) {
        SendCargoTransportError(user, kErrorMissingItem);
        return 0;
    }

    const CInventory* const readable_inventory = user->getCurCharacInvenR();
    if (!readable_inventory ||
        readable_inventory->CheckValidSlot(
            static_cast<int>(kCargoTransportInventory),
            static_cast<int>(material_slot)) != 1 ||
        readable_inventory->CheckValidSlot(
            static_cast<int>(kCargoTransportInventory),
            static_cast<int>(equipment_slot)) != 1) {
        SendCargoTransportError(user, kErrorMissingItem);
        return 0;
    }

    const Inven_Item* const material_ref = readable_inventory->GetInvenRef(
        kCargoTransportInventory, static_cast<int>(material_slot));
    const Inven_Item* const equipment_ref = readable_inventory->GetInvenRef(
        kCargoTransportInventory, static_cast<int>(equipment_slot));
    if (!material_ref || material_ref->isEmpty() || !equipment_ref ||
        equipment_ref->isEmpty()) {
        SendCargoTransportError(user, kErrorMissingItem);
        return 0;
    }
    if (user->CheckItemLock(kCargoTransportInventory,
                            static_cast<int>(material_slot)) ||
        user->CheckItemLock(kCargoTransportInventory,
                            static_cast<int>(equipment_slot))) {
        SendCargoTransportError(user, kErrorItemLocked);
        return 0;
    }

    CItem* const material_item =
        G_CDataManager()->find_item(material_ref->item_id_);
    if (!material_item || material_item->is_stackable() != 1) {
        SendCargoTransportError(user, kErrorNotTransportable);
        return 0;
    }
    CStackableItem* const stone =
        static_cast<CStackableItem*>(material_item);
    const std::vector<int>& action_values = stone->action_values();
    if (!stone->verifyStackableAction(kCargoTransportStoneAction) ||
        action_values.size() != 1u || stone->verifyUsablePlace(user) != 1) {
        SendCargoTransportError(user, kErrorNotTransportable);
        return 0;
    }
    const cargo_transport::Rule* const rule =
        cargo_transport::FindRule(action_values[0]);
    if (!rule) {
        SendCargoTransportError(user, kErrorNotTransportable);
        return 0;
    }

    CItem* const equipment_item =
        G_CDataManager()->find_item(equipment_ref->item_id_);
    if (!equipment_item || equipment_item->is_stackable() != 0 ||
        equipment_ref->item_category_ != 1 ||
        !equipment_ref->isEquipableItemType() ||
        !IsCargoTransportTradeStateEligible(*equipment_item,
                                            *equipment_ref)) {
        SendCargoTransportError(user, kErrorNotTransportable);
        return 0;
    }
    CEquipItem* const equipment = static_cast<CEquipItem*>(equipment_item);
    const int required_count = cargo_transport::GetRequiredMaterialCount(
        *rule, *equipment, equipment_ref->item_id_);
    if (required_count <= 0) {
        SendCargoTransportError(user, kErrorNotTransportable);
        return 0;
    }

    const int material_count = material_ref->get_add_info();
    if (material_count < required_count) {
        SendCargoTransportError(user, kErrorMaterialsInsufficient);
        return 0;
    }
    const int remaining_count = material_count - required_count;
    if (remaining_count < 0 || remaining_count > 0xffff) {
        SendCargoTransportError(user, kErrorNotTransportable);
        return 0;
    }

    CAccountCargo* const account_cargo = user->GetAccountCargo();
    if (!account_cargo || account_cargo->HasCargoTransportPersistence()) {
        SendCargoTransportError(user, kErrorNotTransportable);
        return 0;
    }
    const int account_cargo_slot = account_cargo->GetEmptySlot();
    if (account_cargo_slot < 0 || account_cargo_slot > 0xffff ||
        !account_cargo->CheckSlotEmpty(account_cargo_slot)) {
        SendCargoTransportError(user, kErrorAccountCargoFull);
        return 0;
    }

    // Preflight both ordinary-inventory mutations against an isolated copy.
    // The account-cargo insertion has no extra condition after the chosen
    // destination is proven valid and empty for this equipment record.
    CInventory shadow_inventory;
    InventoryMemory shadow_memory;
    shadow_inventory.SetInventoryMemory(&shadow_memory);
    shadow_inventory.setCopy(*user->getCurCharacInvenRefR());
    if (shadow_inventory.delete_item(
            kCargoTransportInventory,
            static_cast<int>(material_slot),
            required_count,
            kCargoTransportMaterialDeleteReason,
            false) != 1 ||
        shadow_inventory.delete_item(
            kCargoTransportInventory,
            static_cast<int>(equipment_slot),
            1,
            kCargoTransportEquipmentDeleteReason,
            false) != 1) {
        SendCargoTransportError(user, kErrorMissingItem);
        return 0;
    }

    const Inven_Item material_snapshot = *material_ref;
    const Inven_Item equipment_snapshot = *equipment_ref;
    const Inven_Item account_cargo_snapshot =
        account_cargo->GetSlot(account_cargo_slot);

    if (cargo_transport::IsEquipmentGrowthPrototype(
            equipment_snapshot.item_id_)) {
        if (!item_growth_state::IsValidGuid(
                &equipment_snapshot.globally_unique_id_)) {
            SendCargoTransportError(user, kErrorNotTransportable);
            return 0;
        }
        PendingCargoTransport pending;
        pending.correlation = NextCargoCorrelation();
        pending.user_idx = user->GetUID();
        pending.account_id = user->get_acc_id();
        pending.charac_no = user->getCurCharacNo();
        pending.server_group = user->GetServerGroup();
        pending.material_slot = material_slot;
        pending.equipment_slot = equipment_slot;
        pending.required_count = required_count;
        pending.remaining_count = remaining_count;
        pending.account_cargo_slot = account_cargo_slot;
        pending.material_snapshot = material_snapshot;
        pending.equipment_snapshot = equipment_snapshot;
        pending.account_cargo_snapshot = account_cargo_snapshot;
        memcpy(pending.guid,
               &equipment_snapshot.globally_unique_id_,
               sizeof(pending.guid));
        if (!item_growth_state::Lookup(
                equipment_snapshot.globally_unique_id_,
                &pending.previous_state)) {
            // Inventory preload is the authoritative producer for an existing
            // growth GUID.  Treating a missing row as a new zero state would
            // erase durable progress during cargo transport.
            SendCargoTransportError(user, kErrorNotTransportable);
            return 0;
        }
        CInventory shadow;
        InventoryMemory shadow_memory;
        shadow.SetInventoryMemory(&shadow_memory);
        item_growth_db::SagaProof proof;
        memset(&proof, 0, sizeof(proof));
        if (!shadow.setCopy(*readable_inventory) ||
            shadow.delete_item(kCargoTransportInventory,
                               static_cast<int>(material_slot),
                               required_count,
                               kCargoTransportMaterialDeleteReason,
                               false) != 1 ||
            shadow.delete_item(kCargoTransportInventory,
                               static_cast<int>(equipment_slot),
                               1,
                               kCargoTransportEquipmentDeleteReason,
                               false) != 1 ||
            !HashMainInventory(readable_inventory,
                               proof.pre_inventory_sha256) ||
            !HashMainInventory(&shadow, proof.post_inventory_sha256) ||
            !HashAccountCargo(account_cargo,
                              -1,
                              0,
                              proof.pre_account_cargo_sha256) ||
            !HashAccountCargo(account_cargo,
                              account_cargo_slot,
                              &equipment_snapshot,
                              proof.post_account_cargo_sha256)) {
            SendCargoTransportError(user, kErrorNotTransportable);
            return 0;
        }
        proof.saga_owner = item_growth_db::kSagaOwnerCargo;
        proof.target_space = item_growth_db::kSagaSpaceAccountCargo;
        proof.proof_flags = item_growth_db::kSagaProofInventory |
                            item_growth_db::kSagaProofAccountCargo;
        proof.target_slot = static_cast<uint16_t>(account_cargo_slot);
        proof.owner_user_idx = user->GetUID();
        proof.account_id = static_cast<uint32_t>(user->get_acc_id());
        proof.charac_no = static_cast<uint32_t>(user->getCurCharacNo());
        proof.source_item_id =
            static_cast<uint32_t>(equipment_snapshot.item_id_);
        proof.target_item_id = proof.source_item_id;
        proof.baseline_progress = pending.previous_state.progress;
        proof.baseline_fatigue = pending.previous_state.fatigue_state;
        const item_growth_state::State reset_state(0, 0);
        if (!item_growth_db::EncodeCargoSourceContext(
                &proof, material_slot, equipment_slot) ||
            !account_cargo->BeginCargoTransportPersistence(
                pending.correlation)) {
            SendCargoTransportError(user, kErrorNotTransportable);
            return 0;
        }
        if (!QueueCargoState(user,
                             pending,
                             reset_state,
                             item_growth_db::kWriteCargoReset,
                             &proof)) {
            (void)account_cargo->EndCargoTransportPersistence(
                pending.correlation);
            SendCargoTransportError(user, kErrorNotTransportable);
        }
        return 0;
    }

    CInventory* const inventory = user->getCurCharacInvenW();
    if (!inventory || inventory->delete_item(
            kCargoTransportInventory,
            static_cast<int>(material_slot),
            required_count,
            kCargoTransportMaterialDeleteReason,
            true) != 1) {
        SendCargoTransportError(user, kErrorMissingItem);
        return 0;
    }
    if (inventory->delete_item(kCargoTransportInventory,
                               static_cast<int>(equipment_slot),
                               1,
                               kCargoTransportEquipmentDeleteReason,
                               true) != 1) {
        RestoreInventorySnapshots(inventory,
                                  static_cast<int>(material_slot),
                                  material_snapshot,
                                  true,
                                  static_cast<int>(equipment_slot),
                                  equipment_snapshot,
                                  false);
        SendCargoTransportError(user, kErrorMissingItem);
        return 0;
    }

    Inven_Item moving_equipment = equipment_snapshot;
    const int inserted_slot =
        account_cargo->InsertExactEquipmentForCargoTransport(
            moving_equipment, account_cargo_slot);
    if (inserted_slot != account_cargo_slot) {
        // The narrow insert checks the empty equipment destination before
        // copying, but keep a fully executable compensation path if that
        // invariant is changed later.  Both existing blobs return to exact
        // snapshots and the account-cargo owner remains marked for save.
        account_cargo->RestoreSlotSnapshotForTransaction(
            account_cargo_slot, account_cargo_snapshot);
        RestoreInventorySnapshots(inventory,
                                  static_cast<int>(material_slot),
                                  material_snapshot,
                                  true,
                                  static_cast<int>(equipment_slot),
                                  equipment_snapshot,
                                  true);
        SendCargoTransportError(user, kErrorNotTransportable);
        return 0;
    }

    PacketGuard response;
    if (response.put_header(1, ENUM_CMDPACKET_CARGO_TRANSPORT_ITEM) != 1 ||
        response.put_byte(1) != 1 ||
        response.put_short(static_cast<int>(material_slot)) != 1 ||
        response.put_short(static_cast<int>(equipment_slot)) != 1 ||
        response.put_short(remaining_count) != 1 ||
        response.put_short(account_cargo_slot) != 1 ||
        response.finalize(true) == 0 || !response.is_finallized() ||
        response.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        user->Send(response) != 1) {
        account_cargo->RestoreSlotSnapshotForTransaction(
            account_cargo_slot, account_cargo_snapshot);
        RestoreInventorySnapshots(inventory,
                                  static_cast<int>(material_slot),
                                  material_snapshot,
                                  true,
                                  static_cast<int>(equipment_slot),
                                  equipment_snapshot,
                                  true);
        return 0;
    }

    // Mutation-idempotency: after this commit the equipment source slot is
    // empty.  A duplicate CMD551 therefore returns error 19 before consuming
    // another material stack.  The client handler itself applies these two
    // inventory changes from the four returned u16 values, so no duplicate
    // item-update notification is emitted here.
    return 0;
}

int Dispatcher_CargoTransportItem::read(PacketBuf& packet,
                                        MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

int Dispatcher_CargoTransportItem::process(CUser* user,
                                           MSG_BASE& message,
                                           ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}

namespace {

bool SendCargoTransportSuccess(CUser* user,
                               const PendingCargoTransport& pending) {
    if (!user) return false;
    PacketGuard response;
    if (response.put_header(1, ENUM_CMDPACKET_CARGO_TRANSPORT_ITEM) != 1 ||
        response.put_byte(1) != 1 ||
        response.put_short(static_cast<int>(pending.material_slot)) != 1 ||
        response.put_short(static_cast<int>(pending.equipment_slot)) != 1 ||
        response.put_short(pending.remaining_count) != 1 ||
        response.put_short(pending.account_cargo_slot) != 1 ||
        response.finalize(true) == 0 || !response.is_finallized() ||
        response.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    return user->Send(response) == 1;
}

bool BlockCargo(CUser* user,
                const PendingCargoTransport& pending,
                uint8_t error,
                const char* reason) {
    LogManager::logFormat(
        1,
        "packet_dispatcher_cargo_transport_item.cpp",
        "BlockCargo",
        0,
        "cargo transport growth saga blocked uid=%d corr=%u reason=%s",
        user ? user->GetUID() : -1,
        pending.correlation,
        reason ? reason : "unknown");
    (void)SendCargoTransportError(user, error);
    return false;
}

bool BeginCargoCompensation(CUser* user,
                            const PendingCargoTransport& pending,
                            uint8_t error,
                            const char* reason) {
    if (!user) return false;
    CAccountCargo* const cargo = user->GetAccountCargo();
    if (!cargo ||
        !cargo->WaitCargoTransportCompensation(pending.correlation) ||
        !QueueCargoState(user,
                         pending,
                         pending.previous_state,
                         item_growth_db::kWriteCargoCompensate)) {
        return BlockCargo(user, pending, error, reason);
    }
    return true;
}

void PopulatePendingIdentity(const item_growth_db::Message& message,
                             PendingCargoTransport* pending) {
    if (!pending) return;
    pending->correlation = message.correlation;
    pending->user_idx = message.owner_user_idx;
    pending->account_id = static_cast<int32_t>(message.account_id);
    pending->charac_no = static_cast<int32_t>(message.charac_no);
    pending->server_group = message.server_group;
    pending->account_cargo_slot = static_cast<int>(message.target_slot);
    pending->previous_state = item_growth_state::State(
        message.baseline_progress, message.baseline_fatigue);
    memcpy(pending->guid, message.item_guid, sizeof(pending->guid));
}

bool DecodePendingSlots(const item_growth_db::Message& message,
                        PendingCargoTransport* pending) {
    uint16_t material_slot = 0u;
    uint16_t equipment_slot = 0u;
    uint16_t account_cargo_slot = 0u;
    if (!pending || !item_growth_db::DecodeCargoSourceContext(
            message.source_space,
            message.source_slot,
            message.target_slot,
            &material_slot,
            &equipment_slot,
            &account_cargo_slot) ||
        material_slot > oldsrv::config::kMainInventoryLastSlot ||
        equipment_slot > oldsrv::config::kMainInventoryLastSlot ||
        message.target_space != item_growth_db::kSagaSpaceAccountCargo ||
        account_cargo_slot >= 64u) {
        return false;
    }
    pending->material_slot = material_slot;
    pending->equipment_slot = equipment_slot;
    pending->account_cargo_slot = static_cast<int>(account_cargo_slot);
    return true;
}

bool BuildResetPending(CUser* user,
                       const item_growth_db::Message& message,
                       PendingCargoTransport* pending) {
    if (!user || !pending || !MessageIdentityMatches(user, message)) {
        return false;
    }
    PopulatePendingIdentity(message, pending);
    if (!DecodePendingSlots(message, pending) ||
        !user->getCurCharacR() || user->CheckInTrade() ||
        private_store::GetInstancePrivateStoreMgr()->IsBusyPrivateStore(user) ||
        !user->IsExistAccountCargo() ||
        user->CheckItemLock(kCargoTransportInventory,
                            static_cast<int>(pending->material_slot)) ||
        user->CheckItemLock(kCargoTransportInventory,
                            static_cast<int>(pending->equipment_slot))) {
        return false;
    }

    const CInventory* const inventory = user->getCurCharacInvenR();
    CAccountCargo* const cargo = user->GetAccountCargo();
    if (!inventory || !cargo ||
        inventory->CheckValidSlot(kCargoTransportInventory,
                                  pending->material_slot) != 1 ||
        inventory->CheckValidSlot(kCargoTransportInventory,
                                  pending->equipment_slot) != 1 ||
        !cargo->CheckSlotEmpty(pending->account_cargo_slot)) {
        return false;
    }

    uint8_t inventory_digest[32];
    uint8_t cargo_digest[32];
    if (!HashMainInventory(inventory, inventory_digest) ||
        memcmp(inventory_digest, message.pre_inventory_sha256, 32u) != 0 ||
        !HashAccountCargo(cargo, -1, 0, cargo_digest) ||
        memcmp(cargo_digest,
               message.pre_account_cargo_sha256,
               32u) != 0) {
        return false;
    }

    const Inven_Item* const material = inventory->GetInvenRef(
        kCargoTransportInventory, pending->material_slot);
    const Inven_Item* const equipment = inventory->GetInvenRef(
        kCargoTransportInventory, pending->equipment_slot);
    if (!material || material->isEmpty() || !equipment ||
        equipment->isEmpty() ||
        static_cast<uint32_t>(equipment->item_id_) !=
            message.source_item_id ||
        message.target_item_id != message.source_item_id ||
        memcmp(&equipment->globally_unique_id_,
               message.item_guid,
               sizeof(message.item_guid)) != 0) {
        return false;
    }

    CItem* const material_item = G_CDataManager()->find_item(material->item_id_);
    CItem* const equipment_item =
        G_CDataManager()->find_item(equipment->item_id_);
    if (!material_item || material_item->is_stackable() != 1 ||
        !equipment_item || equipment_item->is_stackable() != 0 ||
        equipment->item_category_ != 1 ||
        !equipment->isEquipableItemType() ||
        !IsCargoTransportTradeStateEligible(*equipment_item, *equipment) ||
        !cargo_transport::IsEquipmentGrowthPrototype(equipment->item_id_)) {
        return false;
    }
    CStackableItem* const stone = static_cast<CStackableItem*>(material_item);
    const std::vector<int>& actions = stone->action_values();
    if (!stone->verifyStackableAction(kCargoTransportStoneAction) ||
        actions.size() != 1u || stone->verifyUsablePlace(user) != 1) {
        return false;
    }
    const cargo_transport::Rule* const rule =
        cargo_transport::FindRule(actions[0]);
    if (!rule) return false;
    pending->required_count = cargo_transport::GetRequiredMaterialCount(
        *rule,
        *static_cast<CEquipItem*>(equipment_item),
        equipment->item_id_);
    pending->remaining_count =
        material->get_add_info() - pending->required_count;
    if (pending->required_count <= 0 || pending->remaining_count < 0 ||
        pending->remaining_count > 0xffff) {
        return false;
    }

    pending->material_snapshot = *material;
    pending->equipment_snapshot = *equipment;
    pending->account_cargo_snapshot =
        cargo->GetSlot(pending->account_cargo_slot);
    item_growth_state::State current_state;
    if (!item_growth_state::LookupBytes(pending->guid, &current_state) ||
        current_state.progress != pending->previous_state.progress ||
        current_state.fatigue_state !=
            pending->previous_state.fatigue_state) {
        return false;
    }

    CInventory shadow;
    InventoryMemory shadow_memory;
    shadow.SetInventoryMemory(&shadow_memory);
    uint8_t post_inventory_digest[32];
    uint8_t post_cargo_digest[32];
    return shadow.setCopy(*inventory) &&
           shadow.delete_item(kCargoTransportInventory,
                              pending->material_slot,
                              pending->required_count,
                              kCargoTransportMaterialDeleteReason,
                              false) == 1 &&
           shadow.delete_item(kCargoTransportInventory,
                              pending->equipment_slot,
                              1,
                              kCargoTransportEquipmentDeleteReason,
                              false) == 1 &&
           HashMainInventory(&shadow, post_inventory_digest) &&
           memcmp(post_inventory_digest,
                  message.post_inventory_sha256,
                  32u) == 0 &&
           HashAccountCargo(cargo,
                            pending->account_cargo_slot,
                            &pending->equipment_snapshot,
                            post_cargo_digest) &&
           memcmp(post_cargo_digest,
                  message.post_account_cargo_sha256,
                  32u) == 0;
}

bool BuildFinalizePending(CUser* user,
                          const item_growth_db::Message& message,
                          PendingCargoTransport* pending) {
    if (!user || !pending || !MessageIdentityMatches(user, message)) {
        return false;
    }
    PopulatePendingIdentity(message, pending);
    if (!DecodePendingSlots(message, pending)) return false;
    const CInventory* const inventory = user->getCurCharacInvenR();
    CAccountCargo* const cargo = user->GetAccountCargo();
    if (!inventory || !cargo) return false;
    uint8_t inventory_digest[32];
    uint8_t cargo_digest[32];
    if (!HashMainInventory(inventory, inventory_digest) ||
        memcmp(inventory_digest, message.post_inventory_sha256, 32u) != 0 ||
        !HashAccountCargo(cargo, -1, 0, cargo_digest) ||
        memcmp(cargo_digest,
               message.post_account_cargo_sha256,
               32u) != 0) {
        return false;
    }
    const Inven_Item* const material = inventory->GetInvenRef(
        kCargoTransportInventory, pending->material_slot);
    const Inven_Item* const source = inventory->GetInvenRef(
        kCargoTransportInventory, pending->equipment_slot);
    const Inven_Item destination = cargo->GetSlot(pending->account_cargo_slot);
    if (!material || !source || !source->isEmpty() || destination.isEmpty() ||
        static_cast<uint32_t>(destination.item_id_) !=
            message.target_item_id ||
        memcmp(&destination.globally_unique_id_,
               message.item_guid,
               sizeof(message.item_guid)) != 0) {
        return false;
    }
    pending->remaining_count =
        material->isEmpty() ? 0 : material->get_add_info();
    return pending->remaining_count >= 0 &&
           pending->remaining_count <= 0xffff;
}

bool CargoSnapshotsStillMatch(CUser* user,
                              const PendingCargoTransport& pending) {
    if (!user || !user->getCurCharacR() || user->CheckInTrade() ||
        private_store::GetInstancePrivateStoreMgr()->IsBusyPrivateStore(user) ||
        !user->IsExistAccountCargo() ||
        user->CheckItemLock(kCargoTransportInventory,
                            static_cast<int>(pending.material_slot)) ||
        user->CheckItemLock(kCargoTransportInventory,
                            static_cast<int>(pending.equipment_slot))) {
        return false;
    }
    const CInventory* const inventory = user->getCurCharacInvenR();
    CAccountCargo* const cargo = user->GetAccountCargo();
    if (!inventory || !cargo ||
        inventory->CheckValidSlot(kCargoTransportInventory,
                                  static_cast<int>(pending.material_slot)) != 1 ||
        inventory->CheckValidSlot(kCargoTransportInventory,
                                  static_cast<int>(pending.equipment_slot)) != 1 ||
        !cargo->CheckSlotEmpty(pending.account_cargo_slot)) {
        return false;
    }
    const Inven_Item* const material = inventory->GetInvenRef(
        kCargoTransportInventory, static_cast<int>(pending.material_slot));
    const Inven_Item* const equipment = inventory->GetInvenRef(
        kCargoTransportInventory, static_cast<int>(pending.equipment_slot));
    if (!material || !equipment ||
        memcmp(material,
               &pending.material_snapshot,
               sizeof(pending.material_snapshot)) != 0 ||
        memcmp(equipment,
               &pending.equipment_snapshot,
               sizeof(pending.equipment_snapshot)) != 0) {
        return false;
    }
    const Inven_Item current_cargo = cargo->GetSlot(pending.account_cargo_slot);
    if (memcmp(&current_cargo,
               &pending.account_cargo_snapshot,
               sizeof(current_cargo)) != 0) {
        return false;
    }
    item_growth_state::State current_state;
    return item_growth_state::LookupBytes(pending.guid, &current_state) &&
           current_state.progress == pending.previous_state.progress &&
           current_state.fatigue_state == pending.previous_state.fatigue_state;
}

bool CompleteCargoReset(CUser* user,
                        const PendingCargoTransport& pending) {
    if (!CargoSnapshotsStillMatch(user, pending)) {
        return BeginCargoCompensation(
            user, pending, kErrorNotTransportable, "post-reset revalidation failed");
    }

    CInventory* const inventory = user->getCurCharacInvenW();
    CAccountCargo* const cargo = user->GetAccountCargo();
    if (!inventory || !cargo ||
        inventory->delete_item(
            kCargoTransportInventory,
            static_cast<int>(pending.material_slot),
            pending.required_count,
            kCargoTransportMaterialDeleteReason,
            true) != 1) {
        return BeginCargoCompensation(
            user, pending, kErrorMissingItem, "material commit failed");
    }
    if (inventory->delete_item(
            kCargoTransportInventory,
            static_cast<int>(pending.equipment_slot),
            1,
            kCargoTransportEquipmentDeleteReason,
            true) != 1) {
        RestoreInventorySnapshots(inventory,
                                  static_cast<int>(pending.material_slot),
                                  pending.material_snapshot,
                                  true,
                                  static_cast<int>(pending.equipment_slot),
                                  pending.equipment_snapshot,
                                  false);
        return BeginCargoCompensation(
            user, pending, kErrorMissingItem, "equipment commit failed");
    }

    Inven_Item moving_equipment = pending.equipment_snapshot;
    if (cargo->InsertExactEquipmentForCargoTransport(
            moving_equipment, pending.account_cargo_slot) !=
        pending.account_cargo_slot) {
        cargo->RestoreSlotSnapshotForTransaction(
            pending.account_cargo_slot, pending.account_cargo_snapshot);
        RestoreInventorySnapshots(inventory,
                                  static_cast<int>(pending.material_slot),
                                  pending.material_snapshot,
                                  true,
                                  static_cast<int>(pending.equipment_slot),
                                  pending.equipment_snapshot,
                                  true);
        return BeginCargoCompensation(
            user, pending, kErrorNotTransportable, "cargo insert failed");
    }

    // The SQL006 reset ACK preceded every mutation above.  delete_item and
    // InsertItem may now arm the official inventory/cargo savers without any
    // possibility of those legacy snapshots overtaking the growth-state
    // reset.
    const item_growth_state::State reset_state(0, 0);
    if (!item_growth_state::UpdateBytes(pending.guid, reset_state)) {
        cargo->RestoreSlotSnapshotForTransaction(
            pending.account_cargo_slot, pending.account_cargo_snapshot);
        RestoreInventorySnapshots(inventory,
                                  static_cast<int>(pending.material_slot),
                                  pending.material_snapshot,
                                  true,
                                  static_cast<int>(pending.equipment_slot),
                                  pending.equipment_snapshot,
                                  true);
        return BeginCargoCompensation(
            user,
            pending,
            kErrorNotTransportable,
            "growth state manager reset failed");
    }
    user->enableSaveInven();
    const bool inventory_queued = user->SaveInventory() == 1;
    const bool cargo_queued =
        DB_SaveAccountCargo::makeRequestWithPersistenceProof(
        user->GetUID(),
        static_cast<unsigned int>(user->get_acc_id()),
        cargo,
        user->GetServerGroup(),
        static_cast<unsigned int>(user->getCurCharacNo()));
    if (!inventory_queued || !cargo_queued) {
        // At least one post-image was not accepted by its formal DB owner.
        // Restore the exact live pre-image and append matching pre-image saves
        // behind any accepted post-image request.  SQL006 reconciliation then
        // observes pre/pre and compensates the durable growth reset; it can
        // never finalize a mixed inventory/account-cargo image as success.
        cargo->RestoreSlotSnapshotForTransaction(
            pending.account_cargo_slot, pending.account_cargo_snapshot);
        RestoreInventorySnapshots(inventory,
                                  static_cast<int>(pending.material_slot),
                                  pending.material_snapshot,
                                  true,
                                  static_cast<int>(pending.equipment_slot),
                                  pending.equipment_snapshot,
                                  true);
        const bool rollback_state_restored =
            item_growth_state::UpdateBytes(pending.guid,
                                           pending.previous_state);
        user->enableSaveInven();
        const bool rollback_inventory_queued = user->SaveInventory() == 1;
        const bool rollback_cargo_queued =
            DB_SaveAccountCargo::makeRequestWithPersistenceProof(
            user->GetUID(),
            static_cast<unsigned int>(user->get_acc_id()),
            cargo,
            user->GetServerGroup(),
            static_cast<unsigned int>(user->getCurCharacNo()));
        if (rollback_state_restored && rollback_inventory_queued &&
            rollback_cargo_queued) {
            const bool owner_released =
                cargo->EndCargoTransportPersistence(pending.correlation);
            const bool error_sent =
                SendCargoTransportError(user, kErrorNotTransportable);
            return owner_released && error_sent;
        }
        return BlockCargo(
            user,
            pending,
            kErrorNotTransportable,
            "growth-state rollback or compensating pre-image queue rejected");
    }
    if (!cargo->WaitCargoTransportPersistenceProof(pending.correlation)) {
        return BlockCargo(user,
                          pending,
                          kErrorNotTransportable,
                          "failed to enter persisted-proof phase");
    }
    return true;
}

bool CompleteCargoFinalize(CUser* user,
                           const PendingCargoTransport& pending) {
    if (!user) return false;
    if (!SendCargoTransportSuccess(user, pending)) {
        LogManager::logFormat(
            1,
            "packet_dispatcher_cargo_transport_item.cpp",
            "CompleteCargoFinalize",
            0,
            "cargo transport success send failed uid=%d corr=%u",
            user->GetUID(),
            pending.correlation);
        return false;
    }
    return true;
}

}  // namespace

namespace cargo_transport_item_runtime {

bool HandlePersistenceResult(
    CUser* user,
    const item_growth_db::Message& message) {
    if (!user ||
        (message.write_mode != item_growth_db::kWriteCargoReset &&
         message.write_mode != item_growth_db::kWriteCargoCompensate &&
         message.write_mode != item_growth_db::kWriteCargoFinalize)) {
        return false;
    }

    CAccountCargo* const cargo = user->GetAccountCargo();
    if (!cargo ||
        !cargo->OwnsCargoTransportPersistence(message.correlation)) {
        LogManager::logFormat(
            1,
            "packet_dispatcher_cargo_transport_item.cpp",
            "HandlePersistenceResult",
            0,
            "unknown cargo growth ACK uid=%d corr=%u mode=%u",
            user->GetUID(),
            message.correlation,
            static_cast<unsigned int>(message.write_mode));
        return true;
    }
    PendingCargoTransport pending;
    PopulatePendingIdentity(message, &pending);
    if (!MessageIdentityMatches(user, message)) {
        LogManager::logFormat(
            1,
            "packet_dispatcher_cargo_transport_item.cpp",
            "HandlePersistenceResult",
            0,
            "stale cargo growth ACK retained for SQL036 recovery uid=%d corr=%u",
            message.owner_user_idx,
            message.correlation);
        return BlockCargo(user,
                          pending,
                          kErrorNotTransportable,
                          "SQL006 ACK identity does not match live session");
    }
    if (message.write_mode == item_growth_db::kWriteCargoCompensate &&
        !cargo->IsWaitingCargoTransportCompensation()) {
        return BlockCargo(user,
                          pending,
                          kErrorNotTransportable,
                          "SQL006 compensation ACK arrived out of phase");
    }
    if (message.write_mode == item_growth_db::kWriteCargoFinalize &&
        !cargo->IsWaitingCargoTransportPersistenceProof()) {
        return BlockCargo(user,
                          pending,
                          kErrorNotTransportable,
                          "SQL006 finalize ACK arrived out of phase");
    }
    if (message.result != item_growth_db::kResultOk) {
        if (message.write_mode == item_growth_db::kWriteCargoReset) {
            if (!cargo->IsWaitingCargoTransportReset()) {
                return BlockCargo(
                    user,
                    pending,
                    kErrorNotTransportable,
                    "duplicate SQL006 reset failure after reset phase");
            }
            const bool owner_released =
                cargo->EndCargoTransportPersistence(message.correlation);
            const bool error_sent =
                SendCargoTransportError(user, kErrorNotTransportable);
            return owner_released && error_sent;
        }
        return BlockCargo(user,
                          pending,
                          kErrorNotTransportable,
                          "SQL006 compensation/finalize failed");
    }
    if (message.write_mode == item_growth_db::kWriteCargoReset) {
        if (!cargo->ClaimCargoTransportPersistence(message.correlation)) {
            return BlockCargo(
                user,
                pending,
                kErrorNotTransportable,
                "duplicate or out-of-order SQL006 reset ACK");
        }
        if (!BuildResetPending(user, message, &pending)) {
            return BeginCargoCompensation(
                user,
                pending,
                kErrorNotTransportable,
                "post-reset proof revalidation failed");
        }
        return CompleteCargoReset(user, pending);
    }
    if (message.write_mode == item_growth_db::kWriteCargoCompensate) {
        if (!item_growth_state::UpdateBytes(pending.guid,
                                            pending.previous_state)) {
            return BlockCargo(user,
                              pending,
                              kErrorNotTransportable,
                              "growth state manager compensation failed");
        }
        const bool owner_released =
            cargo->EndCargoTransportPersistence(message.correlation);
        const bool error_sent = SendCargoTransportError(user, pending.error);
        return owner_released && error_sent;
    }
    if (message.write_mode == item_growth_db::kWriteCargoFinalize) {
        if (!BuildFinalizePending(user, message, &pending)) {
            return BlockCargo(
                user,
                pending,
                kErrorNotTransportable,
                "finalize proof does not match live post-image");
        }
        const bool response_sent = CompleteCargoFinalize(user, pending);
        const bool owner_released =
            cargo->EndCargoTransportPersistence(message.correlation);
        return response_sent && owner_released;
    }
    return false;
}

void ResetUserPersistence(CUser* user) {
    if (!user) return;
    CAccountCargo* const cargo = user->GetAccountCargo();
    if (cargo) cargo->ResetCargoTransportPersistence();
    // Any reset that may already be durable is represented by the SQL006
    // saga row and is reconciled from the official inventory/account-cargo
    // blobs on the next login.  Releasing the CUser slot here prevents a late
    // ACK from crossing into the next session lifetime.
}

}  // namespace cargo_transport_item_runtime
