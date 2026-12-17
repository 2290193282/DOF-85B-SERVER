#include "old_game/economy/mail/mail_trade_value_types.h"
#include "common/config.h"
#include "old_game/economy/trade/item_trade_notification_protocol.h"

#include <cstring>

#include "common/manager/rdar_string_manager_abi.h"
#include "common/manager/money_log_abi.h"
#include "common/manager/user_history_log_abi.h"
#include "infra/security/policy/secu_gold_control_abi.h"
#include "infra/log/format/trace.h"
#include "old_game/appearance/pet/creature.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/packet_guard.h"

namespace {

bool has_escrow_item(const TradeSlot& slot) {
    return !slot.item_.isEmpty();
}

void resync_trade_inventory(CUser* user) {
    if (!user) {
        return;
    }
    user->send_itemspace(0);
    user->send_itemspace(1);
    user->send_itemspace(3);
    user->send_itemspace(7);
    user->send_equip(0);
}

}  // namespace

// IDA_EA: 0x852E3A8
// IDA_NAME: _ZN11CTradeSpace24send_lose_item_for_chinaEP5CUserR10Inven_Item
// DEMANGLED: CTradeSpace::send_lose_item_for_china(CUser *,Inven_Item &)
int CTradeSpace::send_lose_item_for_china(CUser* user, Inven_Item& item) {
    if (item.isEmpty()) {
        return 0;
    }

    char title[0x1d] = {};
    char text[0xff] = {};
    std::strncpy(title,
                 g_scriptStringManager_.findString(4,
                                                    "game_server_msg_287",
                                                    0),
                 sizeof(title));
    std::strncpy(text,
                 g_scriptStringManager_.findString(4,
                                                    "game_server_msg_288",
                                                    0),
                 sizeof(text));

    WongWork::CMailBoxHelper::ReqDBSendNewSystemMail(
        title,
        item,
        0,
        user->getCurCharacNo(),
        text,
        std::strlen(text),
        0,
        static_cast<ENUM_SERVER_GROUP>(user->GetServerGroup()),
        false,
        false);
    return 1;
}

// IDA_EA: 0x852E544
// IDA_NAME: _ZN11CTradeSpace22cancel_trade_for_chinaEP5CUser
// DEMANGLED: CTradeSpace::cancel_trade_for_china(CUser *)
int CTradeSpace::cancel_trade_for_china(CUser* disconnected_user) {
    // Owner-side no-allocation counterpart of
    // BuildCancelItemTradeNotification; both share the exact NOTI16 writer.
    enum { kMaximumTradeEntries = 25, kTradeItemSlots = 24 };
    PacketGuard packets[2];
    item_trade_notification::CancelItemTradeEntry
        entries[2][kMaximumTradeEntries] = {};
    size_t entry_counts[2] = {0u, 0u};
    int destination_slots[2][kTradeItemSlots];
    uint8_t destination_spaces[2][kTradeItemSlots] = {};
    user_creature::PreparedCreatureDatabaseChange
        prepared_creature_slot_changes[2][kTradeItemSlots];
    CInventory* live_inventories[2] = {0, 0};
    CInventory expected_inventories[2];
    CInventory desired_inventories[2];
    InventoryMemory expected_memory[2];
    InventoryMemory desired_memory[2];
    WongWork::CAvatarItemMgr committed_avatar_tokens[2];
    WongWork::CAvatarItemMgr replaced_avatar_managers[2];

    try {
    for (int trader_index = 0; trader_index <= 1; ++trader_index) {
        CUser* const trader = traders_[trader_index];
        if (!trader || !trader->getCurCharacR()) {
            cMyTrace trace(
                "bool CTradeSpace::cancel_trade_for_china(CUser*)",
                1820,
                5);
            trace("CTradeSpace::cancel_trade()\tm_pTraders[user_index]->getCurCharacR()");
            return 0;
        }
        live_inventories[trader_index] = static_cast<CInventory*>(
            trader->getCurCharacInvenW());
        if (!live_inventories[trader_index]) {
            return 0;
        }
        expected_inventories[trader_index].SetInventoryMemory(
            &expected_memory[trader_index]);
        desired_inventories[trader_index].SetInventoryMemory(
            &desired_memory[trader_index]);
        if (!expected_inventories[trader_index].copy_transaction_state(
                *live_inventories[trader_index]) ||
            !desired_inventories[trader_index].copy_transaction_state(
                expected_inventories[trader_index])) {
            return 0;
        }
        desired_inventories[trader_index].detach_transaction_observers();
        for (int item_index = 0; item_index < kTradeItemSlots; ++item_index) {
            destination_slots[trader_index][item_index] = -1;
        }
    }

    for (int trader_index = 0; trader_index <= 1; ++trader_index) {
        CInventory& staged_inventory = desired_inventories[trader_index];
        if (trade_gold_[trader_index] > 0) {
            if (staged_inventory.gain_money(
                    trade_gold_[trader_index],
                    static_cast<eMoneyAddReason>(2),
                    false,
                    0) != trade_gold_[trader_index]) {
                return 0;
            }
            entries[trader_index][entry_counts[trader_index]++] =
                item_trade_notification::CancelItemTradeEntry();
        }

        for (int slot_index = 3; slot_index <= 26; ++slot_index) {
            TradeSlot& trade_slot = trade_slots_[trader_index][slot_index];
            if (!has_escrow_item(trade_slot)) {
                continue;
            }
            if (entry_counts[trader_index] >= kMaximumTradeEntries) {
                return 0;
            }

            const uint8_t trade_type = trade_slot.item_space_;
            Inven_Item item = trade_slot.item_;
            int empty_slot = -1;
            uint8_t destination_item_space = 0u;

            if (trade_type == 1) {
                empty_slot = staged_inventory.insertAvatarIntoInventory(
                    item,
                    static_cast<eAvatarItemAddReason>(3),
                    false);
                destination_item_space = 1u;
            } else if (trade_type == 7) {
                if (item.item_category_ != 5 && item.item_category_ != 6 &&
                    item.item_category_ != 7) {
                    return 0;
                }
                empty_slot = staged_inventory.insertItemIntoCreature(
                    item,
                    static_cast<eItemAddReason>(28),
                    false,
                    false);
                destination_item_space = 7u;
            } else if (trade_type) {
                empty_slot = staged_inventory.insertItemIntoEquipment(
                    item,
                    static_cast<eItemAddReason>(2),
                    true,
                    false);
                destination_item_space = 3u;
            } else {
                empty_slot = staged_inventory.stage_trade_item_into_inventory(
                    item,
                    static_cast<eItemAddReason>(2),
                    true);
            }

            if (empty_slot < 0) {
                return 0;
            }
            if (destination_item_space == 7u &&
                item.item_category_ == 5u &&
                trade_slot.original_slot_ != empty_slot) {
                user_creature::CCreatureMgr* const creature_manager =
                    static_cast<user_creature::CCreatureMgr*>(
                        live_inventories[trader_index]->GetCreatureMgrW());
                if (!creature_manager ||
                    !creature_manager->FindCreatureItem(
                        item.get_add_info()) ||
                    !prepared_creature_slot_changes
                         [trader_index][slot_index - 3]
                             .PrepareSlotChange(
                                 traders_[trader_index],
                                 &item,
                                 traders_[trader_index]->getCurCharacNo(),
                                 empty_slot,
                                 28)) {
                    return 0;
                }
            }
            item_trade_notification::CancelItemTradeEntry entry = {};
            entry.trade_slot = static_cast<uint16_t>(slot_index);
            entry.destination_item_space = destination_item_space;
            entry.destination_slot = static_cast<uint16_t>(empty_slot);
            entries[trader_index][entry_counts[trader_index]++] = entry;
            destination_slots[trader_index][slot_index - 3] = empty_slot;
            destination_spaces[trader_index][slot_index - 3] =
                destination_item_space;
        }

    }
    } catch (...) {
        return 0;
    }

    for (int trader_index = 0; trader_index <= 1; ++trader_index) {
        if (!desired_inventories[trader_index]
                 .prepare_avatar_transaction_token(
                     committed_avatar_tokens[trader_index])) {
            return 0;
        }
    }
    for (int trader_index = 0; trader_index <= 1; ++trader_index) {
        if (!item_trade_notification::PrepareCancelItemTradeNotification(
                *packets[trader_index].get(),
                entry_counts[trader_index] == 0u
                    ? 0
                    : &entries[trader_index][0],
                entry_counts[trader_index])) {
            return 0;
        }
    }

    if (!live_inventories[0]->commit_prepared_transaction_state(
            expected_inventories[0],
            desired_inventories[0],
            committed_avatar_tokens[0],
            replaced_avatar_managers[0])) {
        return 0;
    }
    if (!live_inventories[1]->commit_prepared_transaction_state(
            expected_inventories[1],
            desired_inventories[1],
            committed_avatar_tokens[1],
            replaced_avatar_managers[1])) {
        if (!live_inventories[0]->rollback_prepared_transaction_state(
                desired_inventories[0],
                expected_inventories[0],
                committed_avatar_tokens[0],
                replaced_avatar_managers[0])) {
            resync_trade_inventory(traders_[0]);
            resync_trade_inventory(traders_[1]);
        }
        return 0;
    }

    for (int trader_index = 0; trader_index <= 1; ++trader_index) {
        CUser* const trader = traders_[trader_index];
        const int refunded_gold = trade_gold_[trader_index];
        if (refunded_gold > 0) {
            CUser_history_log(trader)->MoneyAdd(
                live_inventories[trader_index]->get_money(),
                refunded_gold,
                static_cast<eMoneyAddReason>(2));
            write_log_gain_money(2, refunded_gold, trader);
            reinterpret_cast<Secu_GoldControl*>(trader->GetGoldControl())
                ->AddGold(static_cast<unsigned int>(refunded_gold),
                          static_cast<eMoneyAddReason>(2));
        }
        trade_gold_[trader_index] = 0;
        for (int slot_index = 3; slot_index <= 26; ++slot_index) {
            TradeSlot& trade_slot = trade_slots_[trader_index][slot_index];
            if (!has_escrow_item(trade_slot)) {
                continue;
            }
            const int destination_slot =
                destination_slots[trader_index][slot_index - 3];
            const uint8_t destination_space =
                destination_spaces[trader_index][slot_index - 3];
            if (destination_space == 1u &&
                trade_slot.original_slot_ != destination_slot) {
                live_inventories[trader_index]->SendAvatarEvent(
                    50,
                    trade_slot.original_slot_ +
                        oldsrv::config::kAvatarInventorySlotBase,
                    destination_slot +
                        oldsrv::config::kAvatarInventorySlotBase,
                    trade_slot.item_.get_add_info(),
                    0);
            } else if (destination_space == 7u &&
                       trade_slot.original_slot_ != destination_slot) {
                user_creature::CCreatureMgr* const creature_manager =
                    static_cast<user_creature::CCreatureMgr*>(
                        live_inventories[trader_index]->GetCreatureMgrW());
                if (trade_slot.item_.item_category_ == 5u) {
                    user_creature::CCreatureItem* const creature_item =
                        creature_manager
                            ? const_cast<user_creature::CCreatureItem*>(
                                  creature_manager->FindCreatureItem(
                                      trade_slot.item_.get_add_info()))
                            : 0;
                    if (creature_item) {
                        creature_item->SetSlotNo(destination_slot);
                    }
                    if (!creature_item ||
                        !prepared_creature_slot_changes
                             [trader_index][slot_index - 3]
                                 .Commit()) {
                        resync_trade_inventory(traders_[0]);
                        resync_trade_inventory(traders_[1]);
                    }
                    live_inventories[trader_index]->WriteCreatureLog(
                        static_cast<INVEN_TYPE>(3),
                        trade_slot.item_.item_id_,
                        trade_slot.item_.get_add_info(),
                        1,
                        trade_slot.item_.item_category_,
                        static_cast<eItemAddReason>(28));
                }
            }
            if (destination_space == 1u) {
                WongWork::CAvatarItemMgr* const avatar_manager =
                    reinterpret_cast<WongWork::CAvatarItemMgr*>(
                        live_inventories[trader_index]->GetAvatarItemMgrW());
                const char* const ipg_no = avatar_manager->GetIPGAgencyNo(
                    trade_slot.item_.get_add_info());
                CUser_history_log(trader)->AvatarItemAdd(
                    trade_slot.item_.item_id_,
                    trade_slot.item_.get_add_info(),
                    ipg_no ? ipg_no : "",
                    static_cast<eAvatarItemAddReason>(3));
            } else if (destination_space == 7u &&
                       trade_slot.item_.item_category_ != 5u) {
                const Inven_Item* const destination_item =
                    live_inventories[trader_index]->GetInvenRef(
                        3, destination_slot);
                CUser_history_log(trader)->CreatureItemAdd(
                    static_cast<INVEN_TYPE>(3),
                    trade_slot.item_.item_id_,
                    destination_item ? destination_item->get_add_info()
                                     : trade_slot.item_.get_add_info(),
                    trade_slot.item_.get_add_info(),
                    trade_slot.item_.item_category_,
                    static_cast<eItemAddReason>(28));
            } else if (destination_space != 7u) {
                const Inven_Item* const destination_item =
                    destination_space == 3u
                        ? live_inventories[trader_index]->GetInvenRef(
                              0, destination_slot)
                        : live_inventories[trader_index]->GetInvenRef(
                              1, destination_slot);
                const int resulting_count =
                    destination_item ? destination_item->get_add_info()
                                     : trade_slot.item_.get_add_info();
                CUser_history_log(trader)->ItemAdd(
                    static_cast<INVEN_TYPE>(1),
                    trade_slot.item_.item_category_ == 1u
                        ? 1
                        : resulting_count,
                    trade_slot.item_.item_category_ == 1u
                        ? 1
                        : trade_slot.item_.get_add_info(),
                    trade_slot.item_,
                    static_cast<eItemAddReason>(2));
            }
            trade_slot.Reset();
        }
    }

    bool send_failed = false;
    for (int trader_index = 0; trader_index <= 1; ++trader_index) {
        CUser* const trader = traders_[trader_index];
        if (trader && trader != disconnected_user) {
            if (trader->Send(packets[trader_index]) != 1) {
                send_failed = true;
            }
            trader->send_equip(0);
        }
    }
    if (send_failed) {
        resync_trade_inventory(traders_[0]);
        resync_trade_inventory(traders_[1]);
    }
    for (int trader_index = 0; trader_index <= 1; ++trader_index) {
        CUser* const trader = traders_[trader_index];
        if (trader) {
            CUser_history_log(trader)->TradeEnd(
                static_cast<eTradeEndReason>(0), 0, 0, 0, 0);
        }
    }
    return 1;
}

// IDA_EA: 0x852EFFA
// IDA_NAME: _ZN11CTradeSpace12cancel_tradeEv
// DEMANGLED: CTradeSpace::cancel_trade(void)
int CTradeSpace::cancel_trade() {
    if ((traders_[0])->getCurCharacR() &&
        (traders_[1])->getCurCharacR()) {
        return cancel_trade_for_china(0);
    }

    cMyTrace trace("bool CTradeSpace::cancel_trade()", 1928, 5);
    trace("CTradeSpace::cancel_trade()\t0 == m_pTraders[0]->getCurCharacR() || m_pTraders[1]->getCurCharacR()");
    return 0;
}

// IDA_EA: 0x852F086
// IDA_NAME: _ZN11CTradeSpace19cancel_trade_by_disEP5CUser
// DEMANGLED: CTradeSpace::cancel_trade_by_dis(CUser *)
int CTradeSpace::cancel_trade_by_dis(CUser* disconnected_user) {
    return cancel_trade_for_china(disconnected_user);
}
