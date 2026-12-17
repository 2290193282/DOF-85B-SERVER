#include "old_game/progression/career/monster_card_upgrade_state.h"

#include <algorithm>

#include "common/manager/global_lifecycle.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_data/PVF/equipment/equipment_script.h"
#include "old_game/economy/inventory/inventory.h"

namespace monster_card_upgrade_state {
namespace {
const CStackableItem* Card(int item_id) {
    CDataManager* const data = G_CDataManager();
    CItem* const item = data ? data->find_item(item_id) : 0;
    if (!item || !item->is_stackable() ||
        item->hasCategory(STItemScript::ITEM_CATEGORY_MONSTER_CARD) != 1) {
        return 0;
    }
    return static_cast<const CStackableItem*>(item);
}
}

bool IsMonsterCard(int item_id) { return Card(item_id) != 0; }

bool CanUseAsUpgradeMaterial(int item_id) {
    const CStackableItem* const card = Card(item_id);
    return card &&
        card->hasCategory(STItemScript::ITEM_CATEGORY_UNUPGRADABLE) != 1 &&
        card->hasCategory(STItemScript::ITEM_CATEGORY_CANNOT_BIND) != 1;
}

int MaximumUpgradeGrade(int item_id) {
    const CStackableItem* const card = Card(item_id);
    if (!card) return -1;
    const StackableEnchantTable& table = card->enchant_table();
    // The table map is keyed by mode (22 normal / 21 PvP), not by upgrade
    // level. The per-mode vector is indexed by PVF [enchant index].
    const StackableEnchantTable::const_iterator normal = table.find(22);
    if (normal == table.end() || normal->second.empty()) return -1;
    return std::min(4, static_cast<int>(normal->second.size()) - 1);
}

bool IsUpgradeableMonsterCard(int item_id, uint8_t current_grade) {
    const int maximum = MaximumUpgradeGrade(item_id);
    return CanUseAsUpgradeMaterial(item_id) && maximum > 0 &&
        current_grade < maximum;
}

bool CanStackTogether(const Inven_Item& existing,
                      const Inven_Item& incoming) {
    if (existing.item_id_ != incoming.item_id_) return false;
    if (!IsMonsterCard(existing.item_id_)) return true;
    // Never coalesce two cards whose per-card grade or trade metadata differ.
    return existing.item_attr_ == incoming.item_attr_ &&
        existing.seal_or_state_ == incoming.seal_or_state_ &&
        existing.extend_info_ == incoming.extend_info_;
}

uint8_t WireGrade(const Inven_Item& item) {
    return IsMonsterCard(item.item_id_)
        ? item.GetMonsterCardUpgradeCount() : 0u;
}

uint8_t WireItemAttr(const Inven_Item& item) {
    return IsMonsterCard(item.item_id_)
        ? static_cast<uint8_t>(item.item_attr_ & 0xe0u) : item.item_attr_;
}

}  // namespace monster_card_upgrade_state
