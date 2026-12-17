#include "old_game/progression/career/expert_job_disjointer.h"
#include "infra/network/packet/PacketEnum.h"

#include "old_game/progression/career/disjoint_abi.h"
#include "old_game/progression/career/disjoint_machine_protocol.h"
#include "old_game/progression/career/expert_job_store_protocol.h"
#include "common/manager/find_price_abi.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "old_game/economy/inventory/item.h"
#include "common/manager/server_utility.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/mail/mail_trade_runtime.h"
#include "old_game/progression/career/character_expert_job.h"
#include "old_game/player/core/lottery_transaction_effect_journal.h"
#include "old_game/progression/quest/quest_skill_expert_job.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/packet_guard.h"

#include <cstring>
#include <limits>

namespace {

bool SelectDisjointAdditional(const std::vector<stItemSelectRate>& entries,
                              int random_value,
                              int item_grade,
                              stItemSelectRate& selected) {
    selected.item_index = -1;
    for (std::vector<stItemSelectRate>::const_iterator it = entries.begin();
         it != entries.end();
         ++it) {
        if (it->min_grade > item_grade || it->max_grade < item_grade) {
            continue;
        }
        if (it->select_rate >= random_value) {
            selected = *it;
            return true;
        }
        random_value -= it->select_rate;
    }
    return false;
}

}  // namespace

namespace expert_job {

// IDA_EA: 0x85D1E0A
// IDA_NAME: _ZN10expert_job11CDisjointer9GetScriptEv
// DEMANGLED: expert_job::CDisjointer::GetScript(void)
STExpertJobScript* CDisjointer::GetScript() {
    static STExpertJobScript* script = 0;
    if (!script) {
        script = G_CDataManager()->GetExpertJobScript(3);
    }
    return script;
}

// IDA_EA: 0x85D1E3A
// IDA_NAME: _ZN10expert_job11CDisjointer12GetEtcScriptEv
// DEMANGLED: expert_job::CDisjointer::GetEtcScript(void)
STExpertJobEtcScript* CDisjointer::GetEtcScript() {
    static STExpertJobEtcScript* script = 0;
    if (!script) {
        script = G_CDataManager()->GetExpertJobEtcScript();
    }
    return script;
}

// IDA_EA: 0x85D35CE
// IDA_NAME: _ZN10expert_job11CDisjointer23OnRepairDisjointMachineEP5CUser
// DEMANGLED: expert_job::CDisjointer::OnRepairDisjointMachine(CUser *)
int CDisjointer::OnRepairDisjointMachine(CUser* user) {
    return OnRepairDisjointMachine(user, false);
}

int CDisjointer::OnRepairDisjointMachine(CUser* user, bool unified_store) {
    if (!user) return 19;
    CCharacExpertJob* const expert_job =
        static_cast<CCharacExpertJob*>(user->GetCharacExpandData(
            static_cast<ENUM_CHARAC_EXPAND_TYPE>(0)));
    STExpertJobScript* const script = GetScript();
    CInventory* const inventory = user->getCurCharacInvenW();
    if (!expert_job || !script || !inventory) return 19;
    const int endurance = expert_job->get_disjoint_machine_endurance();
    const int grade = expert_job->get_disjoint_machine_grade();

    int usable_money = script->GetDisjointMachineRepairCost(grade + 1,
                                                              endurance);
    if (usable_money < 0) return 22;
    int repaired_endurance = 0;
    if (user->getCurCharacMoney() >= usable_money) {
        const stEnduranceRepairCost* const full_repair =
            script->_GetEnduranceRepairCost(static_cast<unsigned int>(grade + 1));
        if (full_repair) {
            repaired_endurance = full_repair->max_endurance;
        }
    } else {
        repaired_endurance = endurance + script->GetDisjointMachineRepair(
                                           grade + 1,
                                           user->getCurCharacMoney(),
                                           usable_money);
    }

    if (repaired_endurance <= 0) {
        return 22;
    }

    const int money_before = user->getCurCharacMoney();
    const int remaining_money = money_before - usable_money;
    if (usable_money < 0 || remaining_money < 0) return 22;
    PacketGuard response;
    if (!response.get() || (unified_store
        ? (response.put_header(1, ENUM_CMDPACKET_REPAIR_EXPERT_JOB_STORE) != 1 ||
           response.put_byte(1) != 1 || !response.finalize(true))
        : !disjoint_protocol::BuildRepairDisjointMachineSuccess(
            response, remaining_money, repaired_endurance))) {
        return 19;
    }

    InventoryMemory snapshot_memory;
    InventoryMemory desired_memory;
    CInventory snapshot;
    CInventory desired;
    snapshot.SetInventoryMemory(&snapshot_memory);
    desired.SetInventoryMemory(&desired_memory);
    if (!snapshot.copy_transaction_state(*inventory) ||
        !desired.copy_transaction_state(snapshot) ||
        snapshot.get_money() != money_before) {
        return 22;
    }
    desired.detach_transaction_observers();
    desired.set_money(static_cast<unsigned int>(remaining_money));
    lottery_transaction::InventoryEffectJournal effects;
    effects.RecordMoneySubtract(static_cast<unsigned int>(remaining_money),
                                static_cast<unsigned int>(usable_money),
                                static_cast<unsigned int>(usable_money),
                                0x20);
    if (!effects.Prepare(*user) ||
        !inventory->commit_transaction_state(snapshot, desired)) {
        return 22;
    }
    expert_job->set_disjoint_machine_endurance(repaired_endurance);
    effects.Publish(*user);
    user->Send(response);
    if (unified_store) expert_job->SendExpertJobInfo(user);
    return 0;
}

// IDA_EA: 0x85D37E8
// IDA_NAME: _ZN10expert_job11CDisjointer24OnUpgradeDisjointMachineEP5CUser
// DEMANGLED: expert_job::CDisjointer::OnUpgradeDisjointMachine(CUser *)
int CDisjointer::OnUpgradeDisjointMachine(CUser* user) {
    if (!user) return 19;
    CCharacExpertJob* const expert_job =
        static_cast<CCharacExpertJob*>(user->GetCharacExpandData(
            static_cast<ENUM_CHARAC_EXPAND_TYPE>(0)));
    STExpertJobScript* const script = GetScript();
    STExpertJobEtcScript* const etc_script = GetEtcScript();
    CInventory* const inventory = user->getCurCharacInvenW();
    if (!expert_job || !script || !etc_script || !inventory) return 19;
    int grade = expert_job->get_disjoint_machine_grade();
    if (grade + 1 >= script->GetDisjointMachineMaxGrade()) {
        return 19;
    }

    const int expert_job_level = user->GetCurExpertJobLevel(
        user->GetCurCharacExpertJobExp());
    if (grade + 1 >= expert_job_level) {
        return 19;
    }

    const unsigned char next_grade = static_cast<unsigned char>(grade + 2);
    std::map<unsigned char, short>::const_iterator level_limit =
        etc_script->expert_job_limit_levels.find(next_grade);
    if (level_limit == etc_script->expert_job_limit_levels.end()) {
        return 19;
    }
    if (level_limit->second > user->get_charac_level()) {
        return 14;
    }

    ++grade;
    const int upgrade_cost =
        script->GetUpgradeCost(static_cast<unsigned int>(grade));
    if (upgrade_cost <= 0 || user->getCurCharacMoney() < upgrade_cost) {
        return 22;
    }

    const stEnduranceRepairCost* const full_repair =
        script->_GetEnduranceRepairCost(static_cast<unsigned int>(grade + 1));
    const int upgraded_endurance =
        full_repair ? full_repair->max_endurance
                    : expert_job->get_disjoint_machine_endurance();
    const int money_before = user->getCurCharacMoney();
    const int remaining_money = money_before - upgrade_cost;
    PacketGuard response;
    if (!response.get() ||
        !disjoint_protocol::BuildUpgradeDisjointMachineSuccess(
            response, remaining_money, grade + 1, upgraded_endurance)) {
        return 19;
    }

    InventoryMemory snapshot_memory;
    InventoryMemory desired_memory;
    CInventory snapshot;
    CInventory desired;
    snapshot.SetInventoryMemory(&snapshot_memory);
    desired.SetInventoryMemory(&desired_memory);
    if (!snapshot.copy_transaction_state(*inventory) ||
        !desired.copy_transaction_state(snapshot) ||
        snapshot.get_money() != money_before) {
        return 22;
    }
    desired.detach_transaction_observers();
    desired.set_money(static_cast<unsigned int>(remaining_money));
    lottery_transaction::InventoryEffectJournal effects;
    effects.RecordMoneySubtract(static_cast<unsigned int>(remaining_money),
                                static_cast<unsigned int>(upgrade_cost),
                                static_cast<unsigned int>(upgrade_cost),
                                0x20);
    if (!effects.Prepare(*user) ||
        !inventory->commit_transaction_state(snapshot, desired)) {
        return 22;
    }
    expert_job->set_disjoint_machine_grade(grade);
    expert_job->set_disjoint_machine_endurance(upgraded_endurance);
    effects.Publish(*user);
    user->Send(response);
    return 0;
}

// IDA_EA: 0x85D1F0A
// IDA_NAME: _ZN10expert_job11CDisjointer26get_disjoint_machine_gradeEv
// DEMANGLED: expert_job::CDisjointer::get_disjoint_machine_grade(void)
int CDisjointer::get_disjoint_machine_grade() {
    return static_cast<char>(machine_.get_grade());
}

// IDA_EA: 0x85D3E50
// IDA_NAME: _ZNK10expert_job11CDisjointer17get_disjoint_costEv
// DEMANGLED: expert_job::CDisjointer::get_disjoint_cost(void)const
int CDisjointer::get_disjoint_cost() const {
    return machine_.get_cost();
}

// IDA_EA: 0x85D2D08
// IDA_NAME: _ZN10expert_job11CDisjointer21OnCreateDisjointStoreEP5CUserPKciii
// DEMANGLED: expert_job::CDisjointer::OnCreateDisjointStore(CUser *,char const *,int,int,int)
int CDisjointer::OnCreateDisjointStore(CUser* user,
                                       const char* title,
                                       int cost,
                                       int pos_x,
                                       int pos_y) {
    return OnCreateDisjointStore(user, title, cost, pos_x, pos_y, false);
}

int CDisjointer::OnCreateDisjointStore(CUser* user, const char* title,
                                       int cost, int pos_x, int pos_y,
                                       bool unified_store) {
    STExpertJobScript* const script = GetScript();
    if (!user || !title || !script || cost < 0 ||
        static_cast<int>(script->max_disjoint_machine_cost) < cost) {
        return 10;
    }

    size_t title_length = std::strlen(title);
    if (title_length > static_cast<size_t>(
                           disjoint_protocol::kMaximumDisjointStoreTitleBytes)) {
        return 10;
    }

    private_store::CPrivateStoreMgr* const private_store_manager =
        private_store::GetInstancePrivateStoreMgr();
    if (!private_store_manager || private_store_manager->IsBusyPrivateStore(user)) {
        return 190;
    }
    if (user->getCurCharacVill() == 7) {
        return 190;
    }

    GameWorld* const world = G_GameWorld();
    if (!world || !GlobalData::s_villageObjectMgr) return 20;
    const int village = user->getCurCharacVill();
    const int area = user->get_area(false);
    if (!world->is_available_point(village, area, pos_x, pos_y)) {
        return 190;
    }
    const int zone_error = world->check_restrictive_commercial_transaction_zone(
        village, area, pos_x, pos_y);
    if (zone_error) {
        return zone_error;
    }

    CCharacExpertJob* const expert_job =
        static_cast<CCharacExpertJob*>(user->GetCharacExpandData(
            static_cast<ENUM_CHARAC_EXPAND_TYPE>(0)));
    if (!expert_job || expert_job->get_disjoint_machine_endurance() <= 0) {
        return 22;
    }

    // CN12's "title" is one byte of machine grade, not user-entered text.
    // Never let a request advertise a different grade from the owner state.
    char native_title[2] = {0, 0};
    if (unified_store) {
        const int grade = expert_job->get_disjoint_machine_grade() + 1;
        if (grade < 1 || grade > 11) return 19;
        native_title[0] = static_cast<char>(grade);
        title = native_title;
        title_length = 1;
    }

    CDisjointMachine machine;
    try {
        const CDisjointMachine candidate(
            user,
            title,
            cost,
            static_cast<char>(expert_job->get_disjoint_machine_grade()),
            pos_x,
            pos_y);
        machine = candidate;
    } catch (...) {
        return 20;
    }
    PacketGuard notification;
    PacketGuard response;
    bool packets_ready = notification.get() && response.get();
    if (packets_ready && unified_store) {
        CreateExpertJobStoreNotification body;
        body.store_type = 0;
        body.store_unique_id = static_cast<uint16_t>(user->get_unique_id());
        body.title_cp936.assign(title, title_length);
        body.flag_a = static_cast<uint8_t>(village);
        body.flag_b = static_cast<uint8_t>(area);
        body.value_a = static_cast<uint16_t>(pos_x);
        body.value_b = static_cast<uint16_t>(pos_y);
        body.value_c = cost;
        body.state = 0; // Player-operated store; client state 2 uses an NPC actor.
        packets_ready = BuildCreateExpertJobStoreNotification(notification, body) &&
            response.put_header(1, ENUM_CMDPACKET_CREATE_EXPERT_JOB_STORE) == 1 &&
            response.put_byte(1) == 1 && response.finalize(true);
    } else if (packets_ready) {
        packets_ready = disjoint_protocol::BuildCreateDisjointStoreNotification(
            notification,
            static_cast<uint16_t>(user->get_unique_id()),
            title,
            title_length,
            static_cast<uint8_t>(village),
            static_cast<uint8_t>(area),
            static_cast<uint16_t>(pos_x),
            static_cast<uint16_t>(pos_y),
            cost) &&
            disjoint_protocol::BuildCreateDisjointStoreSuccess(response);
    }
    if (!packets_ready) {
        return 20;
    }

    try {
        machine_ = machine;
    } catch (...) {
        return 20;
    }

    const village_object::Zone zone(
        static_cast<uint8_t>(user->getCurCharacVill()),
        static_cast<uint8_t>(user->get_area(false)));
    if (GlobalData::s_villageObjectMgr->register_object(zone, &machine_) != 1) {
        machine_.reset();
        return 20;
    }
    machine_.set_registered_zone(zone);

    user->set_position(static_cast<uint16_t>(pos_x),
                       static_cast<uint16_t>(pos_y),
                       0);
    world->send_to_area(village, area, notification);
    user->Send(response);
    return 0;
}

// IDA_EA: 0x85D309A
// IDA_NAME: _ZN10expert_job11CDisjointer20OnEnterDisjointStoreEP5CUser
// DEMANGLED: expert_job::CDisjointer::OnEnterDisjointStore(CUser *)
int CDisjointer::OnEnterDisjointStore(CUser* user) {
    return OnEnterDisjointStore(user, false);
}

int CDisjointer::OnEnterDisjointStore(CUser* user, bool unified_store) {
    CUser* const owner = machine_.get_user();
    if (!user || !owner) return 19;
    CCharacExpertJob* const owner_expert_job =
        static_cast<CCharacExpertJob*>(owner->GetCharacExpandData(
            static_cast<ENUM_CHARAC_EXPAND_TYPE>(0)));
    if (!owner_expert_job || owner_expert_job->get_disjoint_machine_endurance() <= 0)
        return 19;

    if (unified_store) {
        EnterExpertJobStoreResultBody result = {};
        result.mode = 0;
        result.state = static_cast<uint8_t>(get_disjoint_machine_grade() + 1);
        result.value = get_disjoint_cost();
        result.timestamp = owner_expert_job->get_disjoint_machine_endurance();
        PacketGuard response;
        if (!response.get() ||
            response.put_header(1, ENUM_CMDPACKET_ENTER_EXPERT_JOB_STORE) != 1 ||
            response.put_byte(1) != 1 ||
            !AppendEnterExpertJobStoreResultBody(response, result) ||
            !response.finalize(true)) return 19;
        user->Send(response);
        return 0;
    }

    PacketGuard response;
    if (!response.get() ||
        !disjoint_protocol::BuildEnterDisjointStoreSuccess(
            response,
            static_cast<uint8_t>(get_disjoint_machine_grade() + 1),
            get_disjoint_cost(),
            owner_expert_job->get_disjoint_machine_endurance())) {
        return 19;
    }
    user->Send(response);
    return 0;
}

// IDA_EA: 0x8234854
// IDA_NAME: _ZN10expert_job11CDisjointer6isMineEP5CUser
bool CDisjointer::isMine(CUser* user) const {
    return machine_.get_user() == user;
}

// IDA_EA: 0x82347EC
// IDA_NAME: _ZN10expert_job11CDisjointer19get_disjoint_resultEP5CItemP10Inven_ItemR14DisJointResultP5CUser
int CDisjointer::get_disjoint_result(CItem* item,
                                     Inven_Item* inventory_item,
                                     DisJointResult& result,
                                     CUser* requester) {
    return get_disjoint_result_(item,
                                inventory_item,
                                get_disjoint_machine_grade(),
                                result,
                                isMine(requester),
                                machine_.get_user());
}

// IDA_EA: 0x85D234A
// IDA_NAME: _ZN10expert_job11CDisjointer20get_disjoint_result_EP5CItemP10Inven_ItemiR14DisJointResultbP5CUser
int CDisjointer::get_disjoint_result_(CItem* item,
                                      Inven_Item* inventory_item,
                                      int machine_grade,
                                      DisJointResult& result,
                                      bool owner_request,
                                      CUser* owner) {
    if (!item) return 17;

    const bool unidentified = inventory_item &&
                              inventory_item->amplify_option_.isIdentified() != 1;
    STExpertJobScript* const script = GetScript();
    if (!script) return unidentified ? 211 : 17;

    const DisjointMachineGrade key(
        static_cast<uint8_t>(item->get_rarity()),
        static_cast<uint8_t>(machine_grade),
        unidentified ? 1u : 0u);
    const std::map<DisjointMachineGrade, stDisjointResult>::const_iterator found =
        script->disjoint_results.find(key);
    if (found == script->disjoint_results.end()) {
        return unidentified ? 211 : 17;
    }

    const stDisjointResult& rule = found->second;
    const int sell_price = static_cast<int>(
        static_cast<long double>(item->GetSellPrice()) * 1.1L);
    const bool special_price_type =
        item->vtable_ && item->vtable_->is_random_option &&
        item->vtable_->is_random_option(item) != 0;
    const int cube_creation_const = static_cast<int>(script->dword_1D4);
    if (cube_creation_const == 0) return 17;

    const int base_price = 1000 * getItemSellPrice(
        sell_price, 0, 0, special_price_type) / cube_creation_const;
    result.values[0] = static_cast<int>(
        static_cast<long double>(base_price) * rule.base_cost_rate / 1000.0L);
    if (result.values[0] <= 0) result.values[0] = 1;
    result.values[5] = rule.result_item_index;

    int big_win_rate = 100 * rule.big_win_rate;
    if (owner_request) {
        STExpertJobEtcScript* const etc = GetEtcScript();
        if (etc) {
            const std::map<unsigned char, unsigned char>::const_iterator bonus =
                etc->expert_job_unknown_flags.find(
                    static_cast<unsigned char>(machine_grade + 1));
            if (bonus != etc->expert_job_unknown_flags.end()) {
                big_win_rate += 100 * static_cast<int>(bonus->second);
            }
        }
        if (owner && owner->get_state() > 2 && owner->getCurCharacR()) {
            const int level = owner->GetCurExpertJobLevel(
                owner->GetCurCharacExpertJobExp());
            big_win_rate += static_cast<int>(
                owner->getCurCharacInvenR()->GetExpertJobSelfDisjointBigWinRate(
                    static_cast<ENUM_EXPERT_JOB_TYPE>(3), level) * 100.0f);
        }
    }

    stItemSelectRate selected;
    const std::vector<stItemSelectRate>& selected_rules =
        static_cast<int>(get_rand_int(10000)) >= big_win_rate
            ? rule.additional_items
            : rule.big_win_items;
    if (SelectDisjointAdditional(selected_rules,
                                 static_cast<int>(get_rand_int(10000)),
                                 item->get_grade(),
                                 selected)) {
        result.values[6] = selected.item_index;
        result.values[1] = static_cast<int>(
            static_cast<float>(item->get_grade()) / selected.grade_divisor);
        if (result.values[1] <= 0) result.values[1] = 1;
    }

    if (owner_request && item->get_rarity() > 1 &&
        static_cast<int>(get_rand_int(100)) <
            script->self_disjoin_material_info.item_index) {
        result.values[7] = script->self_disjoin_material_info.item_count;
        result.values[2] = script->self_disjoin_material_info.gold;
    }

    if (owner && owner->get_state() > 2 && owner->getCurCharacR()) {
        const int level = owner->GetCurExpertJobLevel(
            owner->GetCurCharacExpertJobExp());
        const float variation = owner->getCurCharacInvenR()
            ->GetExpertJobSelfDisjointResultVariation(
                static_cast<ENUM_EXPERT_JOB_TYPE>(3), level) / 100.0f;
        for (int index = 0; index <= 4; ++index) {
            result.values[index] += static_cast<int>(
                static_cast<float>(result.values[index]) * variation);
        }
    }
    return 0;
}

int CDisjointer::prepare_disjoint_completion(
    CUser* user,
    PacketGuard& requester_response,
    PacketGuard* owner_notification,
    DisjointCompletionPlan& plan) {
    CUser* const owner = machine_.get_user();
    STExpertJobScript* const script = GetScript();
    if (!owner || !user || !script) return 0;

    CCharacExpertJob* const owner_data = static_cast<CCharacExpertJob*>(
        owner->GetCharacExpandData(static_cast<ENUM_CHARAC_EXPAND_TYPE>(0)));
    if (!owner_data) return 0;

    const int endurance_min = static_cast<int>(script->dword_26C);
    const int endurance_max = static_cast<int>(script->dword_270);
    if (endurance_min < 0 || endurance_max < endurance_min) return 0;
    int endurance_loss = endurance_min + static_cast<int>(get_rand_int(
        endurance_max - endurance_min + 1));
    const int endurance = owner_data->get_disjoint_machine_endurance();
    if (endurance_loss > endurance) endurance_loss = endurance;
    const int remaining_endurance = endurance - endurance_loss;

    const int exp_min = static_cast<int>(script->dword_284);
    const int exp_max = static_cast<int>(script->dword_288);
    if (exp_min < 0 || exp_max < exp_min) return 0;
    const int expert_job_exp = exp_min + static_cast<int>(get_rand_int(
        exp_max - exp_min + 1));

    if (!user->getCurCharacInvenW() || !owner->getCurCharacInvenW()) return 0;
    const bool owner_request = user == owner;
    const int cost = owner_request ? 0 : get_disjoint_cost();
    if (cost < 0 || (!owner_request &&
                     (user->getCurCharacMoney() < cost ||
                      !owner->CheckMoney(cost)))) {
        return 0;
    }

    const int requester_money_before = user->getCurCharacMoney();
    const int owner_money_before = owner->getCurCharacMoney();
    const int64_t requester_money_after =
        static_cast<int64_t>(requester_money_before) - cost;
    const int64_t owner_money_after =
        static_cast<int64_t>(owner_money_before) + cost;
    if (requester_money_after < 0 ||
        requester_money_after > std::numeric_limits<int>::max() ||
        owner_money_after < 0 ||
        owner_money_after > std::numeric_limits<int>::max()) {
        return 0;
    }

    DisjointCompletionPlan candidate;
    candidate.requester = user;
    candidate.owner = owner;
    candidate.owner_state = owner_data;
    candidate.requester_money_before = requester_money_before;
    candidate.owner_money_before = owner_money_before;
    candidate.endurance_before = endurance;
    candidate.requester_money_after = static_cast<int>(requester_money_after);
    candidate.owner_money_after = static_cast<int>(owner_money_after);
    candidate.endurance_after = remaining_endurance;
    candidate.fee = cost;
    candidate.expert_job_exp = expert_job_exp;
    candidate.owner_request = owner_request;

    if (requester_response.put_int(candidate.requester_money_after) != 1 ||
        requester_response.put_int(candidate.endurance_after) != 1 ||
        !disjoint_protocol::FinalizePacket(requester_response) ||
        (!owner_request &&
         (!owner_notification || !owner_notification->get() ||
          !disjoint_protocol::BuildRequestDisjointItemSuccessNotification(
              *owner_notification,
              candidate.owner_money_after,
              candidate.endurance_after)))) {
        return 0;
    }
    plan = candidate;
    return 1;
}

int CDisjointer::commit_disjoint_completion(
    const DisjointCompletionPlan& plan) {
    if (!plan.requester || !plan.owner || !plan.owner_state ||
        machine_.get_user() != plan.owner ||
        plan.owner->GetCharacExpandData(
            static_cast<ENUM_CHARAC_EXPAND_TYPE>(0)) != plan.owner_state ||
        plan.requester->getCurCharacMoney() !=
            plan.requester_money_before ||
        plan.owner->getCurCharacMoney() != plan.owner_money_before ||
        plan.owner_state->get_disjoint_machine_endurance() !=
            plan.endurance_before) {
        return 0;
    }

    CInventory* const requester_inventory =
        plan.requester->getCurCharacInvenW();
    CInventory* const owner_inventory = plan.owner->getCurCharacInvenW();
    if (!requester_inventory || !owner_inventory) return 0;

    if (!plan.owner_request) {
        if (plan.fee < 0 ||
            plan.requester_money_after !=
                plan.requester_money_before - plan.fee ||
            plan.owner_money_after != plan.owner_money_before + plan.fee ||
            !plan.owner->CheckMoney(plan.fee) ||
            requester_inventory->use_money(
                plan.fee, static_cast<eMoneySubReason>(0x1d), true) != 1) {
            return 0;
        }
        if (owner_inventory->gain_money(
                plan.fee,
                static_cast<eMoneyAddReason>(0x16),
                true,
                0) != plan.fee) {
            // The preflight CheckMoney makes this branch unreachable in the
            // single-threaded owner state machine.  Compensate fail-closed if
            // an external mutation invalidates that invariant.
            requester_inventory->gain_money(
                plan.fee, static_cast<eMoneyAddReason>(0x16), true, 0);
            return 0;
        }
    }

    plan.owner_state->set_disjoint_machine_endurance(plan.endurance_after);
    if (plan.expert_job_exp > 0) {
        // IncreaseExpertJobExp consumes an absolute total, not a delta.
        CExpertJob::IncreaseExpertJobExp(
            plan.owner,
            plan.owner->GetCurCharacExpertJobExp() + plan.expert_job_exp);
    }
    return 1;
}

int CDisjointer::commit_disjoint_machine_state_after_inventory_transaction(
    const DisjointCompletionPlan& plan) {
    if (!plan.requester || !plan.owner || !plan.owner_state ||
        machine_.get_user() != plan.owner ||
        plan.owner->GetCharacExpandData(
            static_cast<ENUM_CHARAC_EXPAND_TYPE>(0)) != plan.owner_state ||
        plan.requester->getCurCharacMoney() != plan.requester_money_after ||
        plan.owner->getCurCharacMoney() != plan.owner_money_after ||
        plan.owner_state->get_disjoint_machine_endurance() !=
            plan.endurance_before ||
        plan.endurance_after < 0 ||
        plan.endurance_after > plan.endurance_before ||
        plan.expert_job_exp < 0) {
        return 0;
    }

    const int current_expert_job_exp =
        plan.owner->GetCurCharacExpertJobExp();
    const int64_t next_expert_job_exp =
        static_cast<int64_t>(current_expert_job_exp) + plan.expert_job_exp;
    if (current_expert_job_exp < 0 || next_expert_job_exp < 0 ||
        next_expert_job_exp > std::numeric_limits<int>::max()) {
        return 0;
    }

    plan.owner_state->set_disjoint_machine_endurance(plan.endurance_after);
    if (plan.expert_job_exp > 0) {
        CExpertJob::IncreaseExpertJobExp(
            plan.owner, static_cast<int>(next_expert_job_exp));
    }
    return 1;
}

// IDA_EA: 0x85D31A0
// IDA_NAME: _ZN10expert_job11CDisjointer17complete_disjointEP5CUserR11PacketGuard
int CDisjointer::complete_disjoint(CUser* user, PacketGuard& packet) {
    PacketGuard owner_notification;
    DisjointCompletionPlan plan;
    PacketGuard* const notification = machine_.get_user() != user
                                          ? &owner_notification
                                          : 0;
    if (prepare_disjoint_completion(
            user, packet, notification, plan) != 1 ||
        commit_disjoint_completion(plan) != 1) {
        return 0;
    }
    if (!plan.owner_request) plan.owner->Send(owner_notification);
    if (plan.endurance_after <= 0) {
        OnCloseMission(plan.owner, static_cast<ENUM_CLOSE_MISSION_TYPE>(0));
    }
    return 1;
}

}  // namespace expert_job
