#include "old_game/economy/inventory/item_timeout_runtime.h"

#include "common/config.h"
#include "common/manager/data_manager.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "old_game/economy/inventory/item.h"
#include "old_game/economy/inventory/inventory.h"
#include "common/manager/system_time.h"

#include <stdint.h>
#include <climits>

namespace {
uint32_t ItemId(const Inven_Item& item) {
    return static_cast<uint32_t>(item.item_id_);
}

uint16_t ItemPeriodDate(const Inven_Item& item) {
    return item.avatar_select_;
}

bool PrototypeAllowsExpiredUse(const CItem* item) {
    if (!item) return false;
    if (item->is_stackable() == 1) {
        return static_cast<const CStackableItem*>(item)
            ->is_usable_when_expired();
    }
    if (item->is_stackable() == 0) {
        return static_cast<const CEquipItem*>(item)
                   ->GetUsableExpiredItemFlag() != 0;
    }
    return false;
}

}  // namespace

bool DecodeItemPeriodDateTime32(uint16_t period_day, int32_t* expiration) {
    if (!expiration) return false;
    // Same epoch and day precision as CEquipItem::make_item and the existing
    // timeout/cargo readers. Widen only the arithmetic, not persisted storage.
    const int64_t value = 1151683200LL +
                          86400LL * static_cast<int64_t>(period_day);
    if (value > INT_MAX) return false;
    *expiration = static_cast<int32_t>(value);
    return true;
}

bool ProjectEquipmentExpirationTimeForWire(const Inven_Item& item,
                                          int32_t* expiration) {
    if (!expiration) return false;
    int32_t value = static_cast<int32_t>(item.chronicle_random_option_.value_);
    if (item.item_category_ != 1u || item.item_id_ <= 0) {
        *expiration = value;
        return true;
    }
    CDataManager* const data = G_CDataManager();
    const CItem* const prototype = data ? data->find_item(item.item_id_) : 0;
    if (!prototype || !prototype->vtable_ ||
        !prototype->vtable_->get_item_type || prototype->is_stackable() != 0)
        return false;
    // Fixed PVF dates already take precedence in CEquipItem_GetExpirationTime32.
    // Avatar/creature and after-unsealing lifetimes have independent owners.
    if (prototype->getUsablePeriod() > 0 &&
        prototype->getExpirationDate() == 0 &&
        prototype->PeriodAfterUnsealing() == 0 &&
        prototype->vtable_->get_item_type(prototype) !=
            oldsrv::config::kEquipmentTypeWeaponAvatar) {
        if (!DecodeItemPeriodDateTime32(ItemPeriodDate(item), &value))
            return false;
    }
    *expiration = value;
    return true;
}

// IDA_EA: 0x867CF8D
// IDA_NAME: _Z17_checkTimeoutItemRK10Inven_Item
// DEMANGLED: _checkTimeoutItem(Inven_Item const&)
int _checkTimeoutItem(const Inven_Item& item) {
    const CItem* const item_data =
        G_CDataManager()->find_item(static_cast<int>(ItemId(item)));
    if (!item_data ||
        (!item_data->getUsablePeriod() && !item_data->getExpirationDate())) {
        return 0;
    }

    // DNF12 CLIENT_EA: equipment importer @0x0204630B and stackable importer
    // @0x0205164C set separate prototype flags for the same marker.  Preserve
    // those concrete owners and centralize only the expiry policy.  The
    // data-manager prototype discriminator keeps both derived accesses
    // type-safe without changing the frozen vtable.
    if (PrototypeAllowsExpiredUse(item_data)) {
        return 0;
    }

    const CItemVTable* const table = item_data->vtable_;
    if (table->is_avatar_item(item_data)) {
        return 0;
    }
    if (table->period_after_unsealing(item_data) && item.seal_or_state_) {
        return 0;
    }

    const int now = GlobalData::system_time()->getCurSec();
    if (table->get_item_type(item_data) ==
            oldsrv::config::kEquipmentTypeWeapon &&
        item_data->getExpirationDate() != 0) {
        return item_data->getExpirationDate() <= now ? 1 : 0;
    }
    int32_t expiration = 0;
    return !DecodeItemPeriodDateTime32(ItemPeriodDate(item), &expiration) ||
                   expiration <= now ? 1 : 0;
}
