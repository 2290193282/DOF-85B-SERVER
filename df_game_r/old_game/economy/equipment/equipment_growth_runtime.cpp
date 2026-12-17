#include "old_game/economy/equipment/equipment_growth_runtime.h"

#include "common/config.h"
#include "common/manager/global_lifecycle.h"
#include "infra/log/format/trace.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/PacketHeader.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_data/PVF/etc/equipment_growth.h"
#include "old_data/db/inventory/db_item_growth_state.h"
#include "old_game/economy/equipment/equipment_growth_notification_protocol.h"
#include "old_game/economy/equipment/item_growth_state.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/inventory/packet_dispatcher_cargo_transport_item.h"
#include "old_game/player/core/cuser.h"
#include "infra/security/policy/checksum.h"

#include <algorithm>
#include <string.h>
#include <vector>


namespace equipment_growth_runtime {
namespace {

enum {
    kGrowthActionExecute = 0,
    kGrowthActionOpen = 1,
    kGrowthEntryBytes = 3,
    kGrowthRequestPrefixBytes = sizeof(CS_Header) + 1 + 4 + 1,
    kErrorProgressOrState = 23,
    kErrorTarget = 21,
    kErrorMaterialsOrPersistence = 17,
    kInventoryItemSpace = 0,
    kEquippedItemSpace = 3,
};

uint16_t LoadU16(const uint8_t* bytes) {
    return static_cast<uint16_t>(bytes[0]) |
           static_cast<uint16_t>(bytes[1] << 8);
}

uint32_t LoadU32(const uint8_t* bytes) {
    return static_cast<uint32_t>(bytes[0]) |
           (static_cast<uint32_t>(bytes[1]) << 8) |
           (static_cast<uint32_t>(bytes[2]) << 16) |
           (static_cast<uint32_t>(bytes[3]) << 24);
}

bool QueueStateSave(CUser* user,
                    const itemGloballyUniqueIdentifier_t& guid,
                    const item_growth_state::State& state) {
    return user && item_growth_db::DB_ItemGrowthState::QueueSave(
                       user->GetUID(), user->GetServerGroup(), guid, state);
}

bool QueueCorrelatedSave(CUser* user,
                         const uint8_t* guid,
                          const item_growth_state::State& state,
                          uint8_t write_mode,
                          uint32_t correlation,
                          const item_growth_db::SagaProof* proof = 0) {
    if (!user || !guid ||
        !item_growth_state::IsValidGuid(guid)) {
        return false;
    }
    itemGloballyUniqueIdentifier_t identifier;
    memcpy(&identifier, guid, sizeof(identifier));
    return item_growth_db::DB_ItemGrowthState::QueueSave(
        user->GetUID(),
        user->GetServerGroup(),
        identifier,
        state,
        write_mode,
        correlation,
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

bool GuidEquals(const itemGloballyUniqueIdentifier_t& guid,
                const uint8_t* expected) {
    return expected && memcmp(&guid, expected, sizeof(guid)) == 0;
}

bool QueueStageCompensation(
    const item_growth_state::StageTransition& transition) {
    if (transition.user_idx < 0 || transition.server_group < 0 ||
        !item_growth_state::IsValidGuid(transition.guid)) {
        return false;
    }
    itemGloballyUniqueIdentifier_t identifier;
    memcpy(&identifier, transition.guid, sizeof(identifier));
    return item_growth_db::DB_ItemGrowthState::QueueSave(
        transition.user_idx,
        transition.server_group,
        identifier,
        transition.previous_state,
        item_growth_db::kWriteStageCompensate,
        transition.correlation);
}

uint8_t ToStagePersistenceOperation(uint8_t write_mode) {
    switch (write_mode) {
        case item_growth_db::kWriteStageReset:
            return item_growth_state::kStagePersistenceOperationReset;
        case item_growth_db::kWriteStageCompensate:
            return item_growth_state::kStagePersistenceOperationCompensate;
        case item_growth_db::kWriteStageFinalize:
            return item_growth_state::kStagePersistenceOperationFinalize;
        default:
            return item_growth_state::kStagePersistenceOperationUnknown;
    }
}

void SendRenew(CUser* user,
               uint8_t item_space,
               uint16_t slot,
               uint16_t delta,
               const item_growth_state::State& state) {
    if (!user) return;
    const equipment_growth_notification_protocol::GrowthItemRenewData
        notification = {
            item_space,
            slot,
            delta,
            state.progress,
            state.fatigue_state,
        };
    PacketGuard packet;
    if (equipment_growth_notification_protocol::
            BuildGrowthItemRenewDataNotification(packet, notification)) {
        user->Send(packet);
    }
}

void SendChange(CUser* user,
                uint8_t item_space,
                uint16_t slot,
                uint32_t replacement_item_id,
                const item_growth_state::State& state) {
    if (!user) return;
    const equipment_growth_notification_protocol::GrowthItemChangeData record = {
        item_space,
        slot,
        replacement_item_id,
        state.progress,
        state.fatigue_state,
    };
    PacketGuard packet;
    if (equipment_growth_notification_protocol::
            BuildGrowthItemChangeDataNotification(
                packet, 1u, &record, 1u)) {
        user->Send(packet);
    }
}

void SendCommandResult(CUser* user,
                       uint8_t action,
                       bool changed,
                       uint8_t item_space,
                       uint16_t slot,
                       uint32_t replacement_item_id) {
    if (!user) return;
    PacketGuard packet;
    packet.put_header(1, ENUM_CMDPACKET_TRY_ENCHANT);
    packet.put_byte(1);
    packet.put_byte(action);
    packet.put_byte(changed ? 1 : 0);
    packet.put_int(user->GetCurCharacExpertJobExp());
    const CInventory* const inventory = user->getCurCharacInvenR();
    packet.put_int(inventory ? inventory->get_money() : 0);
    packet.put_byte(changed ? 1 : 0);
    if (changed) {
        packet.put_byte(item_space);
        packet.put_short(slot);
        packet.put_int(replacement_item_id);
    }
    packet.finalize(true);
    user->Send(packet);
}

bool ValidateTransition(uint32_t item_id,
                        equipment_growth::PrototypeIdentity* identity,
                        CEquipItem** prototype,
                        uint32_t* output_item_id) {
    if (identity) *identity = equipment_growth::PrototypeIdentity();
    if (prototype) *prototype = 0;
    if (output_item_id) *output_item_id = 0;

    equipment_growth::PrototypeIdentity current;
    if (!equipment_growth::FindPrototype(
            static_cast<int>(item_id), &current) ||
        equipment_growth::GetStageMaximum(current.type, current.stage) ==
            0) {
        return false;
    }
    CItem* const base = G_CDataManager()->find_item(static_cast<int>(item_id));
    if (!base) return false;
    CEquipItem* const equipment = static_cast<CEquipItem*>(base);
    if (equipment->emancipate_results_.size() != 1u ||
        equipment->emancipate_results_[0].first <= 0 ||
        equipment->emancipate_results_[0].second != 1) {
        return false;
    }

    equipment_growth::PrototypeIdentity output;
    const int output_id = equipment->emancipate_results_[0].first;
    if (!equipment_growth::FindPrototype(output_id, &output) ||
        output.type != current.type ||
        output.stage != static_cast<uint8_t>(current.stage + 1u)) {
        return false;
    }
    if (identity) *identity = current;
    if (prototype) *prototype = equipment;
    if (output_item_id) *output_item_id = static_cast<uint32_t>(output_id);
    return true;
}

void SendError(CUser* user, uint8_t error) {
    if (user) user->SendCmdErrorPacket(ENUM_CMDPACKET_TRY_ENCHANT, error);
}

bool ExecuteTransition(CUser* user,
                       uint8_t action,
                       uint8_t item_space,
                       uint16_t slot,
                       Inven_Item* target) {
    if (user && item_growth_state::HasStageTransition(user->GetUID())) {
        SendError(user, kErrorMaterialsOrPersistence);
        return true;
    }
    if (!user || !target || target->item_id_ <= 0 ||
        !item_growth_state::IsValidGuid(
            &target->globally_unique_id_)) {
        SendError(user, kErrorMaterialsOrPersistence);
        return true;
    }

    equipment_growth::PrototypeIdentity identity;
    CEquipItem* prototype = 0;
    uint32_t output_item_id = 0;
    if (!ValidateTransition(static_cast<uint32_t>(target->item_id_),
                            &identity,
                            &prototype,
                            &output_item_id)) {
        SendError(user, kErrorTarget);
        return true;
    }
    if (user->CheckItemLock(
            item_space == kEquippedItemSpace ? 0 : 1,
            static_cast<int>(slot))) {
        SendError(user, kErrorTarget);
        return true;
    }

    item_growth_state::State current;
    if (!item_growth_state::Lookup(
            target->globally_unique_id_, &current)) {
        SendError(user, kErrorMaterialsOrPersistence);
        return true;
    }
    const uint16_t maximum = equipment_growth::GetStageMaximum(
        identity.type, identity.stage);
    if (!maximum || current.progress < maximum) {
        SendError(user, kErrorProgressOrState);
        return true;
    }

    CInventory* const readable = user->getCurCharacInvenRefR();
    if (!readable || prototype->emancipate_materials_.empty()) {
        SendError(user, kErrorMaterialsOrPersistence);
        return true;
    }

    CInventory preview;
    InventoryMemory preview_memory;
    preview.SetInventoryMemory(&preview_memory);
    preview.setCopy(*readable);
    if (preview.tryDeleteEventItems(prototype->emancipate_materials_) != 1) {
        SendError(user, kErrorMaterialsOrPersistence);
        return true;
    }
    Inven_Item* const preview_target = preview.GetInvenRef(1, slot);
    item_growth_db::SagaProof proof;
    memset(&proof, 0, sizeof(proof));
    if (!preview_target ||
        !GuidEquals(preview_target->globally_unique_id_,
                    reinterpret_cast<const uint8_t*>(
                        &target->globally_unique_id_))) {
        SendError(user, kErrorTarget);
        return true;
    }
    preview_target->item_id_ = static_cast<int32_t>(output_item_id);
    proof.saga_owner = item_growth_db::kSagaOwnerStage;
    proof.source_space = item_growth_db::kSagaSpaceInventory;
    proof.target_space = item_growth_db::kSagaSpaceInventory;
    proof.proof_flags = item_growth_db::kSagaProofInventory;
    proof.source_slot = slot;
    proof.target_slot = slot;
    proof.owner_user_idx = user->GetUID();
    proof.account_id = static_cast<uint32_t>(user->get_acc_id());
    proof.charac_no = static_cast<uint32_t>(user->getCurCharacNo());
    proof.source_item_id = static_cast<uint32_t>(target->item_id_);
    proof.target_item_id = output_item_id;
    proof.baseline_progress = current.progress;
    proof.baseline_fatigue = current.fatigue_state;
    if (!HashMainInventory(readable, proof.pre_inventory_sha256) ||
        !HashMainInventory(&preview, proof.post_inventory_sha256) ||
        memcmp(proof.pre_inventory_sha256,
               proof.post_inventory_sha256,
               32u) == 0) {
        SendError(user, kErrorMaterialsOrPersistence);
        return true;
    }

    // Correlated reset barrier.  Do not consume materials, change the item
    // prototype, enable the legacy inventory saver, or tell the client that
    // the stage changed until SQL006 has acknowledged this exact operation.
    item_growth_state::StageTransition transition;
    transition.correlation = item_growth_db::NextCorrelation();
    transition.user_idx = user->GetUID();
    transition.account_id = user->get_acc_id();
    transition.charac_no = user->getCurCharacNo();
    transition.server_group = user->GetServerGroup();
    transition.phase = item_growth_state::kStageTransitionWaitingReset;
    transition.action = action;
    transition.item_space = item_space;
    transition.slot = slot;
    transition.source_item_id = static_cast<uint32_t>(target->item_id_);
    transition.output_item_id = output_item_id;
    memcpy(transition.guid,
           &target->globally_unique_id_,
           sizeof(transition.guid));
    transition.previous_state = current;
    transition.error = kErrorMaterialsOrPersistence;
    const item_growth_state::State reset_state(0, 0);
    if (!item_growth_state::BeginStageTransition(transition) ||
        !QueueCorrelatedSave(user,
                             transition.guid,
                             reset_state,
                             item_growth_db::kWriteStageReset,
                             transition.correlation,
                             &proof)) {
        item_growth_state::EraseStageTransition(
            user->GetUID(), transition.correlation);
        SendError(user, kErrorMaterialsOrPersistence);
    }
    return true;
}

void BlockStage(CUser* user,
                const item_growth_state::StageTransition& transition,
                uint8_t error,
                const char* reason) {
    item_growth_state::SetStageTransitionPhase(
        user ? user->GetUID() : -1,
        transition.correlation,
        item_growth_state::kStageTransitionBlocked,
        error,
        true);
    LogManager::logFormat(1,
                          "equipment_growth_runtime.cpp",
                          "BlockStage",
                          0,
                          "equipment growth saga blocked uid=%d corr=%u reason=%s",
                          user ? user->GetUID() : -1,
                          transition.correlation,
                          reason ? reason : "unknown");
    SendError(user, error);
}

void BeginStageCompensation(CUser* user,
                            const item_growth_state::StageTransition& transition,
                            uint8_t error,
                            const char* reason) {
    if (!user) return;
    item_growth_state::SetStageTransitionPhase(
        user->GetUID(),
        transition.correlation,
        item_growth_state::kStageTransitionWaitingCompensation,
        error,
        false);
    if (!QueueCorrelatedSave(user,
                             transition.guid,
                             transition.previous_state,
                             item_growth_db::kWriteStageCompensate,
                             transition.correlation)) {
        BlockStage(user, transition, error, reason);
    }
}

void CompleteStageReset(
    CUser* user,
    const item_growth_state::StageTransition& transition) {
    if (!user || !user->getCurCharacR()) {
        BlockStage(user,
                   transition,
                   kErrorMaterialsOrPersistence,
                   "user state unavailable after reset ACK");
        return;
    }

    Inven_Item* target = user->GetCurCharacInventoryRef(
        transition.item_space, transition.slot);
    equipment_growth::PrototypeIdentity identity;
    CEquipItem* prototype = 0;
    uint32_t output_item_id = 0;
    item_growth_state::State current;
    const bool current_found = target && item_growth_state::Lookup(
                                              target->globally_unique_id_,
                                              &current);
    if (!target || static_cast<uint32_t>(target->item_id_) !=
                       transition.source_item_id ||
        !GuidEquals(target->globally_unique_id_, transition.guid) ||
        user->CheckItemLock(
            transition.item_space == kEquippedItemSpace ? 0 : 1,
            static_cast<int>(transition.slot)) ||
        !ValidateTransition(transition.source_item_id,
                            &identity,
                            &prototype,
                            &output_item_id) ||
        output_item_id != transition.output_item_id || !current_found ||
        current.progress != transition.previous_state.progress ||
        current.fatigue_state != transition.previous_state.fatigue_state) {
        BeginStageCompensation(
            user, transition, kErrorTarget, "post-reset revalidation failed");
        return;
    }

    CInventory* const readable = user->getCurCharacInvenRefR();
    CInventory* const writable = user->getCurCharacInvenW();
    if (!readable || !writable || !prototype ||
        prototype->emancipate_materials_.empty()) {
        BeginStageCompensation(
            user,
            transition,
            kErrorMaterialsOrPersistence,
            "inventory unavailable");
        return;
    }

    CInventory preview;
    InventoryMemory preview_memory;
    preview.SetInventoryMemory(&preview_memory);
    preview.setCopy(*readable);
    if (preview.tryDeleteEventItems(prototype->emancipate_materials_) != 1) {
        BeginStageCompensation(
            user,
            transition,
            kErrorMaterialsOrPersistence,
            "materials changed");
        return;
    }

    CInventory rollback;
    InventoryMemory rollback_memory;
    rollback.SetInventoryMemory(&rollback_memory);
    rollback.setCopy(*readable);
    if (writable->tryDeleteEventItems(prototype->emancipate_materials_) != 1) {
        writable->setCopy(rollback);
        BeginStageCompensation(
            user,
            transition,
            kErrorMaterialsOrPersistence,
            "material commit failed");
        return;
    }
    target = user->GetCurCharacInventoryRef(
        transition.item_space, transition.slot);
    if (!target || static_cast<uint32_t>(target->item_id_) !=
                       transition.source_item_id ||
        !GuidEquals(target->globally_unique_id_, transition.guid)) {
        writable->setCopy(rollback);
        BeginStageCompensation(
            user, transition, kErrorTarget, "target changed during commit");
        return;
    }

    // SQL006 reset is durable at this point.  Only now may the legacy
    // inventory snapshot become dirty, so its save cannot overtake reset.
    target->item_id_ = static_cast<int32_t>(transition.output_item_id);
    const item_growth_state::State reset_state(0, 0);
    if (!item_growth_state::Update(
            target->globally_unique_id_, reset_state)) {
        writable->setCopy(rollback);
        BeginStageCompensation(user,
                               transition,
                               kErrorMaterialsOrPersistence,
                               "growth state manager update failed");
        return;
    }
    item_growth_state::SetStageTransitionPhase(
        user->GetUID(),
        transition.correlation,
        item_growth_state::kStageTransitionWaitingPersistedProof,
        kErrorMaterialsOrPersistence,
        false);
    user->enableSaveInven();
    if (user->SaveInventory() != 1) {
        writable->setCopy(rollback);
        const bool cache_restored = item_growth_state::UpdateBytes(
            transition.guid, transition.previous_state);
        BeginStageCompensation(user,
                               transition,
                               kErrorMaterialsOrPersistence,
                               "legacy inventory snapshot queue rejected");
        if (!cache_restored) {
            LogManager::logFormat(
                1,
                "equipment_growth_runtime.cpp",
                "CompleteStageReset",
                0,
                 "growth state cache rollback failed uid=%d corr=%u",
                 user->GetUID(),
                 transition.correlation);
        }
    }
}

void CompleteStageFinalize(CUser* user,
    const item_growth_state::StageTransition& transition) {
    if (!user) return;
    const item_growth_state::State reset_state(0, 0);
    SendCommandResult(user,
                      transition.action,
                      true,
                      transition.item_space,
                      transition.slot,
                      transition.output_item_id);
    SendChange(user,
               transition.item_space,
               transition.slot,
               transition.output_item_id,
               reset_state);
    user->send_itemspace(kInventoryItemSpace);
}

}  // namespace


bool TryHandleCommand(CUser* user, PacketBuf& packet) {
    const uint8_t* const raw =
        reinterpret_cast<const uint8_t*>(packet.get_packet(0));
    if (!user || !raw ||
        packet.get_index() != static_cast<int>(sizeof(CS_Header)) ||
        packet.is_len_end(kGrowthRequestPrefixBytes - sizeof(CS_Header))) {
        return false;
    }
    const CS_Header* const header = reinterpret_cast<const CS_Header*>(raw);
    if (header->cmd != ENUM_PACKETCLASS_CMDPACKET ||
        header->type != ENUM_CMDPACKET_TRY_ENCHANT ||
        header->length < kGrowthRequestPrefixBytes) {
        return false;
    }

    const uint8_t action = raw[sizeof(CS_Header)];
    if (action != kGrowthActionExecute && action != kGrowthActionOpen) {
        return false;
    }
    const uint32_t item_id = LoadU32(raw + sizeof(CS_Header) + 1u);
    equipment_growth::PrototypeIdentity identity;
    if (!equipment_growth::FindPrototype(
            static_cast<int>(item_id), &identity)) {
        return false;
    }

    const uint8_t count = raw[sizeof(CS_Header) + 5u];
    const unsigned int required = static_cast<unsigned int>(
        kGrowthRequestPrefixBytes + count * kGrowthEntryBytes);
    if (header->length != required ||
        packet.is_len_end(static_cast<int>(required - sizeof(CS_Header)))) {
        // The opcode is shared with the legacy expert-job protocol.  A
        // growth-looking u32 alone is insufficient ownership evidence: only
        // the exact counted 0828 frame may be claimed here.  Ambiguous frames
        // must remain on the legacy path, including action 0/1 payloads.
        return false;
    }

    if (action == kGrowthActionOpen) {
        if (count != 0u) {
            SendError(user, kErrorTarget);
        } else {
            // Action 1 only opens/refreshes the growth UI.  The 0828 sender
            // carries no slot, so consuming materials here would act on an
            // arbitrary duplicate.  Action 0 is the sole stage transaction.
            SendCommandResult(user, action, false, 0, 0, 0);
        }
        return true;
    }

    if (count != 1u) {
        SendError(user, kErrorTarget);
        return true;
    }
    const uint8_t* const entry = raw + kGrowthRequestPrefixBytes;
    const uint8_t item_space = entry[0];
    const uint16_t slot = LoadU16(entry + 1);
    // Validate the wire container before handing it to the legacy inventory
    // accessor.  The recovered execute sender uses ordinary inventory only;
    // an arbitrary client byte must never become an unchecked space index.
    if (item_space != kInventoryItemSpace ||
        slot > oldsrv::config::kMainInventoryLastSlot) {
        SendError(user, kErrorTarget);
        return true;
    }
    Inven_Item* const target = user->GetCurCharacInventoryRef(item_space, slot);
    if (!target ||
        static_cast<uint32_t>(target->item_id_) != item_id) {
        SendError(user, kErrorTarget);
        return true;
    }
    return ExecuteTransition(user, action, item_space, slot, target);
}

void AwardDeathProgress(CUser* user,
                        int monster_kind,
                        int monster_level,
                        int dungeon_difficulty) {
    if (!user || !user->getCurCharacR()) return;
    for (int slot = oldsrv::config::kOrdinaryEquipmentTypeFirst;
         slot <= oldsrv::config::kOrdinaryEquipmentTypeLast; ++slot) {
        Inven_Item* const item = user->GetCurCharacInventoryRef(
            kEquippedItemSpace, static_cast<uint16_t>(slot));
        if (!item || item->item_id_ <= 0 ||
            !item_growth_state::IsValidGuid(
                &item->globally_unique_id_)) {
            continue;
        }

        equipment_growth::PrototypeIdentity identity;
        if (!equipment_growth::FindPrototype(item->item_id_, &identity)) {
            continue;
        }
        const uint16_t maximum = equipment_growth::GetStageMaximum(
            identity.type, identity.stage);
        if (!maximum) continue;

        item_growth_state::State state;
        if (!item_growth_state::Lookup(
                item->globally_unique_id_, &state)) {
            LogManager::logFormat(
                1,
                "equipment_growth_runtime.cpp",
                "AwardDeathProgress",
                0,
                "growth state missing uid=%d slot=%d item=%d",
                user->GetUID(),
                slot,
                item->item_id_);
            continue;
        }
        uint8_t next_fatigue = state.fatigue_state;
        const uint16_t offered = equipment_growth::CalculateDeathAward(
            identity.type,
            identity.stage,
            monster_kind,
            monster_level,
            user->get_charac_level(),
            dungeon_difficulty,
            state.fatigue_state,
            &next_fatigue);
        if (!offered || state.progress >= maximum) continue;

        const item_growth_state::State previous_state = state;
        const uint16_t room = static_cast<uint16_t>(maximum - state.progress);
        const uint16_t applied = std::min(offered, room);
        state.progress = static_cast<uint16_t>(state.progress + applied);
        state.fatigue_state = next_fatigue;
        if (!item_growth_state::Update(
                item->globally_unique_id_, state)) {
            continue;
        }
        if (!QueueStateSave(user, item->globally_unique_id_, state)) {
            // A notification must never advance the client beyond the last
            // state accepted by the persistence queue.  Queue rejection is
            // synchronous, so restore the exact previous GUID state and do
            // not emit NOTI479.  A later asynchronous database failure still
            // remains an explicit durability/relog P1 outside this wire
            // closure.
            if (!item_growth_state::Update(
                    item->globally_unique_id_, previous_state)) {
                LogManager::logFormat(
                    1,
                    "equipment_growth_runtime.cpp",
                    "AwardDeathProgress",
                    0,
                    "equipment growth cache rollback failed uid=%d slot=%d item=%d",
                    user->GetUID(),
                    slot,
                    item->item_id_);
            }
            LogManager::logFormat(
                1,
                "equipment_growth_runtime.cpp",
                "AwardDeathProgress",
                0,
                "equipment growth save queue failed uid=%d",
                user->GetUID());
            continue;
        }
        SendRenew(user,
                  kEquippedItemSpace,
                  static_cast<uint16_t>(slot),
                  applied,
                  state);
    }
}

bool ClearForCargoTransport(CUser* user, const Inven_Item& item) {
    equipment_growth::PrototypeIdentity identity;
    if (!user ||
        !equipment_growth::FindPrototype(item.item_id_, &identity) ||
        !item_growth_state::IsValidGuid(&item.globally_unique_id_)) {
        return false;
    }
    item_growth_state::State previous_state;
    if (!item_growth_state::Lookup(
            item.globally_unique_id_, &previous_state)) {
        return false;
    }
    const item_growth_state::State reset_state(0, 0);
    if (!item_growth_state::Update(
            item.globally_unique_id_, reset_state)) {
        return false;
    }
    if (QueueStateSave(user, item.globally_unique_id_, reset_state)) {
        return true;
    }
    if (!item_growth_state::Update(
            item.globally_unique_id_, previous_state)) {
        LogManager::logFormat(
            1,
            "equipment_growth_runtime.cpp",
            "ClearForCargoTransport",
            0,
            "equipment growth cache rollback failed uid=%d item=%d",
            user->GetUID(),
            item.item_id_);
    }
    return false;
}

void HandlePersistenceResult(
    CUser* user,
    const item_growth_db::Message& message) {
    if (!user ||
        (message.write_mode != item_growth_db::kWriteStageReset &&
         message.write_mode !=
             item_growth_db::kWriteStageCompensate &&
         message.write_mode !=
             item_growth_db::kWriteStageFinalize)) {
        return;
    }

    item_growth_state::StagePersistenceAck ack;
    ack.current_user_idx = user->GetUID();
    ack.current_account_id = user->get_acc_id();
    ack.current_charac_no = user->getCurCharacNo();
    ack.current_server_group = user->GetServerGroup();
    ack.correlation = message.correlation;
    ack.owner_user_idx = message.owner_user_idx;
    ack.message_server_group = message.server_group;
    memcpy(ack.guid, message.item_guid, sizeof(ack.guid));
    ack.operation = ToStagePersistenceOperation(message.write_mode);
    ack.succeeded = message.result == item_growth_db::kResultOk;

    item_growth_state::StageTransition transition;
    const item_growth_state::StagePersistenceClaim claim =
        item_growth_state::ClaimStagePersistenceAck(
            ack, kErrorMaterialsOrPersistence, &transition);
    if (claim == item_growth_state::kStagePersistenceClaimUnknown) {
        LogManager::logFormat(
            1,
            "equipment_growth_runtime.cpp",
            "HandlePersistenceResult",
            0,
            "unknown equipment growth ACK uid=%d corr=%u mode=%u",
            user->GetUID(),
            message.correlation,
            static_cast<unsigned int>(message.write_mode));
        return;
    }
    if (claim == item_growth_state::kStagePersistenceClaimStaleIdentity) {
        LogManager::logFormat(
            1,
            "equipment_growth_runtime.cpp",
            "HandlePersistenceResult",
            0,
            "stale equipment growth ACK retained for SQL036 recovery uid=%d corr=%u",
            transition.user_idx,
            transition.correlation);
        return;
    }
    if (claim == item_growth_state::kStagePersistenceClaimMessageMismatch) {
        BlockStage(user,
                   transition,
                   kErrorMaterialsOrPersistence,
                   "mismatched SQL006 ACK identity");
        return;
    }

    if (claim == item_growth_state::kStagePersistenceClaimResetFailed) {
        SendError(user, kErrorMaterialsOrPersistence);
        return;
    }
    if (claim == item_growth_state::kStagePersistenceClaimFailedRetained) {
        BlockStage(user,
                   transition,
                   transition.error,
                   "SQL006 compensation failed");
        return;
    }
    if (claim == item_growth_state::kStagePersistenceClaimApplyReset) {
        CompleteStageReset(user, transition);
        return;
    }
    if (claim == item_growth_state::kStagePersistenceClaimCompensated) {
        if (!item_growth_state::UpdateBytes(transition.guid,
                                            transition.previous_state)) {
            BlockStage(user,
                       transition,
                       kErrorMaterialsOrPersistence,
                       "growth state manager compensation failed");
            return;
        }
        SendError(user, transition.error);
        return;
    }
    if (claim == item_growth_state::kStagePersistenceClaimFinalized) {
        CompleteStageFinalize(user, transition);
        return;
    }

    BlockStage(user,
               transition,
               kErrorMaterialsOrPersistence,
               "out-of-order SQL006 ACK");
}

void ResetUserPersistence(CUser* user) {
    if (!user) return;
    item_growth_state::StageTransition transition;
    if (!item_growth_state::PrepareStageCompensation(
            user->GetUID(),
            kErrorMaterialsOrPersistence,
            &transition)) {
        return;
    }

    // A compensation already queued behind the reset is sufficient.  Every
    // other phase may have made the reset durable, so append a restoration on
    // the same queue6 FIFO before this CUser slot can be reused.
    if (!QueueStageCompensation(transition)) {
        item_growth_state::SetStageTransitionPhase(
            user->GetUID(),
            transition.correlation,
            item_growth_state::kStageTransitionBlocked,
            kErrorMaterialsOrPersistence,
            false);
        LogManager::logFormat(
            1,
            "equipment_growth_runtime.cpp",
            "ResetUserPersistence",
            0,
            "failed to queue reset compensation uid=%d account=%d charac=%d corr=%u phase=%u",
            transition.user_idx,
            transition.account_id,
            transition.charac_no,
            transition.correlation,
            static_cast<unsigned int>(transition.phase));
    }
}

}  // namespace equipment_growth_runtime


Inter_ItemGrowthState::Inter_ItemGrowthState() {}
Inter_ItemGrowthState::~Inter_ItemGrowthState() {}

int Inter_ItemGrowthState::dispatch_sig(CUser* user,
                                             char* payload,
                                             int payload_size) {
    if (!payload ||
        payload_size !=
            static_cast<int>(sizeof(item_growth_db::Message))) {
        return 0;
    }
    const item_growth_db::Message* const message =
        reinterpret_cast<const item_growth_db::Message*>(payload);
    if (message->magic != item_growth_db::kMessageMagic ||
        message->version != item_growth_db::kMessageVersion ||
        message->operation != item_growth_db::kOperationSave) {
        return 0;
    }
    if (message->write_mode == item_growth_db::kWriteStageReset ||
        message->write_mode ==
            item_growth_db::kWriteStageCompensate ||
        message->write_mode ==
            item_growth_db::kWriteStageFinalize) {
        equipment_growth_runtime::HandlePersistenceResult(user, *message);
        return 0;
    }
    if (message->write_mode == item_growth_db::kWriteCargoReset ||
        message->write_mode ==
            item_growth_db::kWriteCargoCompensate ||
        message->write_mode ==
            item_growth_db::kWriteCargoFinalize) {
        return cargo_transport_item_runtime::HandlePersistenceResult(user,
                                                                      *message)
                   ? 0
                   : 11845;
    }
    if (message->result != item_growth_db::kResultOk) {
        LogManager::logFormat(
            1,
            "equipment_growth_runtime.cpp",
            "Inter_ItemGrowthState::dispatch_sig",
            0,
            "equipment growth database save failed");
    }
    return 0;
}
