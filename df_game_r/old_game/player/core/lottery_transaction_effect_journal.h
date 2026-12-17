#ifndef OLDSRV_OLD_GAME_PLAYER_CORE_LOTTERY_TRANSACTION_EFFECT_JOURNAL_H_
#define OLDSRV_OLD_GAME_PLAYER_CORE_LOTTERY_TRANSACTION_EFFECT_JOURNAL_H_

#include <stddef.h>
#include <stdint.h>
#include <vector>

#include "old_game/economy/inventory/inventory.h"

class CUser;
class PacketGuard;

namespace lottery_transaction {

// Reuse CMD27's native reward serializer for durable lottery owners. This is
// a protocol adapter only; it neither chooses a reward nor mutates inventory.
bool BuildPreparedRewardResponse(PacketGuard& packet, CUser& user,
    int source_slot, int inserted_slot, const Inven_Item& reward,
    int reported_add_info);

class InventoryEffectJournal {
public:
    enum EffectKind {
        kItemDelete,
        kUpgradeDisjoint,
        kEventWeaponRemoved,
        kDatabaseItemAdd,
        kItemAdd,
        kShootingStarNotification,
        kMoneyAdd,
        kMoneySubtract,
        kEventCoinAdd,
    };

    struct Effect {
        Effect();

        EffectKind kind;
        int inventory_type;
        int value_1;
        int value_2;
        int reason;
        unsigned int item_id;
        unsigned int count;
        unsigned int final_value;
        unsigned int requested_value;
        Inven_Item item;
    };

    void Clear();
    void Append(const InventoryEffectJournal& source);

    void RecordItemDelete(int inventory_type,
                          int remaining_count,
                          int deleted_count,
                          const Inven_Item& item,
                          int reason);
    void RecordUpgradeDisjoint(unsigned int item_id,
                               unsigned int upgrade);
    void RecordEventWeaponRemoved(unsigned int item_id);
    void RecordDatabaseItemAdd(unsigned int item_id,
                               unsigned int count,
                               int log_type);
    void RecordItemAdd(int inventory_type,
                       int resulting_count,
                       int added_count,
                       const Inven_Item& item,
                       int reason);
    // A transaction may apply equipment options to desired rows after all
    // insertion effects have been recorded.  Address the nth ItemAdd in
    // insertion order so multi-result recipes cannot overwrite one another's
    // history snapshot.
    bool UpdateItemAddSnapshot(size_t item_add_ordinal,
                               const Inven_Item& item);
    void RecordShootingStarNotification(unsigned int count);
    void RecordMoneyAdd(unsigned int final_money,
                        unsigned int added_money,
                        int reason);
    void RecordMoneySubtract(unsigned int final_money,
                             unsigned int used_money,
                             unsigned int requested_money,
                             int reason);
    void RecordEventCoinAdd(unsigned int final_coin,
                            unsigned int added_coin,
                            int reason);

    // Prepare performs every allocation under our control before inventory
    // commit.  Publish is called only after the desired state is committed.
    bool Prepare(CUser& user) const;
    void Publish(CUser& user) const;

private:
    std::vector<Effect> effects_;
};

bool PreviewDeleteInventoryItem(CInventory& preview,
                                INVEN_TYPE inventory_type,
                                int slot,
                                int count,
                                eItemDelReason reason,
                                InventoryEffectJournal& journal);

int PreviewInsertInventoryItem(CInventory& preview,
                               const Inven_Item& item,
                               eItemAddReason committed_reason,
                               InventoryEffectJournal& journal);

}  // namespace lottery_transaction

#endif  // OLDSRV_OLD_GAME_PLAYER_CORE_LOTTERY_TRANSACTION_EFFECT_JOURNAL_H_
