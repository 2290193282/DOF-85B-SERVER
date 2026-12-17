#include "old_game/economy/equipment/packet_dispatcher_add_equipment_effect.h"

#include <cstring>
#include <stdint.h>

#include "common/config.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/global_tools.h"
#include "common/manager/user_history_log_abi.h"
#include "common/types/stackable_value_types.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_game/economy/equipment/equipment_material_mutation.h"
#include "old_game/economy/equipment/cn_rental_runtime.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/inventory/item.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace {

const int kEquipmentEffectInvalidTargetError = 4;
const int kEquipmentEffectInvalidSourceError = 17;
const int kEquipmentEffectSealedTargetError = 18;
const int kEquipmentEffectIneligibleTargetError = 19;
const int kEquipmentEffectInsufficientSourceError = 22;
const int kEquipmentEffectLockedItemError = 213;
const eItemDelReason kEquipmentEffectRuneDeleteReason =
    static_cast<eItemDelReason>(3);

struct AddEquipmentEffectRequest {
    uint32_t opaque_00[4];
    int32_t target_main_inventory_slot;
    int32_t rune_main_inventory_slot;
};

bool ReadRequest(PacketBuf& packet, AddEquipmentEffectRequest* request) {
    if (!request) {
        return false;
    }
    for (int index = 0; index < 4; ++index) {
        if (packet.get_int(request->opaque_00[index]) != 1) {
            return false;
        }
    }
    if (packet.get_int(request->target_main_inventory_slot) != 1 ||
        packet.get_int(request->rune_main_inventory_slot) != 1) {
        return false;
    }
    return packet.is_business_read_complete();
}

void SendFailure(CUser* user, int error) {
    PacketGuard response;
    response.put_header(1, ENUM_CMDPACKET_ADD_EQUIPMENT_EFFECT);
    response.put_byte(0);
    response.put_byte(error);
    response.finalize(true);
    user->Send(response);
}

bool BuildSuccess(PacketGuard& response,
                  int target_item_id,
                  int effect_id,
                  int target_slot) {
    return response.put_header(
               1, ENUM_CMDPACKET_ADD_EQUIPMENT_EFFECT) == 1 &&
           response.put_byte(1) == 1 &&
           response.put_int(0) == 1 &&
           response.put_int(0) == 1 &&
           response.put_int(target_item_id) == 1 &&
           response.put_int(effect_id) == 1 &&
           response.put_int(target_slot) == 1 &&
           response.finalize(true) != 0 && response.is_finallized() &&
           response.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace

Dispatcher_AddEquipmentEffect::Dispatcher_AddEquipmentEffect()
    : IDispatcher() {}

Dispatcher_AddEquipmentEffect::~Dispatcher_AddEquipmentEffect() {}

int Dispatcher_AddEquipmentEffect::dispatch_template(CUser* user,
                                                      PacketBuf& packet) {
    AddEquipmentEffectRequest request = {};
    if (!ReadRequest(packet, &request)) {
        return LineFunc(
            0,
            "virtual int Dispatcher_AddEquipmentEffect::dispatch_template(CUser*, PacketBuf&)",
            0,
            0);
    }
    if (!user || user->get_state() != 3 || user->CheckInTrade()) {
        if (user) SendFailure(user, kEquipmentEffectInvalidTargetError);
        return 0;
    }

    const int target_slot = request.target_main_inventory_slot;
    const int rune_slot = request.rune_main_inventory_slot;
    // CLIENT_EA: request sender @0x0106D090 addresses both operands through
    // the same n2_61 main-inventory table.  Slots 0..2 are reserved; the
    // prototype checks below decide whether the selected record is a weapon
    // or the registered effect rune.
    if (target_slot < oldsrv::config::kMainInventoryQuickSlotFirst ||
        target_slot > oldsrv::config::kMainInventoryLastSlot) {
        SendFailure(user, kEquipmentEffectInvalidTargetError);
        return 0;
    }
    if (rune_slot < oldsrv::config::kMainInventoryQuickSlotFirst ||
        rune_slot > oldsrv::config::kMainInventoryLastSlot ||
        target_slot == rune_slot) {
        SendFailure(user, kEquipmentEffectInvalidSourceError);
        return 0;
    }
    if (user->CheckItemLock(1, target_slot) ||
        user->CheckItemLock(1, rune_slot)) {
        SendFailure(user, kEquipmentEffectLockedItemError);
        return 0;
    }

    CInventory* const inventory = user->getCurCharacInvenW();
    const Inven_Item target_before = inventory->GetInvenSlot(1, target_slot);
    const Inven_Item rune_before = inventory->GetInvenSlot(1, rune_slot);
    CItem* const target_prototype =
        G_CDataManager()->find_item(target_before.item_id_);
    CItem* const rune_prototype =
        G_CDataManager()->find_item(rune_before.item_id_);
    if (target_before.item_category_ != 1 || !target_prototype ||
        !target_prototype->vtable_) {
        SendFailure(user, kEquipmentEffectInvalidTargetError);
        return 0;
    }
    if (target_before.seal_or_state_ != 0) {
        SendFailure(user, kEquipmentEffectSealedTargetError);
        return 0;
    }
    // The current rental catalogue prototypes forbid "equipment effect chn".
    // Consult the startup PVF sidecar, not a permanent hardcoded ID blacklist.
    if (cn_rental::ForbidsEquipmentEffect(target_before.item_id_)) {
        SendFailure(user, kEquipmentEffectIneligibleTargetError);
        return 0;
    }
    if (
        target_prototype->vtable_->get_item_type(target_prototype) !=
            oldsrv::config::kEquipmentTypeWeapon ||
        target_prototype->get_rarity() < 2) {
        SendFailure(user, kEquipmentEffectIneligibleTargetError);
        return 0;
    }
    if (rune_before.item_category_ != 2 || !rune_prototype ||
        rune_prototype->is_stackable() != 1) {
        SendFailure(user, kEquipmentEffectInvalidSourceError);
        return 0;
    }

    const CStackableItem* const rune =
        static_cast<const CStackableItem*>(rune_prototype);
    const int effect_id = rune->equipment_effect_id();
    if (rune->GetItemType() !=
            STACKABLE_SERVER_ITEM_TYPE_EQUIPMENT_EFFECT ||
        (effect_id != 0 && effect_id != 1)) {
        SendFailure(user, kEquipmentEffectInvalidSourceError);
        return 0;
    }
    if (target_before.GetEquipmentEffectId() == effect_id) {
        SendFailure(user, kEquipmentEffectInvalidTargetError);
        return 0;
    }

    Inven_Item target_after = target_before;
    target_after.SetEquipmentEffectId(static_cast<uint8_t>(effect_id));
    uint32_t remaining_runes = 0u;
    PacketGuard success;
    if (!equipment::PredictMaterialRemainingStackCount(
            rune_before, 1, &remaining_runes)) {
        SendFailure(user, kEquipmentEffectInsufficientSourceError);
        return 0;
    }
    if (!BuildSuccess(success,
                      target_before.item_id_,
                      effect_id,
                      target_slot)) {
        SendFailure(user, kEquipmentEffectInvalidTargetError);
        return 0;
    }

    Inven_Item rune_after;
    if (equipment::CommitEquipmentTransformWithMaterial(
            inventory,
            static_cast<uint16_t>(target_slot),
            target_before,
            target_after,
            static_cast<uint16_t>(rune_slot),
            rune_before,
            1,
            kEquipmentEffectRuneDeleteReason,
            false,
            &rune_after) !=
        equipment::EQUIPMENT_MATERIAL_MUTATION_COMMITTED) {
        SendFailure(user, kEquipmentEffectInvalidTargetError);
        return 0;
    }

    if (user->SaveInventory() != 1) {
        (void)inventory->update_item(
            static_cast<INVEN_TYPE>(1), target_slot, target_before);
        (void)inventory->update_item(
            static_cast<INVEN_TYPE>(1), rune_slot, rune_before);
        const Inven_Item* const restored_target =
            inventory->GetInvenRef(1, target_slot);
        const Inven_Item* const restored_rune =
            inventory->GetInvenRef(1, rune_slot);
        if (!restored_target || !restored_rune ||
            std::memcmp(restored_target,
                        &target_before,
                        sizeof(target_before)) != 0 ||
            std::memcmp(restored_rune,
                        &rune_before,
                        sizeof(rune_before)) != 0) {
            return LineFunc(
                0,
                "Dispatcher_AddEquipmentEffect inventory rollback",
                0,
                0);
        }
        SendFailure(user, kEquipmentEffectInvalidTargetError);
        return 0;
    }

    cUserHistoryLog* const history = CUser_history_log(user);
    if (history) {
        history->ItemDel(
            static_cast<INVEN_TYPE>(1),
            rune_after.item_id_ == rune_before.item_id_
                ? static_cast<int>(remaining_runes)
                : 0,
            1,
            rune_before,
            kEquipmentEffectRuneDeleteReason);
    }
    user->Send(success);
    user->SendUpdateItemList(static_cast<CUser::eSendTarget>(1),
                             static_cast<ENUM_ITEMSPACE>(0),
                             rune_slot);
    user->SendUpdateItemList(static_cast<CUser::eSendTarget>(1),
                             static_cast<ENUM_ITEMSPACE>(0),
                             target_slot);
    return 0;
}
