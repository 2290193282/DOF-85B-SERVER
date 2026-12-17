#include "old_game/economy/equipment/packet_dispatcher_add_equipment_socket.h"

#include <cstring>
#include <stdint.h>
#include <vector>

#include "common/config.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/user_history_log_abi.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_game/economy/equipment/equipment_emblem_state.h"
#include "old_game/economy/equipment/equipment_material_mutation.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/inventory/item.h"
#include "old_game/economy/inventory/item_timeout_runtime.h"
#include "old_game/player/core/cuser.h"
#include "infra/log/format/trace.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace {

const INVEN_TYPE kMainInventory = static_cast<INVEN_TYPE>(1);
const ENUM_ITEMSPACE kMainItemSpace = static_cast<ENUM_ITEMSPACE>(0);
const eItemDelReason kSocketOpenerDeleteReason =
    static_cast<eItemDelReason>(27);
const eItemDelReason kEquipmentEmblemDeleteReason =
    static_cast<eItemDelReason>(8);

// E1 CN Script.pvf stackable.lst owners. Both scripts intentionally lack a
// server-readable [action type], while the clean client hard-codes these ids
// to context action 34. Do not turn every generic [etc] item into an opener.
const int32_t kPermanentSocketOpenerItemId = 2749124;
const int32_t kCarrierEventSocketOpenerItemId = 10005065;

enum AddSocketError {
    kAddSocketInvalidTarget = 4,
    kAddSocketInvalidMaterial = 17,
    kAddSocketIneligibleTarget = 19,
    kAddSocketInsufficientMaterial = 22,
    kAddSocketLockedItem = 214,
};

enum UseEquipmentEmblemError {
    kUseEquipmentEmblemInvalidTarget = 4,
    kUseEquipmentEmblemInvalidState = 7,
    kUseEquipmentEmblemInvalidMaterial = 17,
    kUseEquipmentEmblemLockedItem = 210,
};

struct AddEquipmentSocketRequest {
    uint16_t target_slot;
    int32_t target_item_id;
    uint16_t material_slot;
};

struct UseEquipmentEmblemMaterialRequest {
    uint16_t material_slot;
    int32_t emblem_item_id;
    uint8_t socket_index;
};

struct UseEquipmentEmblemRequest {
    uint16_t target_slot;
    int32_t target_item_id;
    uint8_t material_count;
    UseEquipmentEmblemMaterialRequest materials[
        equipment_emblem_state::kMaximumSocketCount];
};

struct AggregatedEmblemMaterial {
    uint16_t slot;
    int32_t item_id;
    int count;
    Inven_Item before;
};

bool IsMainEquipmentSlot(uint16_t slot) {
    return slot >= oldsrv::config::kMainInventoryEquipmentSlotFirst &&
           slot <= oldsrv::config::kMainInventoryEquipmentSlotLast;
}

bool IsMainMaterialSlot(uint16_t slot) {
    return slot >= oldsrv::config::kMainInventoryQuickSlotFirst &&
           slot <= oldsrv::config::kMainInventoryLastSlot;
}

int EquipmentType(const CItem* prototype) {
    return prototype && prototype->vtable_ &&
                   prototype->vtable_->get_item_type
               ? prototype->vtable_->get_item_type(prototype)
               : oldsrv::config::kEquipmentTypeInvalid;
}

bool ReadAddSocketRequest(PacketBuf& packet,
                          AddEquipmentSocketRequest* request) {
    return request && packet.get_short(request->target_slot) == 1 &&
           packet.get_int(request->target_item_id) == 1 &&
           packet.get_short(request->material_slot) == 1 &&
           packet.is_business_read_complete();
}

bool ReadUseEquipmentEmblemRequest(PacketBuf& packet,
                                   UseEquipmentEmblemRequest* request) {
    if (!request || packet.get_short(request->target_slot) != 1 ||
        packet.get_int(request->target_item_id) != 1 ||
        packet.get_byte(request->material_count) != 1 ||
        request->material_count == 0u ||
        request->material_count >
            equipment_emblem_state::kMaximumSocketCount) {
        return false;
    }
    for (uint8_t index = 0u; index < request->material_count; ++index) {
        UseEquipmentEmblemMaterialRequest& material =
            request->materials[index];
        if (packet.get_short(material.material_slot) != 1 ||
            packet.get_int(material.emblem_item_id) != 1 ||
            packet.get_byte(material.socket_index) != 1) {
            return false;
        }
    }
    return packet.is_business_read_complete();
}

bool IsOfficialSocketOpener(int32_t item_id) {
    return item_id == kPermanentSocketOpenerItemId ||
           item_id == kCarrierEventSocketOpenerItemId;
}

bool BuildAddSocketSuccess(PacketGuard& response,
                           uint16_t target_slot,
                           uint16_t material_slot) {
    // Client callback 0x00B18AC0 consumes these two u16 values after the
    // common success byte and decrements material_slot locally.
    return response.put_header(
               ENUM_PACKETCLASS_CMDPACKET,
               ENUM_CMDPACKET_ADD_EQUIPMENT_SOCKET) == 1 &&
           response.put_byte(1) == 1 &&
           response.put_short(target_slot) == 1 &&
           response.put_short(material_slot) == 1 &&
           response.finalize(true) != 0 && response.is_finallized() &&
           response.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool BuildUseEquipmentEmblemSuccess(
    PacketGuard& response,
    const std::vector<AggregatedEmblemMaterial>& materials) {
    // Client callback 0x00B1D7C0 reads u8 count and repeated
    // {u16 material_slot, i32 remaining_count} after the success byte.
    if (materials.size() >
            static_cast<size_t>(
                equipment_emblem_state::kMaximumSocketCount) ||
        response.put_header(
            ENUM_PACKETCLASS_CMDPACKET,
            ENUM_CMDPACKET_USE_EMBLEM_FOR_EQUIPMENT) != 1 ||
        response.put_byte(1) != 1 ||
        response.put_byte(static_cast<uint8_t>(materials.size())) != 1) {
        return false;
    }
    for (std::vector<AggregatedEmblemMaterial>::const_iterator material =
             materials.begin();
         material != materials.end(); ++material) {
        const int remaining =
            material->before.get_add_info() - material->count;
        if (remaining < 0 || response.put_short(material->slot) != 1 ||
            response.put_int(remaining) != 1) {
            return false;
        }
    }
    return response.finalize(true) != 0 && response.is_finallized() &&
           response.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

void SendAddSocketFailure(CUser* user, int error) {
    if (user) {
        user->SendCmdErrorPacket(
            ENUM_CMDPACKET_ADD_EQUIPMENT_SOCKET,
            static_cast<unsigned char>(error));
    }
}

void SendUseEquipmentEmblemFailure(CUser* user, int error) {
    if (user) {
        user->SendCmdErrorPacket(
            ENUM_CMDPACKET_USE_EMBLEM_FOR_EQUIPMENT,
            static_cast<unsigned char>(error));
    }
}

bool SameItemImage(const Inven_Item& left, const Inven_Item& right) {
    return std::memcmp(&left, &right, sizeof(Inven_Item)) == 0;
}

void LogMaterialDeletion(CUser* user,
                         const Inven_Item& before,
                         int count,
                         eItemDelReason reason) {
    cUserHistoryLog* const history = CUser_history_log(user);
    if (!history) return;
    Inven_Item log_item = before;
    const int remaining = before.get_add_info() - count;
    if (remaining > 0) log_item.set_add_info(remaining);
    history->ItemDel(kMainInventory, remaining, count, log_item, reason);
}

}  // namespace

Dispatcher_AddEquipmentSocket::Dispatcher_AddEquipmentSocket()
    : IDispatcher() {}

Dispatcher_AddEquipmentSocket::~Dispatcher_AddEquipmentSocket() {}

int Dispatcher_AddEquipmentSocket::dispatch_template(CUser* user,
                                                      PacketBuf& packet) {
    AddEquipmentSocketRequest request = {};
    if (!ReadAddSocketRequest(packet, &request)) {
        return LineFunc(
            0,
            "virtual int Dispatcher_AddEquipmentSocket::dispatch_template(CUser*, PacketBuf&)",
            0,
            0);
    }
    if (!user || user->get_state() != 3 || !user->getCurCharacR() ||
        user->CheckInTrade()) {
        SendAddSocketFailure(user, kAddSocketInvalidTarget);
        return 0;
    }
    if (!IsMainEquipmentSlot(request.target_slot) ||
        !IsMainMaterialSlot(request.material_slot) ||
        request.target_slot == request.material_slot) {
        SendAddSocketFailure(user, kAddSocketInvalidTarget);
        return 0;
    }
    if (user->CheckItemLock(kMainInventory, request.target_slot) ||
        user->CheckItemLock(kMainInventory, request.material_slot)) {
        SendAddSocketFailure(user, kAddSocketLockedItem);
        return 0;
    }

    CInventory* const inventory = user->getCurCharacInvenW();
    if (!inventory || !G_CDataManager() ||
        inventory->CheckValidSlot(1, request.target_slot) != 1 ||
        inventory->CheckValidSlot(1, request.material_slot) != 1) {
        SendAddSocketFailure(user, kAddSocketInvalidTarget);
        return 0;
    }

    const Inven_Item target_before = inventory->GetInvenSlot(
        kMainInventory, request.target_slot);
    if (target_before.item_id_ == 0 ||
        target_before.item_category_ != 1u ||
        target_before.item_id_ != request.target_item_id) {
        SendAddSocketFailure(user, kAddSocketInvalidTarget);
        return 0;
    }
    const CItem* const target_prototype =
        G_CDataManager()->find_item(target_before.item_id_);
    if (!equipment_emblem_state::IsEligibleOpeningTarget(
            target_prototype) ||
        !target_before.CanInitializeEquipmentEmblemState() ||
        equipment_emblem_state::HasLegacyCompactOrRawState(target_before)) {
        // The existing compact RandomOption projection already makes client
        // vfunc+0x238 non-empty. Mirror that preflight and never overwrite a
        // magic-seal/random-option or unknown ReservedCapacity producer.
        SendAddSocketFailure(user, kAddSocketIneligibleTarget);
        return 0;
    }

    const Inven_Item material_before = inventory->GetInvenSlot(
        kMainInventory, request.material_slot);
    if (material_before.item_id_ == 0 ||
        !IsOfficialSocketOpener(material_before.item_id_)) {
        SendAddSocketFailure(user, kAddSocketInvalidMaterial);
        return 0;
    }
    const CItem* const material_prototype =
        G_CDataManager()->find_item(material_before.item_id_);
    if (!material_prototype || material_prototype->is_stackable() != 1) {
        SendAddSocketFailure(user, kAddSocketInvalidMaterial);
        return 0;
    }
    if (_checkTimeoutItem(material_before) != 0) {
        SendAddSocketFailure(user, kAddSocketInvalidMaterial);
        return 0;
    }
    if (material_before.get_add_info() < 1) {
        SendAddSocketFailure(user, kAddSocketInsufficientMaterial);
        return 0;
    }

    Inven_Item target_after = target_before;
    if (!target_after.InitializeEquipmentEmblemState()) {
        SendAddSocketFailure(user, kAddSocketIneligibleTarget);
        return 0;
    }
    PacketGuard success;
    if (!BuildAddSocketSuccess(
            success, request.target_slot, request.material_slot)) {
        SendAddSocketFailure(user, kAddSocketInvalidTarget);
        return 0;
    }

    Inven_Item material_after;
    if (equipment::CommitEquipmentTransformWithMaterial(
            inventory,
            request.target_slot,
            target_before,
            target_after,
            request.material_slot,
            material_before,
            1,
            kSocketOpenerDeleteReason,
            false,
            &material_after) !=
        equipment::EQUIPMENT_MATERIAL_MUTATION_COMMITTED) {
        SendAddSocketFailure(user, kAddSocketInvalidTarget);
        return 0;
    }
    if (user->SaveInventory() != 1) {
        (void)inventory->update_item(
            kMainInventory, request.target_slot, target_before);
        (void)inventory->update_item(
            kMainInventory, request.material_slot, material_before);
        const Inven_Item* const restored_target =
            inventory->GetInvenRef(1, request.target_slot);
        const Inven_Item* const restored_material =
            inventory->GetInvenRef(1, request.material_slot);
        if (!restored_target || !restored_material ||
            !SameItemImage(*restored_target, target_before) ||
            !SameItemImage(*restored_material, material_before)) {
            return LineFunc(
                0, "Dispatcher_AddEquipmentSocket inventory rollback", 0, 0);
        }
        SendAddSocketFailure(user, kAddSocketInvalidTarget);
        return 0;
    }

    LogMaterialDeletion(user, material_before, 1, kSocketOpenerDeleteReason);

    // NOTI14 must arrive before CMD720 success: the callback immediately
    // opens event 517 and reads target vfunc+0x238. Do not also notify the
    // opener stack; the success callback already decrements it locally.
    user->SendUpdateItemList(static_cast<CUser::eSendTarget>(1),
                             kMainItemSpace,
                             request.target_slot);
    user->Send(success);

    cMyTrace trace("CMD720 add equipment socket", __LINE__, 5);
    trace("[CMD720][SUCCESS] target_slot(%u) target_item(%d) material_slot(%u) material_item(%d) socket_count(%u)",
          static_cast<unsigned int>(request.target_slot),
          request.target_item_id,
          static_cast<unsigned int>(request.material_slot),
          material_before.item_id_,
          static_cast<unsigned int>(
              equipment_emblem_state::SocketCountForEquipmentType(
                  EquipmentType(target_prototype))));
    return 0;
}

Dispatcher_UseEmblemForEquipment::Dispatcher_UseEmblemForEquipment()
    : IDispatcher() {}

Dispatcher_UseEmblemForEquipment::~Dispatcher_UseEmblemForEquipment() {}

int Dispatcher_UseEmblemForEquipment::dispatch_template(
    CUser* user,
    PacketBuf& packet) {
    UseEquipmentEmblemRequest request = {};
    if (!ReadUseEquipmentEmblemRequest(packet, &request)) {
        return LineFunc(
            0,
            "virtual int Dispatcher_UseEmblemForEquipment::dispatch_template(CUser*, PacketBuf&)",
            0,
            0);
    }
    if (!user || user->get_state() != 3 || !user->getCurCharacR() ||
        user->CheckInTrade()) {
        SendUseEquipmentEmblemFailure(user,
                                      kUseEquipmentEmblemInvalidState);
        return 0;
    }
    if (!IsMainEquipmentSlot(request.target_slot)) {
        SendUseEquipmentEmblemFailure(user,
                                      kUseEquipmentEmblemInvalidTarget);
        return 0;
    }
    if (user->CheckItemLock(kMainInventory, request.target_slot)) {
        SendUseEquipmentEmblemFailure(user, kUseEquipmentEmblemLockedItem);
        return 0;
    }

    CInventory* const inventory = user->getCurCharacInvenW();
    if (!inventory || !G_CDataManager() ||
        inventory->CheckValidSlot(1, request.target_slot) != 1) {
        SendUseEquipmentEmblemFailure(user,
                                      kUseEquipmentEmblemInvalidTarget);
        return 0;
    }
    const Inven_Item target_before = inventory->GetInvenSlot(
        kMainInventory, request.target_slot);
    if (target_before.item_id_ == 0 ||
        target_before.item_category_ != 1u ||
        target_before.item_id_ != request.target_item_id ||
        !target_before.IsEquipmentEmblemStateOwned()) {
        SendUseEquipmentEmblemFailure(user,
                                      kUseEquipmentEmblemInvalidTarget);
        return 0;
    }
    const CItem* const target_prototype =
        G_CDataManager()->find_item(target_before.item_id_);
    const int equipment_type = EquipmentType(target_prototype);
    const uint8_t socket_count =
        equipment_emblem_state::SocketCountForEquipmentType(equipment_type);
    if (!equipment_emblem_state::IsEligibleOpeningTarget(target_prototype) ||
        request.material_count > socket_count) {
        SendUseEquipmentEmblemFailure(user,
                                      kUseEquipmentEmblemInvalidTarget);
        return 0;
    }

    Inven_Item target_after = target_before;
    bool selected_sockets[equipment_emblem_state::kMaximumSocketCount] = {
        false, false};
    std::vector<AggregatedEmblemMaterial> materials;
    materials.reserve(request.material_count);
    for (uint8_t index = 0u; index < request.material_count; ++index) {
        const UseEquipmentEmblemMaterialRequest& request_material =
            request.materials[index];
        if (!IsMainMaterialSlot(request_material.material_slot) ||
            request_material.material_slot == request.target_slot ||
            request_material.socket_index >= socket_count ||
            selected_sockets[request_material.socket_index]) {
            SendUseEquipmentEmblemFailure(
                user, kUseEquipmentEmblemInvalidMaterial);
            return 0;
        }
        selected_sockets[request_material.socket_index] = true;
        if (user->CheckItemLock(
                kMainInventory, request_material.material_slot)) {
            SendUseEquipmentEmblemFailure(
                user, kUseEquipmentEmblemLockedItem);
            return 0;
        }

        const Inven_Item material_before = inventory->GetInvenSlot(
            kMainInventory, request_material.material_slot);
        if (material_before.item_id_ == 0 ||
            material_before.item_id_ != request_material.emblem_item_id ||
            _checkTimeoutItem(material_before) != 0) {
            SendUseEquipmentEmblemFailure(
                user, kUseEquipmentEmblemInvalidMaterial);
            return 0;
        }
        if (static_cast<uint32_t>(request_material.emblem_item_id) >
            0x00fffffeu) {
            SendUseEquipmentEmblemFailure(
                user, kUseEquipmentEmblemInvalidMaterial);
            return 0;
        }
        const CItem* const emblem_prototype =
            G_CDataManager()->find_item(request_material.emblem_item_id);
        const uint16_t socket_mask =
            equipment_emblem_state::SocketMaskForEquipmentType(
                equipment_type, request_material.socket_index);
        if (!equipment_emblem_state::IsCompatibleEmblem(
                emblem_prototype, socket_mask) ||
            !target_after.SetEquipmentEmblemItemId(
                request_material.socket_index,
                static_cast<uint32_t>(request_material.emblem_item_id))) {
            SendUseEquipmentEmblemFailure(
                user, kUseEquipmentEmblemInvalidMaterial);
            return 0;
        }

        std::vector<AggregatedEmblemMaterial>::iterator aggregate =
            materials.end();
        for (std::vector<AggregatedEmblemMaterial>::iterator candidate =
                 materials.begin();
             candidate != materials.end(); ++candidate) {
            if (candidate->slot == request_material.material_slot) {
                aggregate = candidate;
                break;
            }
        }
        if (aggregate == materials.end()) {
            AggregatedEmblemMaterial material = {};
            material.slot = request_material.material_slot;
            material.item_id = request_material.emblem_item_id;
            material.count = 1;
            material.before = material_before;
            materials.push_back(material);
        } else {
            if (aggregate->item_id != request_material.emblem_item_id ||
                !SameItemImage(aggregate->before, material_before)) {
                SendUseEquipmentEmblemFailure(
                    user, kUseEquipmentEmblemInvalidMaterial);
                return 0;
            }
            ++aggregate->count;
        }
    }
    for (std::vector<AggregatedEmblemMaterial>::const_iterator material =
             materials.begin();
         material != materials.end(); ++material) {
        if (material->before.get_add_info() < material->count) {
            SendUseEquipmentEmblemFailure(
                user, kUseEquipmentEmblemInvalidMaterial);
            return 0;
        }
    }

    InventoryMemory expected_memory;
    InventoryMemory desired_memory;
    CInventory expected;
    CInventory desired;
    if (!expected.SetInventoryMemory(&expected_memory) ||
        !desired.SetInventoryMemory(&desired_memory) ||
        !expected.copy_transaction_state(*inventory) ||
        !desired.copy_transaction_state(expected)) {
        SendUseEquipmentEmblemFailure(user,
                                      kUseEquipmentEmblemInvalidTarget);
        return 0;
    }
    desired.detach_transaction_observers();
    (void)desired.update_item(
        kMainInventory, request.target_slot, target_after);
    const Inven_Item* const staged_target =
        desired.GetInvenRef(1, request.target_slot);
    if (!staged_target || !SameItemImage(*staged_target, target_after)) {
        SendUseEquipmentEmblemFailure(user,
                                      kUseEquipmentEmblemInvalidTarget);
        return 0;
    }
    for (std::vector<AggregatedEmblemMaterial>::const_iterator material =
             materials.begin();
         material != materials.end(); ++material) {
        if (desired.delete_item(kMainInventory,
                                material->slot,
                                material->count,
                                kEquipmentEmblemDeleteReason,
                                false) != 1) {
            SendUseEquipmentEmblemFailure(
                user, kUseEquipmentEmblemInvalidMaterial);
            return 0;
        }
    }

    PacketGuard success;
    if (!BuildUseEquipmentEmblemSuccess(success, materials)) {
        SendUseEquipmentEmblemFailure(user,
                                      kUseEquipmentEmblemInvalidTarget);
        return 0;
    }
    if (!inventory->commit_transaction_state(expected, desired)) {
        SendUseEquipmentEmblemFailure(user,
                                      kUseEquipmentEmblemInvalidTarget);
        return 0;
    }
    if (user->SaveInventory() != 1) {
        const bool rolled_back =
            inventory->commit_transaction_state(desired, expected);
        SendUseEquipmentEmblemFailure(
            user,
            rolled_back ? kUseEquipmentEmblemInvalidTarget
                        : kUseEquipmentEmblemInvalidState);
        return 0;
    }

    for (std::vector<AggregatedEmblemMaterial>::const_iterator material =
             materials.begin();
         material != materials.end(); ++material) {
        LogMaterialDeletion(user,
                            material->before,
                            material->count,
                            kEquipmentEmblemDeleteReason);
    }

    // CMD719 success updates only material counts. Publish the target's
    // compact-list postimage first and never send material NOTI14, otherwise
    // the callback would apply the same material debit twice.
    user->SendUpdateItemList(static_cast<CUser::eSendTarget>(1),
                             kMainItemSpace,
                             request.target_slot);
    user->Send(success);

    cMyTrace trace("CMD719 use equipment emblem", __LINE__, 5);
    trace("[CMD719][SUCCESS] target_slot(%u) target_item(%d) material_count(%u)",
          static_cast<unsigned int>(request.target_slot),
          request.target_item_id,
          static_cast<unsigned int>(request.material_count));
    return 0;
}
