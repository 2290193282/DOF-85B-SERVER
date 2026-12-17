#include "old_game/economy/equipment/equipment_emblem_state.h"

#include "common/config.h"
#include "common/manager/global_lifecycle.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/inventory/item.h"

namespace equipment_emblem_state {
namespace {

enum SocketMask {
    kSocketA = 1,
    kSocketB = 2,
    kSocketC = 4,
    kSocketD = 8,
    kSocketS = 16,
};

int EquipmentType(const CItem* prototype) {
    return prototype && prototype->vtable_ &&
                   prototype->vtable_->get_item_type
               ? prototype->vtable_->get_item_type(prototype)
               : oldsrv::config::kEquipmentTypeInvalid;
}

bool ResolvePrototype(const Inven_Item& item,
                      const CItem** prototype,
                      int* equipment_type) {
    if (!prototype || !equipment_type || item.item_category_ != 1u ||
        item.item_id_ <= 0 || !G_CDataManager()) {
        return false;
    }
    const CItem* const resolved =
        G_CDataManager()->find_item(item.item_id_);
    const int resolved_type = EquipmentType(resolved);
    if (!resolved || SocketCountForEquipmentType(resolved_type) == 0u) {
        return false;
    }
    *prototype = resolved;
    *equipment_type = resolved_type;
    return true;
}

}  // namespace

uint8_t SocketCountForEquipmentType(int equipment_type) {
    switch (equipment_type) {
        case oldsrv::config::kEquipmentTypeCoat:
        case oldsrv::config::kEquipmentTypeShoulder:
        case oldsrv::config::kEquipmentTypePants:
        case oldsrv::config::kEquipmentTypeShoes:
        case oldsrv::config::kEquipmentTypeWaist:
        case oldsrv::config::kEquipmentTypeAmulet:
        case oldsrv::config::kEquipmentTypeWrist:
        case oldsrv::config::kEquipmentTypeRing:
            return 2u;
        case oldsrv::config::kEquipmentTypeSupport:
        case oldsrv::config::kEquipmentTypeMagicStone:
            return 1u;
        default:
            return 0u;
    }
}

uint16_t SocketMaskForEquipmentType(int equipment_type,
                                    uint8_t socket_index) {
    if (socket_index >= SocketCountForEquipmentType(equipment_type)) {
        return 0u;
    }
    switch (equipment_type) {
        case oldsrv::config::kEquipmentTypeCoat:
        case oldsrv::config::kEquipmentTypePants:
            return kSocketC;
        case oldsrv::config::kEquipmentTypeShoulder:
        case oldsrv::config::kEquipmentTypeAmulet:
            return kSocketB;
        case oldsrv::config::kEquipmentTypeShoes:
        case oldsrv::config::kEquipmentTypeWrist:
            return kSocketD;
        case oldsrv::config::kEquipmentTypeWaist:
        case oldsrv::config::kEquipmentTypeRing:
            return kSocketA;
        case oldsrv::config::kEquipmentTypeSupport:
        case oldsrv::config::kEquipmentTypeMagicStone:
            return kSocketS;
        default:
            return 0u;
    }
}

bool IsEligibleOpeningTarget(const CItem* prototype) {
    return prototype && prototype->is_stackable() != 1 &&
           SocketCountForEquipmentType(EquipmentType(prototype)) != 0u &&
           prototype->get_rarity() >= 2;
}

bool IsCompatibleEmblem(const CItem* prototype, uint16_t socket_mask) {
    if (!prototype || prototype->is_stackable() != 1 ||
        !prototype->vtable_ || !prototype->vtable_->get_item_type ||
        prototype->vtable_->get_item_type(prototype) != 20) {
        return false;
    }
    return (static_cast<const CStackableItem*>(prototype)
                ->getJewelTargetSocket() &
            static_cast<int>(socket_mask)) != 0;
}

bool HasLegacyCompactOrRawState(const Inven_Item& item) {
    const RandomOption& option =
        item.chronicle_random_option_.random_option();
    for (int index = 0; index < 3; ++index) {
        const RandomOptionField& field = option.option_fields_[index];
        if (field.option_index_ != 0u || field.first_value_ != 0u ||
            field.second_value_ != 0u) {
            return true;
        }
    }
    return option.initial_seed_.seed_ != 0u ||
           option.changed_option_.option_index_ != 0u ||
           option.changed_option_.first_value_ != 0u ||
           option.changed_option_.second_value_ != 0u ||
           option.changed_option_seed_.seed_ != 0u;
}

bool UsesEquipmentEmblemCompactWire(const Inven_Item& item) {
    // Only an explicitly initialized codec owns the compact list.  An
    // eligible unopened item must retain its existing compact RandomOption
    // projection.  If the marker appears on an ineligible/corrupt item,
    // ProjectCompactWireValues fails closed instead of falling back.
    return item.IsEquipmentEmblemStateOwned();
}

bool ProjectCompactWireValues(
    const Inven_Item& item,
    uint8_t* value_count,
    int32_t values[kMaximumSocketCount]) {
    if (!value_count || !values) return false;
    *value_count = 0u;
    values[0] = 0;
    values[1] = 0;

    const CItem* target = 0;
    int equipment_type = oldsrv::config::kEquipmentTypeInvalid;
    if (!ResolvePrototype(item, &target, &equipment_type)) return false;
    if (!item.IsEquipmentEmblemStateOwned()) {
        // An eligible but unopened item must keep vfunc+0x238 empty.  Its raw
        // RandomOption block is serialized later and remains untouched.
        return true;
    }

    const uint8_t socket_count = SocketCountForEquipmentType(equipment_type);
    for (uint8_t socket = 0u; socket < socket_count; ++socket) {
        const uint32_t emblem_id = item.GetEquipmentEmblemItemId(socket);
        if (emblem_id == 0u) {
            // ApplyTwoItemRandomOptionValues ignores zero and the socket
            // vector stays empty.  The client checks this exact -1 sentinel
            // at 0x010138F3; it is nonzero (so the slot exists), while
            // EDFA40 treats it as unfilled because it is not positive.
            values[socket] = -1;
            continue;
        }
        if (emblem_id > 0x00fffffeu) return false;
        const CItem* const emblem =
            G_CDataManager()->find_item(static_cast<int>(emblem_id));
        if (!IsCompatibleEmblem(
                emblem,
                SocketMaskForEquipmentType(equipment_type, socket))) {
            return false;
        }
        values[socket] = static_cast<int32_t>(emblem_id);
    }
    *value_count = socket_count;
    return true;
}

}  // namespace equipment_emblem_state
