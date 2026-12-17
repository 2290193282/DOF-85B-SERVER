#include "old_data/PVF/equipment/item_upgrade.h"

#include <stdint.h>

#include "common/config.h"
#include "old_game/economy/equipment/cn_upgrade_protection_policy.h"
#include "old_game/economy/equipment/equipment_material_mutation.h"
#include "old_game/player/core/action_point_packet_dispatchers.h"
#include "old_data/PVF/data/datamanager/server_parameter_script.h"
#include "core/config/env/environment.h"
#include "old_game/activity/reward/event_manager_abi.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "old_game/economy/inventory/item.h"
#include "old_game/economy/equipment/item_amplifier_abi.h"
#include "common/manager/statistics_runtime.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_data/PVF/event/event_upgrade_jar_script.h"
#include "old_data/db/equipment_upgrade/db_req_item_upgrade_log.h"
#include "old_game/activity/schedule/reduce_upgrade_item_pay.h"
#include "old_game/activity/schedule/freely_give_item.h"
#include "old_game/economy/equipment/upgrade_room.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/shop/npc_runtime.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/packet_guard.h"
#include "common/manager/mt_rand.h"

namespace {

struct CNProtectionSelection {
    CNProtectionSelection() : slot(0xffffu), policy(), item() {}
    uint16_t slot;
    cn_upgrade_protection::Policy policy;
    Inven_Item item;
};

int ProtectionAction(const Inven_Item& item) {
    CItem* const prototype = G_CDataManager()->find_item(item.item_id_);
    if (!prototype || prototype->is_stackable() != 1) return 0;
    const CStackableItem* const stackable =
        static_cast<const CStackableItem*>(prototype);
    const int actions[] = {73, 74, 122, 123};
    for (unsigned int i = 0; i < sizeof(actions) / sizeof(actions[0]); ++i) {
        if (stackable->verifyStackableAction(
                static_cast<StackableAction::Type>(actions[i]))) {
            return actions[i];
        }
    }
    return 0;
}

CNProtectionSelection SelectCNProtection(CInventory* inventory,
                                          const Inven_Item& target,
                                          const CItem* target_prototype,
                                          uint16_t target_slot,
                                          uint16_t material_slot,
                                          int native_penalty) {
    CNProtectionSelection selected;
    for (int slot = oldsrv::config::kMainInventoryQuickSlotFirst;
         slot <= oldsrv::config::kMainInventoryEtcSlotLast; ++slot) {
        if (slot == target_slot || slot == material_slot ||
            inventory->CheckValidSlot(1, slot) != 1) continue;
        const Inven_Item candidate = inventory->GetInvenSlot(1, slot);
        if (!candidate.item_id_ || candidate.add_info_ <= 0) continue;
        const int action = ProtectionAction(candidate);
        if (!action) continue;
        const CStackableItem* const prototype = static_cast<const CStackableItem*>(
            G_CDataManager()->find_item(candidate.item_id_));
        const std::vector<int>& values = prototype->action_values();
        cn_upgrade_protection::Policy policy;
        if (!cn_upgrade_protection::ResolvePolicy(
                action, target.amplify_option_.hasAbility(), target.GetUpgrade(),
                target_prototype->get_rarity(), native_penalty,
                values.empty() ? 0 : &values[0], values.size(), &policy)) continue;
        // Ascending physical slot order breaks ties. New super coupons always
        // win over standard coupons, independent of template ID ordering.
        if (policy.priority > selected.policy.priority) {
            selected.slot = static_cast<uint16_t>(slot);
            selected.policy = policy;
            selected.item = candidate;
        }
    }
    return selected;
}

}  // namespace

namespace WongWork {

// IDA_EA: 0x854779C
// IDA_NAME: _ZN8WongWork12CItemUpgrade11ProcUpgradeEP5CUserP16MSG_ITEM_UPGRADEP11PacketGuard
// DEMANGLED: WongWork::CItemUpgrade::ProcUpgrade(CUser *,MSG_ITEM_UPGRADE *,PacketGuard *)
int CItemUpgrade::ProcUpgrade(CUser* user,
                              MSG_ITEM_UPGRADE* message,
                              PacketGuard* packet) {
    CInventory* const inventory = user->getCurCharacInvenW();
    Inven_Item target =
        inventory->GetInvenSlot(
            static_cast<INVEN_TYPE>(1), message->body_.target_slot);
    if (target.isEmpty() ||
        target.item_id_ != message->body_.target_item_id) {
        return 4;
    }
    const Inven_Item target_before = target;

    Inven_Item material;
    if (!upgrade_room::ResolveUpgradeMaterial(
            user, message->body_.material_slot, material)) {
        material = inventory->GetInvenSlot(
            static_cast<INVEN_TYPE>(1), message->body_.material_slot);
    }
    if (material.isEmpty()) {
        return 22;
    }
    Event_Upgrade_Jar* const event_upgrade_jar =
        GlobalData::s_pEvent_UpGrade_Jar;
    if (event_upgrade_jar) {
        if (!event_upgrade_jar->CheckMaxLuckyLevel(
                target, material.item_id_)) {
            return 1012;
        }
        event_upgrade_jar->CheckMaterialIndex(material.item_id_);
    }

    ENUM_ERROR error = static_cast<ENUM_ERROR>(0);
    message->body_.upgrade_count = static_cast<uint16_t>(
        _getUpgradeCountByUpgradeItem(target, material, error));
    if (static_cast<int>(error) != 0) {
        return static_cast<int>(error);
    }
    message->body_.upgrade_rate = static_cast<uint8_t>(
        _getUpgradeRateByUpgradeItem(target, material, error));
    if (static_cast<int>(error) != 0) {
        return static_cast<int>(error);
    }

    CItem* const item = G_CDataManager()->find_item(
        static_cast<int32_t>(target.item_id_));
    if (!item) {
        return 4;
    }

    Inven_Item ticket;
    char forced_penalty = 0;
    bool selected_cn_protection = false;
    if (message->body_.ticket_slot != 0xffffu) {
        if (static_cast<uint8_t>(
                item->vtable_->is_possible_kiri_protection(item)) != 1u) {
            return 234;
        }
        ticket = inventory->GetInvenSlot(
            static_cast<INVEN_TYPE>(1), message->body_.ticket_slot);
        if (ticket.isEmpty() || ticket.add_info_ <= 0 ||
            message->body_.ticket_slot == message->body_.target_slot ||
            message->body_.ticket_slot == message->body_.material_slot) {
            return 4;
        }

        selected_cn_protection = cn_upgrade_protection::IsProtectionAction(
            ProtectionAction(ticket));
        if (!selected_cn_protection) {
            UpgradeItemTicketMap& tickets =
                G_CDataManager()
                    ->get_server_parameter_script()
                    ->get_upgrade_item_tickets();
            UpgradeItemTicketMap::iterator found = tickets.find(ticket.item_id_);
            if (found == tickets.end()) {
                return 9;
            }
            const uint8_t upgrade = static_cast<uint8_t>(target.GetUpgrade());
            if (upgrade < found->second.minimum_upgrade ||
                upgrade > found->second.maximum_upgrade) {
                return 8;
            }
            forced_penalty = static_cast<char>(found->second.penalty_protection);
        }
    }

    upgrade_table_t* const table =
        target.amplify_option_.hasAbility()
            ? GlobalData::s_itemAmplifier_->getUpgradeInfoTable()
            : CItemUpgradeTable::getUpgradeInfoTable();
    upgrade_info_t info;
    if (_GetUpgradeInfo(
            &target,
            item,
            *table,
            &info,
            user->get_charac_level()) != 1) {
        return 13;
    }
    if (message->body_.upgrade_count != 0u) {
        info.calculated_cost = 0;
        info.event_material_item_count = 1;
        info.event_material_item_index =
            static_cast<int32_t>(material.item_id_);
    }

    if (!_CheckTargetUsableLv(material, target)) {
        return 19;
    }
    const int portable_error =
        _ProcPortableUpgradeItem(material, target, info);
    if (portable_error != 0) {
        return portable_error;
    }
    if (ticket.item_id_ == 2675470u ||
        ticket.item_id_ == 2675471u) {
        info.calculated_cost = 0;
    }

    if (event_upgrade_jar) {
        event_upgrade_jar->SettingRecipeNUpConunt(
            static_cast<int32_t>(material.item_id_),
            info,
            static_cast<uint8_t>(target.GetUpgrade()));
    }

    if (message->body_.mode == 0u &&
        static_cast<uint8_t>(
            item->vtable_->is_impossible_upgrade(item)) != 0u) {
        return 19;
    }
    if (message->body_.mode == 1u &&
        static_cast<uint8_t>(
            item->vtable_->is_impossible_amplify(item)) != 0u) {
        return 19;
    }

    if (message->body_.ticket_slot != 0xffffu) {
        const Inven_Item current_ticket =
            inventory->GetInvenSlot(
                static_cast<INVEN_TYPE>(1), message->body_.ticket_slot);
        if (current_ticket.item_id_ == 2675471u) {
            info.event_material_item_count =
                message->body_.mode == 0u ? 50 : 10;
        } else if (current_ticket.item_id_ == 2675470u) {
            info.event_material_item_count =
                message->body_.mode == 0u ? 100 : 20;
        }
    }

    const int condition_error =
        _CheckCondition(user, target, item, material, *table, info);
    if (condition_error != 0) {
        return condition_error;
    }
    if (message->body_.mode == 0u &&
        target.amplify_option_.hasAbility()) {
        return 23;
    }
    if (message->body_.mode == 1u &&
        !target.amplify_option_.hasAbility()) {
        return 23;
    }

    CNProtectionSelection cn_protection;
    if (message->body_.upgrade_count == 0u &&
        (message->body_.ticket_slot == 0xffffu || selected_cn_protection)) {
        int native_penalty = table->GetPenaltyType(
            target.GetUpgrade(), static_cast<ENUM_RARITY>(item->get_rarity()), &info);
        // Match the effective penalty in _ProcPenalty. A fortune downgrade
        // is not destruction and must not consume a standard anti-break coupon.
        if (event_upgrade_jar && event_upgrade_jar->isFortune()) {
            native_penalty = 2;
        }
        if (selected_cn_protection) {
            const CStackableItem* const selected_prototype =
                static_cast<const CStackableItem*>(
                    G_CDataManager()->find_item(ticket.item_id_));
            const std::vector<int>& values = selected_prototype->action_values();
            cn_upgrade_protection::Policy selected_policy;
            if (!cn_upgrade_protection::ResolvePolicy(
                    ProtectionAction(ticket), target.amplify_option_.hasAbility(),
                    target.GetUpgrade(), item->get_rarity(), native_penalty,
                    values.empty() ? 0 : &values[0], values.size(), &selected_policy)) {
                return 19;
            }
            // The caller selected this physical coupon slot. Do not replace
            // it with another, higher-priority coupon in the bag (e.g. a
            // super coupon retaining +10 instead of the selected reset-to-0
            // coupon). Response and debit must describe the same choice.
            cn_protection.slot = message->body_.ticket_slot;
            cn_protection.policy = selected_policy;
            cn_protection.item = ticket;
        } else {
            cn_protection = SelectCNProtection(
                inventory, target, item, message->body_.target_slot,
                message->body_.material_slot, native_penalty);
        }
    }
    if (selected_cn_protection && cn_protection.slot == 0xffffu) {
        // An invalid or inapplicable explicitly selected CN coupon must never
        // become an ordinary destructive upgrade.
        return 19;
    }

    packet->put_byte(1);
    const int old_upgrade =
        static_cast<uint8_t>(target.GetUpgrade());
    bool succeeded = false;
    bool fixed_ticket_succeeded = false;
    if (message->body_.upgrade_count != 0u) {
        succeeded = true;
        const unsigned long limit = 99u;
        if (random_->randInt(limit) <
            static_cast<unsigned int>(message->body_.upgrade_rate)) {
            target.SetUpgrade(
                static_cast<uint8_t>(message->body_.upgrade_count));
            fixed_ticket_succeeded = true;
        } else {
            target.SetUpgrade(static_cast<uint8_t>(old_upgrade));
        }
    } else {
        succeeded =
            static_cast<uint8_t>(_DoProcUpgrade(user, &target, &info)) != 0u;

        int charged_cost = 0;
        CEventBase* const event =
            GlobalData::s_event_manager->GetRepeatEvent(50);
        if (event->IsEventing(0) &&
            !target.amplify_option_.hasAbility()) {
            const int reduce_rate =
                static_cast<CReduceUpgradeItemPay*>(
                    GlobalData::s_event_manager->GetRepeatEvent(50))
                    ->GetReduceRate();
            if (reduce_rate > 0) {
                charged_cost =
                    info.calculated_cost -
                    reduce_rate * info.calculated_cost / 100;
                if (charged_cost < 0) {
                    charged_cost = 0;
                }
            }
        } else {
            charged_cost = info.calculated_cost;
        }

        const Inven_Item equipped =
            user->getCurCharacInvenR()->GetInvenSlot(
                static_cast<INVEN_TYPE>(0), 11);
        CItem* const equipped_item = G_CDataManager()->find_item(
            static_cast<int32_t>(equipped.item_id_));
        if (equipped_item) {
            const float current_cost =
                static_cast<float>(charged_cost);
            charged_cost = static_cast<int>(
                static_cast<CEquipItem*>(equipped_item)
                        ->getUpgradeCostDiscount() *
                    current_cost / -100.0f +
                current_cost);
        }

        const eMoneySubReason money_reason =
            static_cast<eMoneySubReason>(
                target.amplify_option_.hasAbility() ? 46 : 13);
        const int money_consumed =
            upgrade_room::IsOwnerUpgradeContextActive(user)
                ? upgrade_room::ConsumeUpgradeMoney(
                      user, charged_cost, static_cast<int>(money_reason))
                : user->getCurCharacInvenW()->use_money(
                      charged_cost, money_reason, true);
        if (static_cast<uint8_t>(money_consumed) != 1u) {
            return 10;
        }
    }

    const int material_consumed =
        upgrade_room::IsOwnerUpgradeContextActive(user)
            ? upgrade_room::ConsumeUpgradeMaterial(
                  user,
                  message->body_.material_slot,
                  static_cast<int>(material.item_id_),
                  info.event_material_item_count,
                  12)
            : user->getCurCharacInvenW()->delete_item(
                  static_cast<INVEN_TYPE>(1),
                  message->body_.material_slot,
                  info.event_material_item_count,
                  static_cast<eItemDelReason>(12),
                  true);
    if (static_cast<uint8_t>(material_consumed) != 1u) {
        return 17;
    }
    if (message->body_.upgrade_count != 0u) {
        user->history_log().apply_Item(
            static_cast<int32_t>(material.item_id_),
            static_cast<int32_t>(target.item_id_),
            static_cast<eApplyItemReason>(1));
    }

    bool protected_target_committed = false;
    uint16_t consumed_ticket_slot =
        succeeded ? 0xffffu : message->body_.ticket_slot;
    if (!succeeded && cn_protection.slot != 0xffffu) {
        Inven_Item protected_target = target;
        protected_target.SetUpgrade(
            static_cast<uint8_t>(cn_protection.policy.retained_level));
        Inven_Item protection_after;
        const equipment::EquipmentMaterialMutationResult committed =
            equipment::CommitEquipmentTransformWithMaterial(
                inventory, message->body_.target_slot, target_before,
                protected_target, cn_protection.slot, cn_protection.item, 1,
                static_cast<eItemDelReason>(3), true, &protection_after);
        if (committed != equipment::EQUIPMENT_MATERIAL_MUTATION_COMMITTED) {
            // This branch cannot fall through to _ProcPenalty: in particular,
            // a failed coupon debit must not destroy the protected target.
            user->SendUpdateItemList(static_cast<CUser::eSendTarget>(1),
                                    static_cast<ENUM_ITEMSPACE>(0), 0);
            return 17;
        }
        target = protected_target;
        protected_target_committed = true;
        consumed_ticket_slot = cn_protection.slot;
        user->history_log().apply_Item(
            cn_protection.item.item_id_, target.item_id_,
            static_cast<eApplyItemReason>(0));
    }

    GetInstanceValueStatistic()->AddValueStatistic(
        static_cast<VALUE_STATISTIC_FIELD>(14),
        user,
        static_cast<unsigned int>(info.calculated_cost));

    packet->put_byte(message->body_.mode);
    packet->put_short(message->body_.material_slot);
    const Inven_Item remaining_material =
        user->getCurCharacInvenW()->GetInvenSlot(
            static_cast<INVEN_TYPE>(1), message->body_.material_slot);
    packet->put_int(remaining_material.get_add_info());
    packet->put_short(consumed_ticket_slot);
    if (protected_target_committed) {
        // ABACA accepts a decreased protected result (resultCode=2) with
        // ordinary source 0, not the native event-only source kinds 2/3.
        packet->put_byte(0);
    } else if (message->body_.upgrade_count != 0u) {
        packet->put_byte(1);
    } else if (event_upgrade_jar && event_upgrade_jar->isNewNPC()) {
        packet->put_byte(2);
    } else if (event_upgrade_jar && event_upgrade_jar->isFortune()) {
        packet->put_byte(3);
    } else {
        packet->put_byte(0);
    }
    packet->put_byte(old_upgrade);

    const int current_upgrade =
        static_cast<uint8_t>(target.GetUpgrade());
    if (current_upgrade >= table->notice_upgrade_level &&
        (message->body_.upgrade_count == 0u ||
         fixed_ticket_succeeded)) {
        _NoticeUpgrade(user, target, succeeded);
    }
    if (current_upgrade > 12) {
        DB_ReqItemUpgradeLog::makeRequest(
            static_cast<unsigned int>(
                G_CEnvironment()->get_server_group()),
            target.item_id_,
            static_cast<unsigned int>(user->getCurCharacNo()),
            user->getCurCharacName(),
            static_cast<unsigned int>(current_upgrade),
            succeeded);
    }

    if (succeeded) {
        packet->put_byte(
            message->body_.upgrade_count == 0u ||
                    fixed_ticket_succeeded
                ? 0
                : 1);
        packet->put_byte(current_upgrade);
        packet->put_byte(message->body_.unconstructed_0d_19[0]);
        packet->put_short(message->body_.target_slot);
        packet->put_short(static_cast<uint16_t>(0xffffu));
        if (message->body_.upgrade_count == 0u) {
            APSystem::CUserProc::ClearActionAndSendtoUser(
                user,
                static_cast<APSystem::_ActionGroupIndex>(12),
                0,
                ENUM_PACKETCLASS_NOTIPACKET);
        }
    } else {
        int sell_price = 0;
        G_Store()->GetSellItemPrice(
            target,
            item,
            static_cast<int16_t>(target.add_info_),
            false,
            sell_price);
        GetInstanceValueStatistic()->AddValueStatistic(
            static_cast<VALUE_STATISTIC_FIELD>(15),
            user,
            static_cast<unsigned int>(sell_price));

        if (protected_target_committed) {
            packet->put_byte(2);  // failed upgrade, retained at a lower level
            packet->put_byte(target.GetUpgrade());
            packet->put_byte(message->body_.unconstructed_0d_19[0]);
            packet->put_short(message->body_.target_slot);
            packet->put_short(cn_upgrade_protection::TypeHintSlot(
                ProtectionAction(cn_protection.item), consumed_ticket_slot));
        } else {
            const int penalty_error = _ProcPenalty(
                user, &target, item, message->body_.target_slot, *table, &info,
                packet, &ticket, forced_penalty,
                message->body_.unconstructed_0d_19[0],
                // This is the final super-coupon hint, not the debit slot.
                // CN coupons were handled above; legacy Kiri tickets have
                // no initialized text in the client's super-coupon dialog.
                static_cast<uint16_t>(0xffffu));
            if (penalty_error != 0) {
                if (penalty_error == 216) {
                    user->SendUpdateItem(
                        static_cast<CUser::eSendTarget>(1),
                        static_cast<ENUM_ITEMSPACE>(0), message->body_.material_slot);
                    user->SendUpdateItemList(
                        static_cast<CUser::eSendTarget>(1),
                        static_cast<ENUM_ITEMSPACE>(0), 0);
                }
                return penalty_error;
            }

            // The CN request carries a downgrade-protection ticket separately
            // from upgrade material. Consume it only after _ProcPenalty has
            // replaced the native failure. A successful roll reports FFFF.
            if (message->body_.ticket_slot != 0xffffu) {
                if (static_cast<uint8_t>(
                        user->getCurCharacInvenW()->delete_item(
                            static_cast<INVEN_TYPE>(1), message->body_.ticket_slot,
                            1, static_cast<eItemDelReason>(3), true)) != 1u) {
                    return 17;
                }
                user->history_log().apply_Item(
                    static_cast<int32_t>(ticket.item_id_),
                    static_cast<int32_t>(target.item_id_),
                    static_cast<eApplyItemReason>(0));
            }
        }
    }

    user->history_log().UpgradeItem(
        item->get_index(),
        old_upgrade,
        static_cast<uint8_t>(target.GetUpgrade()),
        succeeded);
    const char* const guild_item_name =
        static_cast<uint8_t>(
            item->vtable_->is_random_option(item)) != 0u
            ? message->body_.guild_item_name
            : item->GetItemName();
    user->makeGuildItemUpgradMessage(
        guild_item_name,
        old_upgrade,
        static_cast<uint8_t>(target.GetUpgrade()),
        succeeded);

    if (target.item_id_ != 0u && !protected_target_committed) {
        const int update_result = inventory->update_item(
            static_cast<INVEN_TYPE>(1),
            message->body_.target_slot,
            target);
        if (update_result == 1 && succeeded &&
            static_cast<int>(static_cast<uint8_t>(target.GetUpgrade())) >
                old_upgrade) {
            freely_give_item::OnNormalUpgradeResult(
                user,
                static_cast<uint32_t>(target.item_id_),
                static_cast<uint8_t>(target.GetUpgrade()),
                true);
        }
    }
    // CMD80's response consumes one coupon in the client's inventory mirror.
    // Its authoritative refresh belongs after that response, in the wrapper.
    // The Upgrade Room directly calls ProcUpgrade with a discarded sink and
    // has no CMD80 response, so preserve its existing immediate refresh.
    if (upgrade_room::IsOwnerUpgradeContextActive(user)) {
        user->SendUpdateItemList(
            static_cast<CUser::eSendTarget>(1),
            static_cast<ENUM_ITEMSPACE>(0),
            0);
    }
    return 0;
}

}  // namespace WongWork
