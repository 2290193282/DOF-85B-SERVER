#include "old_game/economy/inventory/inventory.h"

#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "infra/security/policy/secu_protection_field_abi.h"
#include "infra/security/policy/service_restrict_manager_abi.h"
#include "old_data/Login/account_cargo/account_cargo_script.h"
#include "old_data/Login/account_cargo/account_cargo_upgrade_policy.h"
#include "old_data/db/inventory/db_create_account_cargo.h"
#include "old_data/db/inventory/db_upgrade_account_cargo.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"
#include "common/manager/data_manager.h"
#include "old_game/economy/shop/npc_runtime.h"
#include "infra/log/format/trace.h"

namespace {

bool BeginSilentCashTokenUpgrade(CUser* user,
                                 int expected_goods_no,
                                 int expected_item_id,
                                 bool require_delivery_proof,
                                 int delivered_count,
                                 int total_before,
                                 int total_after) {
    if (!user || user->get_state() <= 2 || !user->IsExistAccountCargo() ||
        !user->getCurCharacInvenR() || !user->getCurCharacInvenW()) {
        return false;
    }
    if (ARAD::Singleton<ServiceRestrictManager>::Get()->isRestricted(
            user, RestrictCategory::AuthMobile, 25) ||
        GlobalData::s_pSecuProtectionField->Check(
            user, static_cast<SECURITY_PROTCTION>(5)) != 0) {
        return false;
    }

    CAccountCargo* const account_cargo =
        static_cast<CAccountCargo*>(user->GetAccountCargo());
    CDataManager* const data_manager = G_CDataManager();
    if (!account_cargo || !data_manager) return false;
    AccountCargoScript* const script = AccountCargoAt(data_manager);
    if (!script) return false;

    const int current_capacity = account_cargo->GetCapacity();
    UpgradeInfo* const info = script->GetNextUpgradeInfo(current_capacity);
    if (!info || info->cash_upgrade_item_id == account_cargo_upgrade::kNoItem)
        return false;

    account_cargo_upgrade::Cost source_cost = {
        info->required_item_id, info->required_item_count,
        info->required_gold, info->cash_upgrade_item_id};
    int cost_item_id = -1;
    int cost_item_count = 0;
    int cost_gold = 0;
    if (!account_cargo_upgrade::NormalizeCost(
            info->capacity, source_cost, &cost_item_id,
            &cost_item_count, &cost_gold) ||
        cost_item_count != 1 || cost_gold != 0 ||
        (expected_goods_no > 0 &&
         info->cash_upgrade_item_id != expected_goods_no) ||
        (expected_item_id > 0 && cost_item_id != expected_item_id)) {
        return false;
    }

    int mapped_target = 0;
    if (!account_cargo_upgrade::ResolveCashPurchase(
            info->cash_upgrade_item_id, cost_item_id, &mapped_target) ||
        mapped_target != info->capacity ||
        !account_cargo_upgrade::IsAdjacentCapacity(
            current_capacity, info->capacity)) {
        return false;
    }
    if (require_delivery_proof &&
        !account_cargo_upgrade::IsCompletedCashTokenDelivery(
            current_capacity, expected_goods_no, expected_item_id,
            delivered_count, total_before, total_after, 0)) {
        return false;
    }

    const CCeraShopGoods* const goods =
        data_manager->FindGoods(info->cash_upgrade_item_id);
    if (!goods || goods->GetItemIdx() != cost_item_id) return false;

    Inven_Item token;
    const int token_slot = user->getCurCharacInvenR()->GetInvenData(
        cost_item_id, token);
    const int live_total = user->getCurCharacInvenR()->get_item_count(
        static_cast<INVEN_TYPE>(1), cost_item_id);
    if (token_slot < 0 || token.item_id_ != cost_item_id ||
        token.get_add_info() < cost_item_count || live_total < cost_item_count ||
        (require_delivery_proof && live_total != total_after)) {
        return false;
    }

    // _processItem queues its ordinary inventory save before this call.  A
    // second accepted snapshot makes that ordering explicit even if the
    // generic save was gated.  MsgQueueMgr::DB_Q is FIFO, so the purchased
    // token post-image reaches DB before the capacity CAS/receipt request.
    if (user->SaveInventoryOnly() != 1) {
        LogManager::logFormat(1, "account_cargo_actions.cpp",
            "BeginSilentCashTokenUpgrade", __LINE__,
            "paid upgrade retained token because inventory snapshot was not queued account=%u charac=%u from=%d to=%d goods=%d item=%d",
            static_cast<unsigned int>(user->get_acc_id()),
            static_cast<unsigned int>(user->getCurCharacNo()),
            current_capacity, info->capacity,
            info->cash_upgrade_item_id, cost_item_id);
        return false;
    }

    const bool queued = DB_UpgradeAccountCargo::makeRequest(
        user->GetUID(), static_cast<unsigned int>(user->get_acc_id()),
        current_capacity, info->capacity,
        cost_item_id, cost_item_count, token.get_add_info(), token_slot,
        0, user->getCurCharacMoney(),
        static_cast<unsigned int>(user->getCurCharacNo()), true);
    LogManager::logFormat(1, "account_cargo_actions.cpp",
        "BeginSilentCashTokenUpgrade", __LINE__,
        "paid upgrade %s account=%u charac=%u from=%d to=%d goods=%d item=%d slot=%d stack=%d",
        queued ? "queued" : "retained token after DB queue refusal",
        static_cast<unsigned int>(user->get_acc_id()),
        static_cast<unsigned int>(user->getCurCharacNo()),
        current_capacity, info->capacity,
        info->cash_upgrade_item_id, cost_item_id,
        token_slot, token.get_add_info());
    return queued;
}

}  // namespace

namespace account_cargo_upgrade {

bool BeginCompletedCashPurchaseUpgrade(CUser* user,
                                       int goods_no,
                                       int item_id,
                                       int delivered_count,
                                       int total_before,
                                       int total_after) {
    return BeginSilentCashTokenUpgrade(user, goods_no, item_id, true,
                                       delivered_count, total_before,
                                       total_after);
}

bool BeginOwnedCashTokenRecovery(CUser* user) {
    return BeginSilentCashTokenUpgrade(user, -1, -1, false, 0, 0, 0);
}

}  // namespace account_cargo_upgrade

// IDA_EA: 0x828AD72
// IDA_NAME: _ZN13CAccountCargo18CreateAccountCargoEP5CUser
// DEMANGLED: CAccountCargo::CreateAccountCargo(CUser *)
int CAccountCargo::CreateAccountCargo(CUser* user) {
    if (user->IsExistAccountCargo()) {
        return user->SendCmdErrorPacket(ENUM_CMDPACKET_CREATE_ACCOUNT_CARGO,
                                        20);
    }

    AccountCargoScript* const script = AccountCargoAt(G_CDataManager());
    if (script->required_level > user->get_charac_level()) {
        return user->SendCmdErrorPacket(ENUM_CMDPACKET_CREATE_ACCOUNT_CARGO,
                                        14);
    }

    UpgradeInfo* const info = script->GetCreateInfo();
    if (!info) {
        return user->SendCmdErrorPacket(ENUM_CMDPACKET_CREATE_ACCOUNT_CARGO,
                                        19);
    }

    if (ARAD::Singleton<ServiceRestrictManager>::Get()->isRestricted(
            user, RestrictCategory::AuthMobile, 24)) {
        return user->SendCmdErrorPacket(ENUM_CMDPACKET_CREATE_ACCOUNT_CARGO,
                                        209);
    }

    const int protection_error = GlobalData::s_pSecuProtectionField->Check(
        user, static_cast<SECURITY_PROTCTION>(4));
    if (protection_error) {
        return user->SendCmdErrorPacket(
            ENUM_CMDPACKET_CREATE_ACCOUNT_CARGO,
            static_cast<unsigned char>(protection_error));
    }

    Inven_Item required_item;
    int item_slot = -1;
    if (info->required_item_count) {
        item_slot = user->getCurCharacInvenR()->GetInvenData(
            info->required_item_id, required_item);
        if (item_slot == -1 ||
            info->required_item_count > required_item.get_add_info()) {
            return user->SendCmdErrorPacket(
                ENUM_CMDPACKET_CREATE_ACCOUNT_CARGO, 22);
        }
    }

    if (info->required_gold > 0 &&
        info->required_gold > user->getCurCharacMoney()) {
        return user->SendCmdErrorPacket(ENUM_CMDPACKET_CREATE_ACCOUNT_CARGO,
                                        22);
    }

    if (info->required_item_count &&
        user->getCurCharacInvenW()->delete_item(
            static_cast<INVEN_TYPE>(1), item_slot, info->required_item_count,
            static_cast<eItemDelReason>(36), true) != 1) {
        return user->SendCmdErrorPacket(ENUM_CMDPACKET_CREATE_ACCOUNT_CARGO,
                                        22);
    }

    if (info->required_gold > 0 &&
        user->getCurCharacInvenW()->use_money(
            info->required_gold, static_cast<eMoneySubReason>(41), true) !=
            1) {
        return user->SendCmdErrorPacket(ENUM_CMDPACKET_CREATE_ACCOUNT_CARGO,
                                        22);
    }

    SendNotifyRecipe(user, item_slot, info->required_item_count != 0);
    DB_CreateAccountCargo::makeRequest(
        user->GetUID(), static_cast<unsigned int>(user->get_acc_id()),
        static_cast<unsigned int>(info->capacity));
    return 0;
}

// IDA_EA: 0x828B0B2
// IDA_NAME: _ZN13CAccountCargo19UpgradeAccountCargoEP5CUser
// DEMANGLED: CAccountCargo::UpgradeAccountCargo(CUser *)
int CAccountCargo::UpgradeAccountCargo(CUser* user) {
    if (!user->IsExistAccountCargo()) {
        // Target CMD306 deliberately reports the preceding CMD305 id when the
        // account cargo is absent (the 0828 relation was CMD303 -> CMD302).
        return user->SendCmdErrorPacket(ENUM_CMDPACKET_CREATE_ACCOUNT_CARGO,
                                        21);
    }

    CAccountCargo* const account_cargo =
        static_cast<CAccountCargo*>(user->GetAccountCargo());
    AccountCargoScript* const script = AccountCargoAt(G_CDataManager());
    UpgradeInfo* const info =
        script->GetNextUpgradeInfo(account_cargo->GetCapacity());
    if (!info) {
        return user->SendCmdErrorPacket(ENUM_CMDPACKET_UPGRADE_ACCOUNT_CARGO,
                                        19);
    }

    if (ARAD::Singleton<ServiceRestrictManager>::Get()->isRestricted(
            user, RestrictCategory::AuthMobile, 25)) {
        return user->SendCmdErrorPacket(ENUM_CMDPACKET_UPGRADE_ACCOUNT_CARGO,
                                        209);
    }

    const int protection_error = GlobalData::s_pSecuProtectionField->Check(
        user, static_cast<SECURITY_PROTCTION>(5));
    if (protection_error) {
        return user->SendCmdErrorPacket(
            ENUM_CMDPACKET_UPGRADE_ACCOUNT_CARGO,
            static_cast<unsigned char>(protection_error));
    }

    account_cargo_upgrade::Cost source_cost = {
        info->required_item_id, info->required_item_count,
        info->required_gold, info->cash_upgrade_item_id};
    int cost_item_id = -1;
    int cost_item_count = 0;
    int cost_gold = 0;
    if (!account_cargo_upgrade::NormalizeCost(
            info->capacity, source_cost, &cost_item_id,
            &cost_item_count, &cost_gold)) {
        return user->SendCmdErrorPacket(ENUM_CMDPACKET_UPGRADE_ACCOUNT_CARGO,
                                        19);
    }
    if (info->cash_upgrade_item_id != account_cargo_upgrade::kNoItem) {
        const CCeraShopGoods* const goods =
            G_CDataManager()->FindGoods(info->cash_upgrade_item_id);
        if (!goods || goods->GetItemIdx() != cost_item_id) {
            return user->SendCmdErrorPacket(
                ENUM_CMDPACKET_UPGRADE_ACCOUNT_CARGO, 19);
        }
    }

    Inven_Item required_item;
    int cost_item_slot = -1;
    if (cost_item_count) {
        cost_item_slot = user->getCurCharacInvenR()->GetInvenData(
            cost_item_id, required_item);
        if (cost_item_slot == -1 || cost_item_count > required_item.get_add_info()) {
            return user->SendCmdErrorPacket(
                ENUM_CMDPACKET_UPGRADE_ACCOUNT_CARGO, 22);
        }
    }

    if (cost_gold > 0 && cost_gold > user->getCurCharacMoney()) {
        return user->SendCmdErrorPacket(ENUM_CMDPACKET_UPGRADE_ACCOUNT_CARGO,
                                        22);
    }

    // Billing already charged Cera and delivered the tier-specific token.
    // Leave every cost untouched until the account-cargo DB CAS succeeds.
    DB_UpgradeAccountCargo::makeRequest(
        user->GetUID(), static_cast<unsigned int>(user->get_acc_id()),
        account_cargo->GetCapacity(), info->capacity,
        cost_item_id, cost_item_count,
        cost_item_count ? required_item.get_add_info() : 0,
        cost_item_slot,
        cost_gold, user->getCurCharacMoney(),
        static_cast<unsigned int>(user->getCurCharacNo()));
    return 0;
}
// IDA_EA: 0x828B3D0
// IDA_NAME: _ZN13CAccountCargo16SendNotifyRecipeEP5CUserib
// DEMANGLED: CAccountCargo::SendNotifyRecipe(CUser *,int,bool)
void CAccountCargo::SendNotifyRecipe(CUser* user,
                                     int item_slot,
                                     bool deleted_required_item) {
    PacketGuard packet;
    packet.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                      ENUM_NOTIPACKET_UPDATE_ITEM_LIST);
    packet.put_byte(0);
    if (deleted_required_item) {
        packet.put_short(2);
        if (!user->getCurCharacInvenR()->MakeItemPacket(
                static_cast<INVEN_TYPE>(1), item_slot, packet)) {
            return;
        }
    } else {
        packet.put_short(1);
    }
    if (!user->getCurCharacInvenR()->MakeItemPacket(
            static_cast<INVEN_TYPE>(1), 0, packet) ||
        packet.finalize(true) == 0 || !packet.is_finallized() ||
        packet.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return;
    }
    user->Send(packet);
}

// IDA_EA: 0x828A12A
// IDA_NAME: _ZN13CAccountCargo12DepositMoneyEj
// DEMANGLED: CAccountCargo::DepositMoney(unsigned int)
int CAccountCargo::DepositMoney(unsigned int money) {
    CUser* const user = user_;
    if (ARAD::Singleton<ServiceRestrictManager>::Get()->isRestricted(
            user, RestrictCategory::AuthMobile, 26)) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_DEPOSIT_MONEY, 209);
        return 0;
    }

    const int protection_error = GlobalData::s_pSecuProtectionField->Check(
        user, static_cast<SECURITY_PROTCTION>(2));
    if (protection_error) {
        user->SendCmdErrorPacket(
            ENUM_CMDPACKET_DEPOSIT_MONEY,
            static_cast<unsigned char>(protection_error));
        return 0;
    }

    if (static_cast<int>(money) > user->getCurCharacMoney() ||
        static_cast<int>(money) < 0) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_DEPOSIT_MONEY, 10);
        return 0;
    }

    if (!CheckMoneyLimit(money)) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_DEPOSIT_MONEY, 95);
        return 0;
    }

    if (user->getCurCharacInvenW()->use_money(
            static_cast<int>(money), static_cast<eMoneySubReason>(40), true) !=
        1) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_DEPOSIT_MONEY, 10);
        return 0;
    }

    AddMoney(money);
    SendNotifyMoney(ENUM_CMDPACKET_DEPOSIT_MONEY);
    persistence_state_ |= 1u;
    return 1;
}

// IDA_EA: 0x828A2F6
// IDA_NAME: _ZN13CAccountCargo13WithdrawMoneyEj
// DEMANGLED: CAccountCargo::WithdrawMoney(unsigned int)
int CAccountCargo::WithdrawMoney(unsigned int money) {
    CUser* const user = user_;
    if (ARAD::Singleton<ServiceRestrictManager>::Get()->isRestricted(
            user, RestrictCategory::AuthMobile, 26)) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_WITHDRAW_MONEY, 209);
        return 0;
    }

    const int protection_error = GlobalData::s_pSecuProtectionField->Check(
        user, static_cast<SECURITY_PROTCTION>(3));
    if (protection_error) {
        user->SendCmdErrorPacket(
            ENUM_CMDPACKET_WITHDRAW_MONEY,
            static_cast<unsigned char>(protection_error));
        return 0;
    }

    if (money_ < money || static_cast<int>(money) < 0) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_WITHDRAW_MONEY, 10);
        return 0;
    }

    if (!user->CheckMoney(static_cast<int>(money))) {
        // Target CMD308 reports character-money capacity failure against the
        // preceding CMD307 id (the 0828 relation was CMD305 -> CMD304).
        user->SendCmdErrorPacket(ENUM_CMDPACKET_DEPOSIT_MONEY, 94);
        return 0;
    }

    SubMoney(money);
    if (!user->getCurCharacInvenW()->gain_money(
            static_cast<int>(money), static_cast<eMoneyAddReason>(27), true,
            0)) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_WITHDRAW_MONEY, 10);
        return 0;
    }

    SendNotifyMoney(ENUM_CMDPACKET_WITHDRAW_MONEY);
    persistence_state_ |= 1u;
    return 1;
}

// IDA_EA: 0x828A4CA
// IDA_NAME: _ZN13CAccountCargo15CheckMoneyLimitEj
// DEMANGLED: CAccountCargo::CheckMoneyLimit(unsigned int)
bool CAccountCargo::CheckMoneyLimit(unsigned int money) {
    UpgradeInfo* const info = AccountCargoAt(G_CDataManager())
                                  ->GetCurrUpgradeInfo(
                                      static_cast<int>(capacity_));
    return info && static_cast<uint32_t>(info->money_limit) >= money + money_;
}

// IDA_EA: 0x828A7DC
// IDA_NAME: _ZN13CAccountCargo15SendNotifyMoneyE14ENUM_CMDPACKET
// DEMANGLED: CAccountCargo::SendNotifyMoney(ENUM_CMDPACKET)
void CAccountCargo::SendNotifyMoney(ENUM_CMDPACKET command) {
    PacketGuard packet;
    packet.put_header(1, command);
    packet.put_byte(1);
    packet.put_int(static_cast<int>(money_));
    packet.finalize(true);
    user_->Send(packet);
}
