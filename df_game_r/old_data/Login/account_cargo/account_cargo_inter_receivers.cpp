#include "old_data/Login/account_cargo/account_cargo_inter_receivers.h"

#include <stddef.h>
#include <stdint.h>

#include "common/manager/global_tools.h"
#include "common/config.h"
#include "infra/log/format/trace.h"
#include "old_data/db/inventory/account_cargo_payload.h"
#include "old_data/db/inventory/db_upgrade_account_cargo.h"
#include "old_data/Login/account_cargo/account_cargo_upgrade_policy.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/PacketEnum.h"

namespace {
bool ValidateUpgradeUser(CUser* user,
                         const SIG_UPGRADE_ACCOUNT_CARGO_RESULT& state,
                         CAccountCargo** cargo) {
    if (!user || user->get_state()<=(state.silent?1:2) ||
        !user->IsExistAccountCargo() ||
        static_cast<unsigned int>(user->get_acc_id())!=state.account_id ||
        static_cast<unsigned int>(user->getCurCharacNo())!=state.charac_no)
        return false;
    *cargo=static_cast<CAccountCargo*>(user->GetAccountCargo());
    return *cargo && (*cargo)->GetCapacity()==state.expected_capacity &&
        account_cargo_upgrade::IsAdjacentCapacity(
            state.expected_capacity,state.target_capacity);
}

bool CostState(CUser* user,const SIG_UPGRADE_ACCOUNT_CARGO_RESULT& state,
               bool apply,int* changed_slot) {
    if(state.cost_item_count>0 && state.cost_item_id>0 && state.cost_gold==0) {
        const int slot=state.cost_item_slot;
        if(slot<0 || slot>oldsrv::config::kMainInventoryLastSlot)return false;
        Inven_Item item=slot>=0
            ? user->getCurCharacInvenR()->GetInvenSlot(
                static_cast<INVEN_TYPE>(1),slot) : Inven_Item();
        if(slot>=0 && item.item_id_==state.cost_item_id &&
           item.get_add_info()==state.cost_item_before) {
            if(!apply)return true;
            if(user->getCurCharacInvenW()->delete_item(
                   static_cast<INVEN_TYPE>(1),slot,state.cost_item_count,
                   static_cast<eItemDelReason>(36),true)!=1)return false;
            if(changed_slot)*changed_slot=slot;
            CAccountCargo::SendNotifyRecipe(user,slot,true);
            return true;
        }
        // A marked receipt plus the exact persisted post-image proves that a
        // prior callback consumed this stack before losing its finalize ACK.
        if(state.phase==1u &&
           ((item.item_id_==0 && state.cost_item_before==state.cost_item_count) ||
            (slot>=0 && item.item_id_==state.cost_item_id &&
             item.get_add_info()==state.cost_item_before-state.cost_item_count)))
            return true;
        return false;
    }
    if(state.cost_item_count==0 && state.cost_item_id==-1 && state.cost_gold>0) {
        const int money=user->getCurCharacMoney();
        if(money==state.money_before) {
            return !apply || user->getCurCharacInvenW()->use_money(
                state.cost_gold,static_cast<eMoneySubReason>(41),true)==1;
        }
        return state.phase==1u && money==state.money_before-state.cost_gold;
    }
    return false;
}
}

// IDA_EA: 0x84E23A2
// IDA_NAME: _ZN24Inter_CreateAccountCargo12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_CreateAccountCargo::dispatch_sig(CUser *,char *,int)
int Inter_CreateAccountCargo::dispatch_sig(CUser* user,
                                           char* payload,
                                           int payload_size) {
    if (!user || !payload || payload_size !=
            static_cast<int>(sizeof(SIG_CREATE_ACCOUNT_CARGO_RESULT)) ||
        user->get_state() <= 2) {
        return 0;
    }

    const SIG_CREATE_ACCOUNT_CARGO_RESULT* const result =
        reinterpret_cast<const SIG_CREATE_ACCOUNT_CARGO_RESULT*>(payload);
    if (result->result) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_CREATE_ACCOUNT_CARGO,
                                 result->result);
    } else {
        user->SetAccountCargoDBData(0, 0, result->capacity);
        user->SendCmdOkPacket(ENUM_CMDPACKET_CREATE_ACCOUNT_CARGO);
    }
    return 0;
}

// IDA_EA: 0x84EE82C
// IDA_NAME: _ZN24Inter_CreateAccountCargoC2Ev
// DEMANGLED: Inter_CreateAccountCargo::Inter_CreateAccountCargo(void)
Inter_CreateAccountCargo::Inter_CreateAccountCargo() {}

// IDA_EA: 0x84F6D80
// IDA_NAME: _ZN24Inter_CreateAccountCargoD2Ev
// DEMANGLED: Inter_CreateAccountCargo::~Inter_CreateAccountCargo()
// IDA_EA: 0x84F6DB0
// IDA_NAME: _ZN24Inter_CreateAccountCargoD0Ev
// DEMANGLED: Inter_CreateAccountCargo::~Inter_CreateAccountCargo()
Inter_CreateAccountCargo::~Inter_CreateAccountCargo() {}

// IDA_EA: 0x84E243A
// IDA_NAME: _ZN25Inter_UpgradeAccountCargo12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_UpgradeAccountCargo::dispatch_sig(CUser *,char *,int)
int Inter_UpgradeAccountCargo::dispatch_sig(CUser* user,
                                            char* payload,
                                            int payload_size) {
    if (!user || payload_size !=
                     static_cast<int>(sizeof(SIG_UPGRADE_ACCOUNT_CARGO_RESULT))) {
        return 0;
    }

    const SIG_UPGRADE_ACCOUNT_CARGO_RESULT* const result =
        reinterpret_cast<const SIG_UPGRADE_ACCOUNT_CARGO_RESULT*>(payload);
    CAccountCargo* account_cargo=0;
    const bool live=ValidateUpgradeUser(user,*result,&account_cargo);
    if(result->mode==3u) {
        if(live)account_cargo->SetCapacity(result->expected_capacity);
        if(live && !result->silent)
            user->SendCmdErrorPacket(ENUM_CMDPACKET_UPGRADE_ACCOUNT_CARGO,
                                     result->result?result->result:22);
        if(result->result)
            LogManager::logFormat(1,"account_cargo_inter_receivers.cpp",
                "Inter_UpgradeAccountCargo::dispatch_sig",__LINE__,
                "durable rollback failed account=%u from=%d to=%d result=%u",
                result->account_id,result->expected_capacity,
                result->target_capacity,result->result);
        return 0;
    }
    if(result->result && result->mode==1u) {
        // A failed phase-0 -> phase-1 mark has not consumed the token/gold.
        // Revert the already committed capacity CAS with the same receipt.
        if(user) {
            DB_UpgradeAccountCargo::makeTransitionRequest(
                user->GetUID(),*result,3,result->silent!=0);
        }
        return 0;
    }
    if (result->result) {
        if (!result->silent && user->get_state() > 2)
            user->SendCmdErrorPacket(ENUM_CMDPACKET_UPGRADE_ACCOUNT_CARGO,
                                     result->result);
        if (result->silent)
            LogManager::logFormat(1,"account_cargo_inter_receivers.cpp",
                "Inter_UpgradeAccountCargo::dispatch_sig",__LINE__,
                "silent paid upgrade DB step failed account=%u from=%d to=%d mode=%u result=%u",
                result->account_id,result->expected_capacity,
                result->target_capacity,result->mode,result->result);
        return 0;
    }

    if(result->mode==0u) {
        if(!live || !CostState(user,*result,false,0)) {
            DB_UpgradeAccountCargo::makeTransitionRequest(
                user?user->GetUID():0,*result,3,true);
        } else {
            DB_UpgradeAccountCargo::makeTransitionRequest(
                user->GetUID(),*result,1,result->silent!=0);
        }
        return 0;
    }
    if(result->mode==1u) {
        if(!live || !CostState(user,*result,true,0)) {
            if(live && !result->silent)
                user->SendCmdErrorPacket(ENUM_CMDPACKET_UPGRADE_ACCOUNT_CARGO,22);
            return 0; // phase1 is retained for deterministic login recovery.
        }
        // Persist the exact debit before asking the DB owner to remove the
        // phase-1 receipt.  Mode 2 independently reads the stored post-image,
        // so a failed/late inventory save cannot turn this into a free tier.
        if(user->SaveInventoryOnly()!=1) {
            if(!result->silent)
                user->SendCmdErrorPacket(ENUM_CMDPACKET_UPGRADE_ACCOUNT_CARGO,22);
            return 0;
        }
        DB_UpgradeAccountCargo::makeTransitionRequest(
            user->GetUID(),*result,2,result->silent!=0);
        return 0;
    }
    if(result->mode==2u && live) {
        account_cargo->SetCapacity(result->target_capacity);
        if(result->silent && user->get_state()>2) {
            // A cash purchase is terminal at CMD64, so the client never sends
            // CMD306 itself.  NOTI13/item-space 12 updates the protected
            // account-cargo capacity but does not rebuild an already-open
            // account-cargo window; its cached slot count therefore keeps
            // drawing locks over slots that the authoritative capacity has
            // already opened.  Reuse the native CMD306 success handler to
            // advance and rebuild the window, then publish the authoritative
            // item list.  The order is mandatory: sending NOTI13 first would
            // set the target capacity and the later CMD306 handler would
            // advance the client by one additional tier.
            if(user->SendCmdOkPacket(
                    ENUM_CMDPACKET_UPGRADE_ACCOUNT_CARGO)) {
                account_cargo->SendItemList();
            }
        } else {
            user->SendCmdOkPacket(ENUM_CMDPACKET_UPGRADE_ACCOUNT_CARGO);
        }
    }
    return 0;
}

// IDA_EA: 0x84EE848
// IDA_NAME: _ZN25Inter_UpgradeAccountCargoC2Ev
// DEMANGLED: Inter_UpgradeAccountCargo::Inter_UpgradeAccountCargo(void)
Inter_UpgradeAccountCargo::Inter_UpgradeAccountCargo() {}

// IDA_EA: 0x84F6D32
// IDA_NAME: _ZN25Inter_UpgradeAccountCargoD2Ev
// DEMANGLED: Inter_UpgradeAccountCargo::~Inter_UpgradeAccountCargo()
// IDA_EA: 0x84F6D62
// IDA_NAME: _ZN25Inter_UpgradeAccountCargoD0Ev
// DEMANGLED: Inter_UpgradeAccountCargo::~Inter_UpgradeAccountCargo()
Inter_UpgradeAccountCargo::~Inter_UpgradeAccountCargo() {}

// IDA_EA: 0x84E24EC
// IDA_NAME: _ZN22Inter_LoadAccountCargo12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_LoadAccountCargo::dispatch_sig(CUser *,char *,int)
int Inter_LoadAccountCargo::dispatch_sig(CUser* user,
                                         char* payload,
                                         int payload_size) {
    if(!user || !payload || payload_size !=
           static_cast<int>(sizeof(SIG_ACCOUNT_CARGO_DATA)))return 0;
    SIG_ACCOUNT_CARGO_DATA* const result =
        reinterpret_cast<SIG_ACCOUNT_CARGO_DATA*>(payload);
    if (user->get_state() <= 1) {
        return 0;
    }

    if (user->IsExistAccountCargo()) {
        const char* const account_id_text =
            NumberToString(static_cast<unsigned int>(user->get_acc_id()), 0);
        const char* const account_name = user->get_acc_name();
        cMyTrace trace(
            "virtual int Inter_LoadAccountCargo::dispatch_sig(CUser*, char*, int)",
            20969,
            5);
        trace("AccountCargo duplicated!(%s(%s))",
              account_name,
              account_id_text);
    } else {
        user->SetAccountCargoDBData(result->items, result->money,
                                    result->capacity);
        const ACCOUNT_CARGO_UPGRADE_RECEIPT& receipt=result->upgrade_receipt;
        if(receipt.present && receipt.account_id==
               static_cast<unsigned int>(user->get_acc_id()) &&
           account_cargo_upgrade::IsAdjacentCapacity(
               receipt.expected_capacity,receipt.target_capacity)) {
            CAccountCargo* cargo=static_cast<CAccountCargo*>(user->GetAccountCargo());
            if(cargo)cargo->SetCapacity(receipt.expected_capacity);
        }
        if(receipt.present && receipt.account_id==
               static_cast<unsigned int>(user->get_acc_id()) &&
           receipt.phase<=1u && account_cargo_upgrade::IsAdjacentCapacity(
               receipt.expected_capacity,receipt.target_capacity) &&
           (receipt.phase==0u || receipt.charac_no==
               static_cast<unsigned int>(user->getCurCharacNo()))) {
            SIG_UPGRADE_ACCOUNT_CARGO_RESULT state={};
            state.silent=1;state.phase=receipt.phase;
            state.account_id=receipt.account_id;state.charac_no=receipt.charac_no;
            state.expected_capacity=receipt.expected_capacity;
            state.target_capacity=receipt.target_capacity;
            state.cost_item_id=receipt.cost_item_id;
            state.cost_item_count=receipt.cost_item_count;
            state.cost_item_before=receipt.cost_item_before;
            state.cost_item_slot=receipt.cost_item_slot;
            state.cost_gold=receipt.cost_gold;state.money_before=receipt.money_before;
            DB_UpgradeAccountCargo::makeTransitionRequest(
                user->GetUID(),state,receipt.phase==0u?3u:1u,true);
        }
    }
    return 0;
}

// IDA_EA: 0x84EE864
// IDA_NAME: _ZN22Inter_LoadAccountCargoC2Ev
// DEMANGLED: Inter_LoadAccountCargo::Inter_LoadAccountCargo(void)
Inter_LoadAccountCargo::Inter_LoadAccountCargo() {}

// IDA_EA: 0x84F6CE4
// IDA_NAME: _ZN22Inter_LoadAccountCargoD2Ev
// DEMANGLED: Inter_LoadAccountCargo::~Inter_LoadAccountCargo()
// IDA_EA: 0x84F6D14
// IDA_NAME: _ZN22Inter_LoadAccountCargoD0Ev
// DEMANGLED: Inter_LoadAccountCargo::~Inter_LoadAccountCargo()
Inter_LoadAccountCargo::~Inter_LoadAccountCargo() {}
