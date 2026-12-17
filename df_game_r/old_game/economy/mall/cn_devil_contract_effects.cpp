#include "old_game/economy/mall/cn_devil_contract_effects.h"
#include "old_game/economy/mall/cn_devil_contract_runtime.h"

#include <map>
#include <new>
#include <utility>
#include <vector>

#include "common/config.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/system_time.h"
#include "common/manager/game_manager.h"
#include "common/manager/statistics_runtime.h"
#include "common/manager/statistics_abi.h"
#include "infra/security/policy/service_restrict_manager_abi.h"
#include "infra/security/policy/secu_protection_field_abi.h"
#include "infra/log/format/trace.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_data/PVF/localization/cn_devil_contract_catalog.h"
#include "old_game/activity/reward/packet_dispatcher_event_rewards.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/inventory/item_command_protocol.h"
#include "old_game/economy/mall/cn_devil_contract_protocol.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/core/character_entry_request_protocol.h"
#include "old_game/player/core/dungeon_stamina_recovery.h"
#include "old_game/player/session/client_basic_notification_protocol.h"
#include "old_game/social/party/party.h"
#include "old_game/social/party/card_selection_gold_skill_protocol.h"
#include "old_game/dungeon/champion_break/champion_break_runtime.h"

namespace cn_devil_contract_effects {
namespace {

struct Owner {
    explicit Owner(CUser* user)
        : uid(user->GetUID()), account(user->get_acc_id()),
          character(user->getCurCharacNo()) {}
    bool Matches(CUser* user) const {
        return user && user->getCurCharacR() && !user->IsProgLogout() &&
            user->GetUID() == uid && user->get_acc_id() == account &&
            user->getCurCharacNo() == character;
    }
    int uid, account, character;
};

void Error(CUser* user, int command, int code = 1) {
    if (user && user->getCurCharacR() && !user->IsProgLogout())
        user->SendCmdErrorPacket(static_cast<ENUM_CMDPACKET>(command),
                                 static_cast<unsigned char>(code));
}

template<class T> void Destroy(void* value) { delete static_cast<T*>(value); }

bool RepairState(CUser* user) {
    if (!user || !user->getCurCharacR() || user->IsProgLogout() ||
        !user->getCurCharacInvenW() || user->CheckInTrade()) return false;
    const unsigned state = static_cast<unsigned>(user->get_state());
    return state <= 12u && ((1u << state) & 0x15E8u) != 0;
}

struct RepairContext : Owner {
    explicit RepairContext(CUser* user) : Owner(user), expected(), desired() {}
    InventoryMemory expected_memory, desired_memory;
    CInventory expected, desired;
    std::vector<std::pair<int, int> > changed;
};

bool PrepareRepair(CUser* user, RepairContext& context) {
    if (!RepairState(user) || !G_CDataManager() ||
        !context.expected.SetInventoryMemory(&context.expected_memory) ||
        !context.desired.SetInventoryMemory(&context.desired_memory) ||
        !context.expected.copy_transaction_state(*user->getCurCharacInvenR()) ||
        !context.desired.copy_transaction_state(context.expected)) return false;
    context.desired.detach_transaction_observers();
    bool broken = false;
    for (int inventory = 0; inventory <= 1; ++inventory) {
        const int first = inventory == 0
            ? oldsrv::config::kOrdinaryEquipmentTypeFirst
            : oldsrv::config::kMainInventoryQuickSlotFirst;
        const int last = inventory == 0
            ? oldsrv::config::kOrdinaryEquipmentTypeLast
            : oldsrv::config::kMainInventoryQuickSlotLast;
        for (int slot = first; slot <= last; ++slot) {
            Inven_Item item = context.expected.GetInvenSlot(inventory, slot);
            if (!item.item_id_ || item.item_category_ != 1) continue;
            CItem* proto = G_CDataManager()->find_item(item.item_id_);
            if (!proto || proto->is_stackable() != 0 || !proto->vtable_ ||
                proto->vtable_->is_avatar_item(proto) ||
                proto->vtable_->is_creature_item(proto)) continue;
            const int maximum = static_cast<CEquipItem*>(proto)->get_endurance();
            if (maximum <= 0 || maximum > 65535 ||
                item.avatar_select_ >= maximum) continue;
            broken = broken || item.avatar_select_ == 0;
            item.avatar_select_ = static_cast<uint16_t>(maximum);
            context.desired.update_item(static_cast<INVEN_TYPE>(inventory),
                                        slot, item);
            // update_item returns the inventory type, so zero is success for
            // equipment. Read the prepared record instead of testing bool.
            if (context.desired.GetInvenSlot(inventory, slot).avatar_select_ !=
                item.avatar_select_) return false;
            context.changed.push_back(std::make_pair(inventory, slot));
        }
    }
    return broken && !context.changed.empty();
}

bool CompleteRepair(CUser* user, bool granted, void* raw) {
    RepairContext& context = *static_cast<RepairContext*>(raw);
    if (!context.Matches(user)) return false;
    if (!granted || !RepairState(user)) {
        Error(user, ENUM_CMDPACKET_REPAIR_EQUIPMENT);
        return false;
    }
    PacketGuard success;
    if (!success.get() || !item_command_protocol::BuildRepairEquipmentSuccess(
            *success.get(), user->getCurCharacInvenR()->get_money(),
            0u, 255u, 0u) ||
        !user->getCurCharacInvenW()->commit_transaction_state(
            context.expected, context.desired)) {
        Error(user, ENUM_CMDPACKET_REPAIR_EQUIPMENT);
        return false;
    }
    user->enableSaveInven();
    for (size_t i = 0; i < context.changed.size(); ++i) {
        user->SendUpdateItem(static_cast<CUser::eSendTarget>(1),
            static_cast<ENUM_ITEMSPACE>(context.changed[i].first == 0 ? 3 : 0),
            context.changed[i].second);
    }
    user->Send(success);
    return true;
}

int StaminaError(CUser* user, bool requires_weakness = true) {
    if (!user || !user->getCurCharacR() || user->IsProgLogout() ||
        !user->getCurCharacInvenR()) return 19;
    if (!character_entry_protocol::IsRecoverStaminaCommandState(
            user->get_state())) return 99;
    if (user->IsCurCharacGhost()) return 19;
    if (requires_weakness && user->getCurCharacStamina() > 99) return 18;
    ServiceRestrictManager* restrictions =
        ARAD::Singleton<ServiceRestrictManager>::Get();
    if (!restrictions || restrictions->isRestricted(user,
            static_cast<RestrictCategory::Enum>(1), 22)) return 209;
    if (!GlobalData::s_pSecuProtectionField) return 19;
    return GlobalData::s_pSecuProtectionField->Check(
        user, static_cast<SECURITY_PROTCTION>(47));
}

struct StaminaContext : Owner {
    explicit StaminaContext(CUser* user) : Owner(user),
        stamina(user->getCurCharacStamina()), level(user->get_charac_level()) {}
    int stamina, level;
};

void ResolveAutomaticPenaltyByRecovery(CUser* user);


bool CompleteStamina(CUser* user, bool granted, void* raw) {
    StaminaContext& context = *static_cast<StaminaContext*>(raw);
    if (!context.Matches(user)) return false;
    const int error = StaminaError(user);
    if (!granted || error || user->getCurCharacStamina() != context.stamina ||
        user->get_charac_level() != context.level) {
        Error(user, ENUM_CMDPACKET_RECOVER_STAMINA, error ? error : 1);
        return false;
    }
    PacketGuard success;
    if (!success.get() || success.clear() == 0 ||
        success.put_header(1, ENUM_CMDPACKET_RECOVER_STAMINA) != 1 ||
        success.put_byte(1) != 1 ||
        success.put_int(user->getCurCharacInvenR()->get_money()) != 1 ||
        success.finalize(true) == 0 || !success.is_finallized()) return false;
    user->setCurCharacStamina(100);
    ResolveAutomaticPenaltyByRecovery(user);
    GetInstanceValueStatistic()->AddValueStatistic(
        static_cast<VALUE_STATISTIC_FIELD>(16), user, 0);
    Statistics::UseShusiaService(context.level);
    user->Send(success);
    return true;
}


enum AutomaticRecoveryPhase {
    kAutomaticWaiting, kAutomaticPending, kAutomaticCompleted,
    kAutomaticStopped
};

struct AutomaticStaminaContext;


int AutomaticStaminaError(CUser* user) {
    const int error = StaminaError(user, false);
    return error ? error : (user->getMoveSpace() == 1 ? 99 : 0);
}

struct AutomaticStaminaState : Owner {
    explicit AutomaticStaminaState(CUser* user, uint32_t now)
        : Owner(user), generation(cn_devil_contract::CurrentGeneration(user)),
          dungeon(cn_devil_contract::CurrentDungeonContext(user)),
          created(now), deadline(now + 30u), stamina(user->getCurCharacStamina()),
          level(user->get_charac_level()), phase(kAutomaticWaiting),
          manual_reply(false), waiting_previous_credit(false),
          penalty_pending(true), context(0) {}
    uint32_t generation;
    uint64_t dungeon;
    uint32_t created, deadline;
    int stamina, level;
    AutomaticRecoveryPhase phase;
    bool manual_reply;
    bool waiting_previous_credit;
    bool penalty_pending;
    AutomaticStaminaContext* context;
};

typedef std::map<int, AutomaticStaminaState> AutomaticStaminaMap;


AutomaticStaminaMap& AutomaticStaminaStates() {
    static AutomaticStaminaMap states;
    return states;
}


uint32_t AutomaticStaminaNow() {
    const CSystemTime* const clock = GlobalData::system_time();
    const int now = clock ? clock->getCurSec() : 0;
    return now > 0 && static_cast<uint32_t>(now) <= 0x7fffffffu - 30u
        ? static_cast<uint32_t>(now) : 0u;
}


AutomaticStaminaState* FindAutomaticStaminaState(CUser* user) {
    AutomaticStaminaMap::iterator found = AutomaticStaminaStates().find(
        user ? user->GetUID() : -1);
    if (found == AutomaticStaminaStates().end()) return 0;
    AutomaticStaminaState& state = found->second;
    if (!user || !user->getCurCharacR() || state.uid != user->GetUID() ||
        state.account != user->get_acc_id() ||
        state.character != user->getCurCharacNo() || !state.generation ||
        state.generation != cn_devil_contract::CurrentGeneration(user)) {
        AutomaticStaminaStates().erase(found);
        return 0;
    }
    // Keep a terminating owner's obligation for the pre-save cleanup hook.
    if (user->IsProgLogout()) return 0;
    return &state;
}


struct AutomaticStaminaContext : Owner {
    AutomaticStaminaContext(CUser* user, const AutomaticStaminaState& state)
        : Owner(user), generation(state.generation), dungeon(state.dungeon),
          stamina(state.stamina), level(state.level), manual_reply(state.manual_reply) {}
    uint32_t generation;
    uint64_t dungeon;
    int stamina, level;
    bool manual_reply;
};


void ResolveAutomaticPenaltyByRecovery(CUser* user) {
    AutomaticStaminaState* const state = FindAutomaticStaminaState(user);
    if (!state || !state->penalty_pending || state->dungeon !=
            cn_devil_contract::CurrentDungeonContext(user)) return;
    state->penalty_pending = false;
    state->phase = kAutomaticCompleted;
    state->manual_reply = false;
}


void ApplyStoppedAutomaticPenalty(CUser* user, AutomaticStaminaState& state) {
    if (state.phase != kAutomaticStopped || !state.penalty_pending) return;
    state.penalty_pending = false;
    if (state.Matches(user) && state.generation ==
            cn_devil_contract::CurrentGeneration(user) && state.dungeon ==
            cn_devil_contract::CurrentDungeonContext(user) &&
        character_entry_protocol::IsRecoverStaminaCommandState(user->get_state()))
        user->ApplyDeferredGiveupPenalty();
}


void StopAutomaticStamina(CUser* user, AutomaticStaminaState& state,
                          int error) {
    const bool reply_due = state.manual_reply ||
        (state.context && state.context->manual_reply);
    state.phase = kAutomaticStopped;
    state.manual_reply = false;
    if (state.context) state.context->manual_reply = false;
    if (reply_due) Error(user, ENUM_CMDPACKET_RECOVER_STAMINA, error ? error : 1);
}


void DestroyAutomaticStaminaContext(void* raw) {
    AutomaticStaminaContext* const context =
        static_cast<AutomaticStaminaContext*>(raw);
    AutomaticStaminaMap::iterator found = AutomaticStaminaStates().find(context->uid);
    if (found != AutomaticStaminaStates().end() && found->second.context == context)
        found->second.context = 0;
    delete context;
}


bool BuildStaminaCommandSuccess(CUser* user, PacketGuard& packet) {
    return packet.get() && packet.clear() != 0 &&
        packet.put_header(1, ENUM_CMDPACKET_RECOVER_STAMINA) == 1 &&
        packet.put_byte(1) == 1 &&
        packet.put_int(user->getCurCharacInvenR()->get_money()) == 1 &&
        packet.finalize(true) != 0 && packet.is_finallized() &&
        packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}


bool CompleteAutomaticStamina(CUser* user, bool granted, void* raw) {
    AutomaticStaminaContext& context =
        *static_cast<AutomaticStaminaContext*>(raw);
    if (!context.Matches(user) || context.generation !=
        cn_devil_contract::CurrentGeneration(user)) return false;
    AutomaticStaminaState* const state = FindAutomaticStaminaState(user);
    if (!state || state->dungeon != context.dungeon) return false;
    const int error = AutomaticStaminaError(user);
    const uint32_t now = AutomaticStaminaNow();
    const bool eligible = granted && !error && now &&
        now >= state->created && now < state->deadline &&
        state->phase == kAutomaticPending && state->penalty_pending &&
        context.dungeon ==
            cn_devil_contract::CurrentDungeonContext(user) &&
        user->get_charac_level() == context.level &&
        user->getCurCharacStamina() >= context.stamina &&
        user->getCurCharacStamina() <= 100 &&
        !dungeon_stamina_recovery::HasActivePotion(user);
    if (!eligible) {
        StopAutomaticStamina(user, *state, error);
        return false;  // The existing owner releases only this granted receipt.
    }
    PacketGuard notification;
    PacketGuard command;
    const bool manual_reply = context.manual_reply || state->manual_reply;
    if (!notification.get() ||
        !client_basic_notification_protocol::BuildStaminaNotification(
            *notification.get(), 100u) ||
        (manual_reply && !BuildStaminaCommandSuccess(user, command))) {
        StopAutomaticStamina(user, *state, 1);
        return false;
    }
    user->setCurCharacStamina(100u);
    state->penalty_pending = false;
    state->phase = kAutomaticCompleted;
    state->manual_reply = false;
    GetInstanceValueStatistic()->AddValueStatistic(
        static_cast<VALUE_STATISTIC_FIELD>(16), user, 0);
    Statistics::UseShusiaService(context.level);
    (void)user->Send(notification);
    if (manual_reply) (void)user->Send(command);
    return true;  // A send failure cannot refund an already applied recovery.
}

struct GoldQuote {
    GoldQuote() : uid(0), character(0), dungeon(0), promised(false) {}
    int uid, character;
    uint64_t dungeon;
    bool promised;
};
// CUser addresses belong to the bounded user pool. Generation and character
// checks prevent a reused pool entry from retaining a previous free quote.
std::map<const CUser*, GoldQuote> gold_quotes;

struct GoldContext : Owner {
    GoldContext(CUser* user, CParty* value, int selected)
        : Owner(user), party(value), party_index(user->GetPartyIndex()),
          dungeon(cn_devil_contract::CurrentDungeonContext(user)), card(selected) {}
    CParty* party;
    int party_index;
    uint64_t dungeon;
    int card;
};

bool GoldState(CUser* user, CParty* party, int card) {
    if (!user || !user->getCurCharacR() || user->IsProgLogout() || !party ||
        user->GetParty() != party || card < 0 || card >= 4 ||
        !card_selection_gold_skill_protocol::IsCardSelectionSessionState(
            user->get_state(), user->getMoveSpace()) ||
        party->get_dungeon_clear_state() > 4 ||
        champion_break::IsCombinedCardStage(party)) return false;
    const int member = party->GetMemberSlotNo(user);
    return member >= 0 && member < 4 &&
        !party->HaveAlreadySelectedCard(static_cast<char>(member),
                                        static_cast<eClearRewardCardType_t>(1)) &&
        party->GetSelectedCardOwnerForRuntime(1, card) == -1 &&
        !party->IsCompleteCardSelectOfMembers(static_cast<eClearRewardCardType_t>(2));
}

bool CompleteGold(CUser* user, bool granted, void* raw) {
    GoldContext& context = *static_cast<GoldContext*>(raw);
    if (!context.Matches(user)) return false;
    CParty* party = user->GetParty();
    if (!granted || party != context.party ||
        user->GetPartyIndex() != context.party_index ||
        cn_devil_contract::CurrentDungeonContext(user) != context.dungeon ||
        !GoldState(user, party, context.card) ||
        party->SetFreeGoldCardNumberForRuntime(
            user, static_cast<char>(context.card)) != 1) {
        Error(user, ENUM_CMDPACKET_SELECT_CARD);
        return false;
    }
    // selected_cards_ is the mutation boundary. Later send failures cannot
    // release this receipt or retry the selected reward.
    party->SendEachCardInfo();
    if (party->CheckRecvFromAllMember(user) == 1 &&
        party->IsCompleteCardSelectOfMembers(static_cast<eClearRewardCardType_t>(2)) == 1) {
        party->set_dungeon_clear_state(5);
        party->dungeon_clear();
    }
    return true;
}

} // namespace

void RequestAutoRepair(CUser* user, uint8_t space, uint16_t slot,
                       uint16_t ticket, uint16_t mode) {
    if (space != 0u || slot != 255u || ticket != 255u || mode != 1u ||
        !RepairState(user)) {
        Error(user, ENUM_CMDPACKET_REPAIR_EQUIPMENT, 19);
        return;
    }
    if (cn_devil_contract::IsUsePending(user, cn_devil_contract::kAutoRepair)) return;
    if (!cn_devil_contract::CanUse(user, cn_devil_contract::kAutoRepair)) {
        Error(user, ENUM_CMDPACKET_REPAIR_EQUIPMENT);
        return;
    }
    RepairContext* context = new (std::nothrow) RepairContext(user);
    if (!context || !PrepareRepair(user, *context) ||
        !cn_devil_contract::RequestUse(user, cn_devil_contract::kAutoRepair,
            0u, CompleteRepair, context, Destroy<RepairContext>)) {
        delete context;
        Error(user, ENUM_CMDPACKET_REPAIR_EQUIPMENT);
    }
}

bool TryStaminaRecovery(CUser* user) {
    if (cn_devil_contract::IsUsePending(user, cn_devil_contract::kStaminaRecovery)) {
        AutomaticStaminaState* const state = FindAutomaticStaminaState(user);
        if (state && state->context) {
            state->manual_reply = true;
            state->context->manual_reply = true;
        }
        return true;
    }
    if (!cn_devil_contract::CanUse(user, cn_devil_contract::kStaminaRecovery)) {
        cMyTrace trace("cn_devil_contract_effects::TryStaminaRecovery", 0, 0);
        trace("canuse=false uid=%d", user ? user->GetUID() : -1);
        return false;
    }
    const int error = StaminaError(user);
    if (error) {
        cMyTrace trace("cn_devil_contract_effects::TryStaminaRecovery", 0, 0);
        trace("stamina_error=%d uid=%d", error, user ? user->GetUID() : -1);
        Error(user, ENUM_CMDPACKET_RECOVER_STAMINA, error); return true;
    }
    StaminaContext* context = new (std::nothrow) StaminaContext(user);
    if (!context || !cn_devil_contract::RequestUse(user,
            cn_devil_contract::kStaminaRecovery, 0u,
            CompleteStamina, context, Destroy<StaminaContext>)) {
        delete context;
        cMyTrace trace("cn_devil_contract_effects::TryStaminaRecovery", 0, 0);
        trace("request_use failed uid=%d", user ? user->GetUID() : -1);
        Error(user, ENUM_CMDPACKET_RECOVER_STAMINA);
    }
    return true;
}


void ClearAutomaticStaminaRecovery(CUser* user) {
    if (!user) return;
    AutomaticStaminaMap::iterator found =
        AutomaticStaminaStates().find(user->GetUID());
    if (found == AutomaticStaminaStates().end()) return;
    AutomaticStaminaState& state = found->second;
    // Teardown may already have set IsProgLogout. Settle the old selected
    // character before its standard save/cache snapshot, never a new owner.
    if (state.penalty_pending && user->getCurCharacR() &&
        state.account == user->get_acc_id() &&
        state.character == user->getCurCharacNo() && state.generation ==
            cn_devil_contract::CurrentGeneration(user) && state.dungeon ==
            cn_devil_contract::CurrentDungeonContext(user)) {
        state.penalty_pending = false;
        user->ApplyDeferredGiveupPenalty();
    }
    AutomaticStaminaStates().erase(found);
}


bool HasPendingAutomaticStaminaPenalty(CUser* user) {
    AutomaticStaminaState* const state = FindAutomaticStaminaState(user);
    return state && state->penalty_pending;
}


void RecheckAutomaticStaminaRecovery(CUser* user) {
    AutomaticStaminaState* const state = FindAutomaticStaminaState(user);
    if (!state) return;
    if (state->phase == kAutomaticStopped) {
        ApplyStoppedAutomaticPenalty(user, *state);
        return;
    }
    if (!state->penalty_pending || state->phase == kAutomaticCompleted) return;
    const uint32_t now = AutomaticStaminaNow();
    if (!now || now < state->created || now >= state->deadline ||
        state->dungeon != cn_devil_contract::CurrentDungeonContext(user) ||
        user->get_charac_level() != state->level || AutomaticStaminaError(user) ||
        user->getCurCharacStamina() < state->stamina ||
        dungeon_stamina_recovery::HasActivePotion(user)) {
        StopAutomaticStamina(user, *state, AutomaticStaminaError(user));
        ApplyStoppedAutomaticPenalty(user, *state);
        return;
    }
    if (state->phase == kAutomaticPending) return;
    if (cn_devil_contract::IsUsePending(user, cn_devil_contract::kStaminaRecovery) ||
        state->context) {
        state->waiting_previous_credit = true;
        return;
    }
    if (!cn_devil_contract::HasLoadedSession(user)) return;
    if (!cn_devil_contract::IsServiceActiveAt(user,
            cn_devil_contract::kStaminaRecovery, state->created) ||
        !cn_devil_contract::IsServiceActive(user,
            cn_devil_contract::kStaminaRecovery)) {
        StopAutomaticStamina(user, *state, 1);
        ApplyStoppedAutomaticPenalty(user, *state);
        return;
    }
    if (!cn_devil_contract::CanUse(user, cn_devil_contract::kStaminaRecovery)) {
        // The previous same-service claim may occupy the last count until
        // its exact refund arrives. Keep only this bounded exit intent; never
        // alter used[] locally or re-send the old consumption as a new action.
        if (!state->waiting_previous_credit) {
            StopAutomaticStamina(user, *state, 1);
            ApplyStoppedAutomaticPenalty(user, *state);
        }
        return;
    }
    AutomaticStaminaContext* const context =
        new (std::nothrow) AutomaticStaminaContext(user, *state);
    if (!context) {
        StopAutomaticStamina(user, *state, 1);
        ApplyStoppedAutomaticPenalty(user, *state);
        return;
    }
    state->context = context;
    state->phase = kAutomaticPending;
    if (!cn_devil_contract::RequestUse(user, cn_devil_contract::kStaminaRecovery,
            state->dungeon, CompleteAutomaticStamina, context,
            DestroyAutomaticStaminaContext)) {
        StopAutomaticStamina(user, *state, 1);
        DestroyAutomaticStaminaContext(context);
        ApplyStoppedAutomaticPenalty(user, *state);
    }
}


bool TryAutomaticStaminaRecovery(CUser* user) {
    if (AutomaticStaminaError(user) ||
        dungeon_stamina_recovery::HasActivePotion(user)) return false;
    const uint32_t now = AutomaticStaminaNow();
    const uint32_t generation = cn_devil_contract::CurrentGeneration(user);
    const uint64_t dungeon = cn_devil_contract::CurrentDungeonContext(user);
    if (!now || !generation || !dungeon) return false;
    AutomaticStaminaState* state = FindAutomaticStaminaState(user);
    if (state && state->dungeon == dungeon) {
        if (now < state->created || user->get_charac_level() != state->level) {
            StopAutomaticStamina(user, *state, 1);
            ApplyStoppedAutomaticPenalty(user, *state);
            return true;
        }
        if (state->penalty_pending) {
            RecheckAutomaticStaminaRecovery(user);
        }
        return true;  // This exit was already resolved; do not heal or charge twice.
    }
    if (!cn_devil_contract::HasLoadedSession(user) ||
        !cn_devil_contract::IsServiceActive(user,
            cn_devil_contract::kStaminaRecovery) ||
        (!cn_devil_contract::CanUse(user, cn_devil_contract::kStaminaRecovery) &&
         !cn_devil_contract::IsUsePending(user,
            cn_devil_contract::kStaminaRecovery))) return false;
    try {
        AutomaticStaminaState fresh(user, now);
        if (state) {
            fresh.manual_reply = state->manual_reply;
            fresh.context = state->context;
            fresh.waiting_previous_credit = state->context != 0 ||
                state->waiting_previous_credit;
            *state = fresh;
        } else {
            AutomaticStaminaStates().insert(std::make_pair(user->GetUID(), fresh));
        }
    } catch (...) {
        return false;  // Keep the ordinary penalty; never charge fallback gold.
    }
    RecheckAutomaticStaminaRecovery(user);
    return true;
}


void TickAutomaticStaminaRecovery(uint32_t current_time) {
    static uint32_t last_tick = 0u;
    if (!current_time || current_time == last_tick) return;
    last_tick = current_time;
    for (AutomaticStaminaMap::iterator it = AutomaticStaminaStates().begin();
         it != AutomaticStaminaStates().end();) {
        const int uid = (it++)->first;
        CUser* const user = G_CGameManager() ? G_CGameManager()->getUser(uid, 0) : 0;
        if (!user) {
            AutomaticStaminaStates().erase(uid);
            continue;
        }
        RecheckAutomaticStaminaRecovery(user);
    }
}

int QuoteGoldCard(CUser* user, int ordinary_price) {
    if (!user || !user->getCurCharacR()) return ordinary_price;
    GoldQuote quote;
    quote.uid = user->GetUID();
    quote.character = user->getCurCharacNo();
    quote.dungeon = cn_devil_contract::CurrentDungeonContext(user);
    quote.promised = ordinary_price > 0 && quote.dungeon != 0u &&
        cn_devil_contract::CanUse(user, cn_devil_contract::kGoldCard);
    gold_quotes[user] = quote;
    return quote.promised ? 0 : ordinary_price;
}

bool TryGoldCard(CUser* user, CParty* party, int card_type, int card) {
    if (card_type != 1 || !user || !party) return false;
    if (cn_devil_contract::IsUsePending(user, cn_devil_contract::kGoldCard)) return true;
    const int member = party->GetMemberSlotNo(user);
    if (party->GetGoldCardCostForRuntime(member) <= 0) return false;
    const uint64_t dungeon = cn_devil_contract::CurrentDungeonContext(user);
    const std::map<const CUser*, GoldQuote>::const_iterator quote = gold_quotes.find(user);
    const bool promised = quote != gold_quotes.end() &&
        quote->second.uid == user->GetUID() &&
        quote->second.character == user->getCurCharacNo() &&
        quote->second.dungeon == dungeon && quote->second.promised;
    if (!promised && !cn_devil_contract::CanUse(user, cn_devil_contract::kGoldCard)) return false;
    if (!dungeon || !GoldState(user, party, card)) {
        Error(user, ENUM_CMDPACKET_SELECT_CARD);
        return true;
    }
    GoldContext* context = new (std::nothrow) GoldContext(user, party, card);
    if (!context || !cn_devil_contract::RequestUse(user, cn_devil_contract::kGoldCard,
            dungeon, CompleteGold, context, Destroy<GoldContext>)) {
        delete context;
        Error(user, ENUM_CMDPACKET_SELECT_CARD);
    }
    return true;
}

// --- svc1 (双倍袖珍罐) counted doubling --------------------------------

namespace {

// uid -> doubling grant for the open currently executing on the game
// thread.  Entries live only across that one lottery_item call.
std::map<int, bool> lottery_double_grants;

struct LotteryContext : Owner {
    LotteryContext(CUser* user, unsigned short open_phase,
                   unsigned short open_slot)
        : Owner(user), phase(open_phase), slot(open_slot) {}
    unsigned short phase;
    unsigned short slot;
};

bool CompleteLottery(CUser* user, bool granted, void* raw) {
    LotteryContext& context = *static_cast<LotteryContext*>(raw);
    if (!context.Matches(user)) return false;
    if (granted) lottery_double_grants[context.uid] = true;
    const int result = user->lottery_item(context.phase,
                                          static_cast<int>(context.slot));
    lottery_double_grants.erase(context.uid);
    lottery_dispatch::HandleLotteryOpenResult(user, result);
    // A failed open never touched the inventory: release the durable count.
    return granted && result == 0;
}

// --- svc3/svc4 dungeon-entry usage reports -----------------------------

struct ReportContext : Owner {
    explicit ReportContext(CUser* user) : Owner(user) {}
};

bool CompleteDungeonReport(CUser* user, bool granted, void* raw) {
    ReportContext& context = *static_cast<ReportContext*>(raw);
    if (!context.Matches(user)) return false;
    // The effect itself is client-authoritative; the server only accounts
    // it.  A granted claim is kept, a denied one consumed nothing.
    return granted;
}

} // namespace

bool TryDoubleLottery(CUser* user, unsigned short phase,
                      unsigned short source_slot) {
    if (!user || !user->getCurCharacR() || !user->getCurCharacInvenR()) {
        return false;
    }
    const Inven_Item source = user->getCurCharacInvenR()->GetInvenSlot(
        1, static_cast<int>(source_slot));
    if (!cn_devil_contract_catalog::IsDoubleLotteryItem(
            static_cast<uint32_t>(source.item_id_))) return false;
    if (!cn_devil_contract::IsServiceActive(
            user, cn_devil_contract::kDoubleLottery)) return false;

    // The contract applies to this jar: this flow owns the open from here.
    if (!cn_devil_contract::IsUsePending(
            user, cn_devil_contract::kDoubleLottery) &&
        cn_devil_contract::CanUse(user, cn_devil_contract::kDoubleLottery)) {
        LotteryContext* context =
            new (std::nothrow) LotteryContext(user, phase, source_slot);
        if (context && cn_devil_contract::RequestUse(
                user, cn_devil_contract::kDoubleLottery, 0u,
                CompleteLottery, context, Destroy<LotteryContext>)) {
            return true;
        }
        delete context;
    }

    // Daily limit reached, a previous claim still in flight, or the claim
    // could not be queued: the open still runs, just without doubling.
    cMyTrace trace("cn_devil_contract_effects::TryDoubleLottery", 0, 0);
    trace("single uid=%d pending=%d canuse=%d", user->GetUID(),
          cn_devil_contract::IsUsePending(
              user, cn_devil_contract::kDoubleLottery) ? 1 : 0,
          cn_devil_contract::CanUse(user, cn_devil_contract::kDoubleLottery)
              ? 1 : 0);
    const int result = user->lottery_item(phase, static_cast<int>(source_slot));
    lottery_dispatch::HandleLotteryOpenResult(user, result);
    return true;
}

bool DoubleLotteryGrant(const CUser* user) {
    const std::map<int, bool>::const_iterator found =
        lottery_double_grants.find(user ? user->GetUID() : -1);
    return found != lottery_double_grants.end() && found->second;
}

} // namespace cn_devil_contract_effects

int DisPatcher_PremiumService::dispatch_sig(CUser* user, PacketBuf& packet) {
    if (!user || user->get_state() <= 2) {
        return 0;
    }
    cn_devil_contract_protocol::ClientRequest request;
    if (!cn_devil_contract_protocol::ReadClientRequest(packet, &request)) {
        cMyTrace trace("DisPatcher_PremiumService::dispatch_sig", 0, 0);
        trace("parse_fail uid=%d", user->GetUID());
        return 0;
    }
    const unsigned int service = request.selected_service;
    const uint64_t dungeon = cn_devil_contract::CurrentDungeonContext(user);
    const bool pending = cn_devil_contract::IsUsePending(user, service);
    const bool can_use = cn_devil_contract::CanUse(user, service);
    cMyTrace trace("DisPatcher_PremiumService::dispatch_sig", 0, 0);
    trace("report uid=%d svc=%u dungeon=%llu pending=%d canuse=%d",
          user->GetUID(), service,
          static_cast<unsigned long long>(dungeon), pending ? 1 : 0,
          can_use ? 1 : 0);
    // The reported effect only exists inside a dungeon run the server knows
    // about; the dungeon context is also the per-entry dedup key.
    if (!dungeon || pending || !can_use) {
        return 0;
    }
    cn_devil_contract_effects::ReportContext* context =
        new (std::nothrow) cn_devil_contract_effects::ReportContext(user);
    if (!context || !cn_devil_contract::RequestUse(
            user, service, dungeon,
            cn_devil_contract_effects::CompleteDungeonReport, context,
            cn_devil_contract_effects::Destroy<
                cn_devil_contract_effects::ReportContext>)) {
        delete context;
    }
    return 0;
}
