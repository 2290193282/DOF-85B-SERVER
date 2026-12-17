#ifndef OLDSRV_MONSTER_CARD_UPGRADE_STATE_H_
#define OLDSRV_MONSTER_CARD_UPGRADE_STATE_H_

#include <stdint.h>

struct Inven_Item;

namespace monster_card_upgrade_state {

// Prototype classification is PVF-owned, not inferred from an item-id range.
bool IsMonsterCard(int item_id);
bool CanUseAsUpgradeMaterial(int item_id);
bool IsUpgradeableMonsterCard(int item_id, uint8_t current_grade);
int MaximumUpgradeGrade(int item_id);
bool CanStackTogether(const Inven_Item& existing, const Inven_Item& incoming);
uint8_t WireGrade(const Inven_Item& item);
uint8_t WireItemAttr(const Inven_Item& item);

}  // namespace monster_card_upgrade_state

#endif
