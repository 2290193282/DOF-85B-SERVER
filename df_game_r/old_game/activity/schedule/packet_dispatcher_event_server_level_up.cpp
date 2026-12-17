#include "old_game/activity/schedule/packet_dispatcher_event_server_level_up.h"

#include <climits>
#include <map>
#include <set>
#include <stdint.h>

#include <vector>

#include "common/config.h"
#include "core/config/env/environment.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/mail/mail_trade_runtime.h"
#include "old_game/player/core/cuser.h"
#include "old_game/economy/mall/quest_shop_runtime.h"
#include "old_game/progression/quest/quest_runtime.h"
#include "old_game/progression/quest/account_quest_owner.h"
#include "old_data/PVF/n_quest/datamanager/skill_quest_runtime.h"
#include "old_game/activity/schedule/exp_keeping_event.h"
#include "infra/log/format/log_manager.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace {

const ENUM_CMDPACKET kCommand =
    ENUM_CMDPACKET_REQUEST_EVENT_SERVER_LEVEL_UP;
const unsigned char kClientMainInventorySelector = 0;
const INVEN_TYPE kServerMainInventory = static_cast<INVEN_TYPE>(1);
const StackableAction::Type kLevelUpTicketAction =
    static_cast<StackableAction::Type>(39);

enum EventServerLevelUpError {
    kErrorLevelCondition = 3,
    kErrorItem = 17,
    kErrorState = 23,
    kErrorServerType = 99,
};

void SendError(CUser* user, EventServerLevelUpError error) {
    user->SendCmdErrorPacket(kCommand, static_cast<unsigned char>(error));
}

bool ResolveLevelRange(const CStackableItem* ticket, int& level_range) {
    const int declared_range = ticket->booster_data_mode_;
    if (declared_range <= 0) {
        return false;
    }
    if (declared_range == 1) {
        level_range = 1;
        return true;
    }

    // PVF random level-up tickets declare their maximum through
    // [levelup range] and carry the actual 1..N weighted result in the
    // ordinary booster table.  CStackableItem owns that roll algorithm.
    std::vector<stStackableBoosterItemInfo_t> results;
    ticket->getBoosterItem(results);
    // Every 0828 level-up-ticket booster contains one draw.  Treat a
    // malformed/multi-draw table as unusable instead of silently discarding
    // extra results and granting a PVF-dependent amount.
    if (results.size() != 1u) {
        return false;
    }

    const int rolled_range = static_cast<int>(results.front().item_count);
    if (rolled_range <= 0 || rolled_range > declared_range) {
        return false;
    }
    level_range = rolled_range;
    return true;
}

struct TicketQuestPolicy {
    bool clear;
    bool qp;
    bool piece;
};

TicketQuestPolicy ResolveTicketQuestPolicy(int item_id) {
    // Bounded catalog from the packed CN PVF: these descriptions explicitly
    // promise completion of earlier epic/common quests. Other action-39
    // items retain their old EXP-only behavior (notably item 10004461).
    switch (item_id) {
    case 2749773: case 2749774: case 2749775: case 2749776:
    case 2749777: case 2749778: case 2749885: case 2749886:
    case 2749887: case 2749888: case 2749889: case 10002376:
    case 10002456: case 10002493: case 10002494: case 10002495:
    case 10002496: case 10002583: case 10002823: case 10002964:
    case 10002965: case 10003206:
        return TicketQuestPolicy{true, true, true};
    case 10002885: case 10004243: case 10005030:
        return TicketQuestPolicy{true, false, true};
    case 10002225: case 10002226: case 10004787:
    case 10003925: case 10004024: case 10004044: case 10004106:
    case 10004137: case 10004138: case 10004538: case 10004539:
    case 10004540: case 10004541: case 10004714: case 10004715:
    case 10004716: case 10004973: case 10004974: case 10004975:
    case 10004976: case 10005091: case 10005092: case 10007535:
    case 10007536:
        // The first three explicitly say QP-only. For the others preserve
        // the quest's QP award, but do not infer an extra fragment award.
        return TicketQuestPolicy{true, true, false};
    default:
        return TicketQuestPolicy{false, false, false};
    }
}

bool HasAcceptedQuest(const UserQuest& state, int quest_id) {
    for (unsigned int slot = 0; slot < 20u; ++slot) {
        if (state.play_quest[slot] == static_cast<uint32_t>(quest_id))
            return true;
    }
    return false;
}

bool IsTicketQuestCandidate(const Quest& quest,
                            const UserQuest& state,
                            const stSelectQuestParam& parameter) {
    if (quest.quest_index <= 0 || quest.quest_index > 29999 ||
        (quest.quest_grade != 0 && quest.quest_grade != 5) ||
        quest.account_quest || quest.event ||
        quest.is_not_clear_level_up_system ||
        quest.check_grow_type_mode != 0 ||
        !quest.additional_accept_conditions.empty() ||
        quest.minimum_level > parameter.charac_level ||
        quest.exposeQuest() != 1 || !quest.check_possible(parameter) ||
        !const_cast<Quest&>(quest).check_power_side(
            static_cast<char>(parameter.power_side))) {
        return false;
    }
    // Never choose an unselected mutually-exclusive branch on the player's
    // behalf. An already accepted branch remains eligible unless a competing
    // branch is also active, in which case leave the ambiguity untouched.
    if (!quest.condition_values.empty()) {
        if (!HasAcceptedQuest(state, quest.quest_index)) return false;
        for (std::vector<int>::const_iterator it = quest.condition_values.begin();
             it != quest.condition_values.end(); ++it) {
            if (HasAcceptedQuest(state, *it)) return false;
        }
    }
    return true;
}

bool PrepareTicketQuestCompletion(CUser* user,
                                  int item_id,
                                  int previous_level,
                                  std::vector<Quest*>& plan) {
    plan.clear();
    const TicketQuestPolicy policy = ResolveTicketQuestPolicy(item_id);
    if (!policy.clear) return true;
    UserQuest* const state = user->getCurCharacQuestR();
    QuestList* const list = G_CDataManager()->get_quest_list();
    CQuestShop* const shop = static_cast<CQuestShop*>(user->GetCharacExpandData(
        static_cast<ENUM_CHARAC_EXPAND_TYPE>(11)));
    if (!state || !list || !list->getQuestList() || !shop ||
        shop->getQp() < 0 || shop->getPiece() < 0 ||
        account_quest::AccountQuestOwner::Instance().HasPendingMutation(user))
        return false;

    stSelectQuestParam parameter(user);
    parameter.charac_level = previous_level;
    WongWork::CQuestClear projected = state->clear_quest;
    std::map<int, Quest*> candidates;
    std::map<int, std::vector<int> > dependents;
    __gnu_cxx::hash_map<int, Quest*>* const quests = list->getQuestList();
    for (__gnu_cxx::hash_map<int, Quest*>::const_iterator it = quests->begin();
         it != quests->end(); ++it) {
        Quest* const quest = it->second;
        if (!quest || it->first != quest->quest_index ||
            !IsTicketQuestCandidate(*quest, *state, parameter) ||
            projected.isClearedQuest(static_cast<unsigned int>(it->first)))
            continue;
        candidates[it->first] = quest;
        for (std::vector<std::vector<int> >::const_iterator group =
                 quest->conditions.begin(); group != quest->conditions.end(); ++group)
            for (std::vector<int>::const_iterator need = group->begin();
                 need != group->end(); ++need)
                dependents[*need].push_back(it->first);
    }
    std::set<int> ready;
    for (std::map<int, Quest*>::const_iterator it = candidates.begin();
         it != candidates.end(); ++it)
        if (list->check_ahead_quest(it->first, projected) == 1)
            ready.insert(it->first);

    int64_t qp = 0, piece = 0;
    while (!ready.empty()) {
        const int id = *ready.begin();
        ready.erase(ready.begin());
        if (projected.isClearedQuest(static_cast<unsigned int>(id)) ||
            list->check_anti_quest(id, projected) != 1)
            continue;
        Quest* const quest = candidates.find(id)->second;
        if (!projected.setClearedQuest(static_cast<unsigned int>(id)))
            return false;
        plan.push_back(quest);
        if (policy.qp && quest->quest_point > 0) qp += quest->quest_point;
        if (policy.piece && quest->quest_piece > 0) piece += quest->quest_piece;
        if (qp + shop->getQp() > INT_MAX || piece + shop->getPiece() > INT_MAX)
            return false;
        const std::map<int, std::vector<int> >::const_iterator edges =
            dependents.find(id);
        if (edges == dependents.end()) continue;
        for (std::vector<int>::const_iterator child = edges->second.begin();
             child != edges->second.end(); ++child)
            if (!projected.isClearedQuest(static_cast<unsigned int>(*child)) &&
                list->check_ahead_quest(*child, projected) == 1)
                ready.insert(*child);
    }
    return true;
}

bool ApplyTicketQuestCompletion(CUser* user, int item_id,
                                const std::vector<Quest*>& plan) {
    if (plan.empty()) return true;
    const TicketQuestPolicy policy = ResolveTicketQuestPolicy(item_id);
    const UserQuest* const current = user->getCurCharacQuestR();
    CQuestShop* const shop = static_cast<CQuestShop*>(user->GetCharacExpandData(
        static_cast<ENUM_CHARAC_EXPAND_TYPE>(11)));
    if (!current || !shop || shop->getQp() < 0 || shop->getPiece() < 0)
        return false;
    int64_t qp = shop->getQp(), piece = shop->getPiece();
    // rewardExp invokes level events. Recheck their resulting balances before
    // the first quest mutation; never wrap QP or publish only a plan prefix.
    for (std::vector<Quest*>::const_iterator it = plan.begin(); it != plan.end(); ++it) {
        const Quest& quest = **it;
        if (current->clear_quest.isClearedQuest(quest.quest_index)) continue;
        if (policy.qp && quest.quest_point > 0) qp += quest.quest_point;
        if (policy.piece && quest.quest_piece > 0) piece += quest.quest_piece;
        if (qp > INT_MAX || piece > INT_MAX) return false;
    }
    UserQuest* const state = user->getCurCharacQuestW();
    for (std::vector<Quest*>::const_iterator it = plan.begin(); it != plan.end(); ++it) {
        const Quest& quest = **it;
        // A level event may already have completed an entry. Do not grant its
        // QP twice, nor replace the whole old snapshot over event changes.
        if (state->clear_quest.isClearedQuest(quest.quest_index)) continue;
        state->clear_quest.setClearedQuest(quest.quest_index);
        for (unsigned int slot = 0; slot < 20u; ++slot) {
            if (state->play_quest[slot] == static_cast<uint32_t>(quest.quest_index)) {
                state->play_quest[slot] = 0;
                state->play_quest_trigger[slot] = 0;
            }
        }
        if (policy.qp && quest.quest_point > 0)
            user->incQuestPoint(quest.quest_point, quest.quest_index, true);
        if (policy.piece && quest.quest_piece > 0)
            user->incQuestPiece(quest.quest_piece, quest.quest_index, true);
    }
    return true;
}

bool SendSuccess(CUser* user,
                 uint16_t slot,
                 uint8_t item_space,
                 int gained_exp,
                 int gained_sp,
                 int gained_sfp) {
    PacketGuard response;
    response.put_header(ENUM_PACKETCLASS_CMDPACKET, kCommand);
    response.put_byte(1);
    response.put_short(slot);
    response.put_byte(item_space);
    response.put_int(gained_exp);
    response.put_short(static_cast<uint16_t>(gained_sp));
    response.put_short(static_cast<uint16_t>(gained_sfp));
    return response.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           response.finalize(true) != 0 && response.is_finallized() &&
           response.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           user->Send(response) != 0;
}

void SendTicketAuthoritativeState(CUser* user, uint16_t slot,
                                  bool quests_changed) {
    // CMD418 @0x00B17FA0 predicts item consumption and adds EXP/SP/SFP.
    // Publish absolute states AFTER that ACK, just like the CMD30 fix.
    PacketGuard snapshot;
    const bool built = snapshot.get() &&
        snapshot.put_header(ENUM_PACKETCLASS_NOTIPACKET, ENUM_NOTIPACKET_USERINFO) == 1 &&
        snapshot.put_byte(1) == 1 && snapshot.put_short(1) == 1 &&
        user->make_basic_info(snapshot, 1) == 1 &&
        snapshot.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
        snapshot.finalize(true) != 0 && snapshot.is_finallized() &&
        snapshot.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
    if (built) user->Send(snapshot);
    user->send_skill_info();
    user->SendUpdateItemList(static_cast<CUser::eSendTarget>(1),
                            static_cast<ENUM_ITEMSPACE>(0), slot);
    if (quests_changed) {
        user->send_clear_quest_list();
        user->sendCharacQp();
        user->sendCharacQuestPiece();
        PacketGuard info;
        if (user->getCurCharacQuestR()->get_quest_info(
                reinterpret_cast<char*>(&info))) user->Send(info);
    }
}

}  // namespace

Dispatcher_RequestEventServerLevelUp::
    Dispatcher_RequestEventServerLevelUp()
    : IPacketDispatcher<MSG_BASE, ParamBase, static_cast<ch_state>(0)>() {}

Dispatcher_RequestEventServerLevelUp::~
    Dispatcher_RequestEventServerLevelUp() {}

int Dispatcher_RequestEventServerLevelUp::dispatch_template(
    CUser* user,
    PacketBuf& packet) {
    return dispatch_sig(user, packet);
}

int Dispatcher_RequestEventServerLevelUp::dispatch_sig(CUser* user,
                                                        PacketBuf& packet) {
    if (!user) {
        return 0;
    }

    uint16_t slot = 0;
    uint8_t item_space = 0;
    if (packet.get_short(slot) != 1 || packet.get_byte(item_space) != 1 ||
        !packet.is_business_read_complete()) {
        SendError(user, kErrorItem);
        return 0;
    }

    private_store::CPrivateStoreMgr* const stores =
        private_store::GetInstancePrivateStoreMgr();
    if (!user->getCurCharacR() || user->get_state() != 3 ||
        user->isLocked4DataLoad() ||
        exp_keeping::RejectUnrelatedExperienceMutation(user) ||
        user->CheckInTrade() || !stores || stores->IsBusyPrivateStore(user)) {
        SendError(user, kErrorState);
        return 0;
    }
    if (item_space != kClientMainInventorySelector ||
        slot > oldsrv::config::kMainInventoryLastSlot) {
        SendError(user, kErrorItem);
        return 0;
    }
    if (user->CheckItemLock(static_cast<int>(kServerMainInventory), slot)) {
        SendError(user, kErrorState);
        return 0;
    }

    const CInventory* const readable_inventory = user->getCurCharacInvenR();
    if (!readable_inventory) {
        SendError(user, kErrorState);
        return 0;
    }
    const Inven_Item source = readable_inventory->GetInvenSlot(
        static_cast<int>(kServerMainInventory), slot);
    if (source.isEmpty()) {
        SendError(user, kErrorItem);
        return 0;
    }

    CDataManager* const data_manager = G_CDataManager();
    if (!data_manager) {
        SendError(user, kErrorItem);
        return 0;
    }
    CItem* const prototype = data_manager->find_item(source.getKey());
    if (!prototype || prototype->is_stackable() != 1 ||
        !user->verifyStackableItemProcess(kLevelUpTicketAction, prototype)) {
        SendError(user, kErrorItem);
        return 0;
    }
    CStackableItem* const ticket = static_cast<CStackableItem*>(prototype);

    const int current_level = user->get_charac_level();
    if (ticket->check_able_To_use(user->get_charac_job(), current_level) != 0 ||
        current_level > ticket->script_value_3d0_ ||
        current_level >= oldsrv::config::kCharacterLevelMaximum) {
        SendError(user, kErrorLevelCondition);
        return 0;
    }

    CEnvironment* const environment = G_CEnvironment();
    if (!environment) {
        SendError(user, kErrorServerType);
        return 0;
    }
    const int current_server_type = environment->get_server_type();
    const int required_server_type = ticket->script_value_3d4_;
    if (required_server_type != -1 &&
        required_server_type != current_server_type) {
        SendError(user, kErrorServerType);
        return 0;
    }
    // The canonical EXP owner intentionally suppresses gains above level 49
    // on event-server type 2.  Reject before deletion so CMD415 never reports
    // an EXP award that the owner discarded.
    if (current_server_type == 2 && current_level > 49) {
        SendError(user, kErrorLevelCondition);
        return 0;
    }

    int level_range = 0;
    if (!ResolveLevelRange(ticket, level_range)) {
        SendError(user, kErrorLevelCondition);
        return 0;
    }
    const int remaining_levels =
        oldsrv::config::kCharacterLevelMaximum - current_level;
    const int target_level =
        current_level +
        (level_range < remaining_levels ? level_range : remaining_levels);

    const int target_exp = data_manager->get_level_exp(target_level);
    const int bottom_exp = data_manager->get_level_exp(current_level);
    const int next_exp = data_manager->get_level_exp(current_level + 1);
    const int saved_exp = user->get_charac_exp();
    const int effective_exp =
        saved_exp < bottom_exp || saved_exp > next_exp ? bottom_exp : saved_exp;
    const int64_t gained_exp_64 =
        static_cast<int64_t>(target_exp) - static_cast<int64_t>(effective_exp);
    if (gained_exp_64 <= 0 || gained_exp_64 > INT_MAX) {
        SendError(user, kErrorLevelCondition);
        return 0;
    }
    const int gained_exp = static_cast<int>(gained_exp_64);

    std::vector<Quest*> completed_quests;
    if (!PrepareTicketQuestCompletion(user, source.getKey(), current_level,
                                      completed_quests)) {
        SendError(user, kErrorState);
        return 0;
    }

    // Once deletion succeeds, rewardExp is the canonical no-failure level,
    // SP/SFP, quest, guild, statistic and save-dirty transaction owner.
    // Obtain the writable inventory only at the mutation boundary so rejected
    // requests do not mark an otherwise unchanged inventory dirty.
    CInventory* const inventory = user->getCurCharacInvenW();
    if (!inventory) {
        SendError(user, kErrorState);
        return 0;
    }
    if (inventory->delete_item(kServerMainInventory,
                               slot,
                               1,
                               static_cast<eItemDelReason>(10),
                               true) != 1) {
        SendError(user, kErrorItem);
        return 0;
    }

    int gained_sp = 0;
    int gained_sfp = 0;
    int previous_sp = 0;
    int current_sp = 0;
    user->rewardExp(gained_exp,
                    gained_sp,
                    gained_sfp,
                    previous_sp,
                    current_sp,
                    static_cast<eExpAddReason>(0),
                    true);
    const bool quests_applied =
        ApplyTicketQuestCompletion(user, source.getKey(), completed_quests);
    if (SendSuccess(user,
                slot,
                item_space,
                gained_exp,
                gained_sp,
                gained_sfp)) {
        SendTicketAuthoritativeState(user, slot,
                                     quests_applied && !completed_quests.empty());
    }
    LogManager::logFormat(1, "packet_dispatcher_event_server_level_up.cpp",
        "Dispatcher_RequestEventServerLevelUp::dispatch_sig", __LINE__,
        "[LEVEL_TICKET] charac=%d item=%d old=%d new=%d quests=%u applied=%d",
        user->getCurCharacNo(), source.getKey(), current_level,
        user->get_charac_level(), static_cast<unsigned int>(completed_quests.size()),
        quests_applied ? 1 : 0);
    return 0;
}

int Dispatcher_RequestEventServerLevelUp::read(PacketBuf& packet,
                                                MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

int Dispatcher_RequestEventServerLevelUp::process(CUser* user,
                                                   MSG_BASE& message,
                                                   ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}
