#include "old_game/dungeon/instance/linked_dungeon_runtime.h"
#include "old_game/dungeon/instance/linked_dungeon_policy.h"
#include "old_game/dungeon/notification/dungeon_notification_contracts.h"
#include "old_game/social/party/party.h"
#include "old_game/player/core/cuser.h"
#include "old_game/pvp/battlefield/battle_field.h"
#include "old_data/PVF/map/datamanager/map_runtime.h"
#include "common/manager/data_manager.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/server_utility.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/log/format/trace.h"
#include <algorithm>
#include <ctime>
#include <map>

namespace linked_dungeon {
static void CarryPendingToTown(CParty* party);
namespace {
struct Identity { int uid, character; };
struct Offer {
    Offer() : source(0), next(0), difficulty(0), count(0),
              prepared(false), pending(false), request_logs(0),
              prepared_at(0) {}
    int source, next, difficulty, count;
    bool prepared, pending;
    unsigned char request_logs;
    std::time_t prepared_at;
    Identity members[4];
};
std::map<CParty*, Offer> offers;
struct TownCarry {
    TownCarry() : origin_party(0), manager(0), manager_uid(0),
                  manager_character(0), created_at(0) {
        for (int i = 0; i < 4; ++i) members[i] = 0;
    }
    Offer offer;
    CParty* origin_party;
    CUser* manager;
    int manager_uid, manager_character;
    std::time_t created_at;
    CUser* members[4];
};
std::map<CUser*, TownCarry> town_carries;
const std::time_t kTownCarrySeconds = 30;
const std::size_t kMaximumTownCarries = 64;

bool IsFresh(std::time_t issued_at) {
    const std::time_t now = std::time(0);
    return issued_at > 0 && now >= issued_at &&
        now - issued_at <= kTownCarrySeconds;
}

void PruneTownCarries() {
    for (std::map<CUser*, TownCarry>::iterator it = town_carries.begin();
         it != town_carries.end();) {
        if (!IsFresh(it->second.created_at))
            town_carries.erase(it++);
        else
            ++it;
    }
}

bool SameCohort(CParty* party, const Offer& offer, int state) {
    if (!party || offer.count < 1 || offer.count > 4 ||
        party->get_member_count() != offer.count) return false;
    int seen = 0;
    unsigned int mask = 0;
    for (int seat = 0; seat < 4; ++seat) {
        CUser* const user = party->get_user(seat);
        if (!user) continue;
        if (party->checkValidUser(seat) != 1 || user->GetParty() != party ||
            user->get_state() != state) return false;
        int match = -1;
        for (int i = 0; i < offer.count; ++i) {
            if (offer.members[i].uid == user->GetUID() &&
                offer.members[i].character == user->getCurCharacNo()) match = i;
        }
        if (match < 0 || (mask & (1u << match))) return false;
        mask |= 1u << match;
        ++seen;
    }
    return seen == offer.count;
}

bool CompletedSource(CParty* party, CUser* manager, const Offer& offer) {
    return party && manager && party->getManager() == manager &&
        !offer.prepared && party->get_state() == 1 &&
        (party->GetEPLPState() == 2 || party->GetEPLPState() == 3) &&
        party->battle_field().IsClearDungeon() == 1 &&
        party->battle_field().instance_dungeon_mode() == 0 &&
        party->battle_field().get_dungeon_index() == offer.source &&
        SameCohort(party, offer, 5);
}

bool SameTownCohort(CParty* party, const TownCarry& carry) {
    if (!party || party->get_member_count() != carry.offer.count ||
        (carry.offer.count > 1 && party != carry.origin_party) ||
        !SameCohort(party, carry.offer, 5)) return false;
    unsigned int mask = 0;
    for (int seat = 0; seat < 4; ++seat) {
        CUser* const user = party->get_user(seat);
        if (!user) continue;
        int match = -1;
        for (int i = 0; i < carry.offer.count; ++i)
            if (carry.members[i] == user) match = i;
        if (match < 0 || (mask & (1u << match))) return false;
        mask |= 1u << match;
    }
    return mask == ((1u << carry.offer.count) - 1u);
}
}

void ResetParty(CParty* party) {
    CarryPendingToTown(party);
    offers.erase(party);
}

void PublishOnClear(CParty* party) {
    ResetParty(party);
    if (!party || party->get_state() != 2 ||
        party->battle_field().instance_dungeon_mode() != 0) return;
    CDungeon* const source = party->battle_field().GetDungeon();
    if (!source || !IsManagedSource(source->get_index()) ||
        !source->isSpecialDungeon()) return;
    const int total = source->getLinkedNextSecondValueTotal();
    Offer offer;
    offer.source = source->get_index();
    if (total <= 0 || !SelectRoute(source->getLinkedNextEntries(),
            get_rand_int(total), party->battle_field().get_dungeon_diff(),
            &offer.next, &offer.difficulty)) return;
    CDungeon* const target = G_CDataManager()->find_dungeon(offer.next);
    if (!target || !target->isSpecialDungeon() ||
        std::count(target->getLinkedPreviousDungeonIds().begin(),
                   target->getLinkedPreviousDungeonIds().end(), offer.source) != 1)
        return;
    for (int seat = 0; seat < 4; ++seat) {
        CUser* const user = party->get_user(seat);
        if (!user) continue;
        if (offer.count >= 4 || party->checkValidUser(seat) != 1 ||
            user->get_state() != 5 || user->GetParty() != party) return;
        offer.members[offer.count].uid = user->GetUID();
        offer.members[offer.count++].character = user->getCurCharacNo();
    }
    if (!SameCohort(party, offer, 5)) return;
    PacketGuard packet;
    dungeon::notification::LinkedDungeonInfoNotification info = {
        offer.next, offer.difficulty};
    if (!packet.get() || !dungeon::notification::BuildLinkedDungeonInfoNotification(
            *packet.get(), info)) return;
    offers.insert(std::make_pair(party, offer));
    // The result UI queries nextId while constructing its continue button.
    // Publish before NOTI31, never after the score/card UI has completed.
    party->send_to_party(packet);
    LogManager::logFormat(1, __FILE__, __PRETTY_FUNCTION__, 0,
        "[LINKED_DUNGEON][OFFER] party=%d source=%d next=%d difficulty=%d members=%d",
        party->GetPartyIndex(), offer.source, offer.next, offer.difficulty, offer.count);
}

bool PrepareSelection(CUser* manager) {
    CParty* const party = manager ? manager->GetParty() : 0;
    std::map<CParty*, Offer>::iterator it = offers.find(party);
    if (it == offers.end() || !CompletedSource(party, manager, it->second)) return false;
    Offer offer = it->second;
    // CMD15 (nextId) precedes CMD16 in native sub_1E1D0C0/1E1C4E0.
    // Preserve the original party, normal reset and game_start machinery.
    // No generic bypass of StartGame's captain/area/forbidden-move checks.
    party->gen_timer_key(TIMER_MESSAGE_EPLP_RETURN_VILLAGE);
    party->gen_timer_key(TIMER_MESSAGE_EPLP_COMMAND_WAIT);
    // CMD15 arrived before the town timer: this is the native direct path,
    // not a ReturnToVillage transfer.  battle_data_reset calls ResetParty.
    it->second.pending = false;
    party->battle_data_reset();
    offer.prepared = true;
    offer.pending = false;
    offer.prepared_at = std::time(0);
    offers[party] = offer;
    LogManager::logFormat(1, __FILE__, __PRETTY_FUNCTION__, 0,
        "[LINKED_DUNGEON][PREPARE] party=%d source=%d next=%d captain=%d",
        party->GetPartyIndex(), offer.source, offer.next, manager->getCurCharacNo());
    return true;
}

bool IsAuthorizedSelection(CUser* manager, int dungeon, int difficulty,
                           int selection_mode, int instance_mode) {
    CParty* const party = manager ? manager->GetParty() : 0;
    const std::map<CParty*, Offer>::const_iterator it = offers.find(party);
    return it != offers.end() && it->second.prepared &&
        IsFresh(it->second.prepared_at) &&
        party->getManager() == manager && party->get_state() == 1 &&
        party->GetEPLPState() == 0 && selection_mode == 0 && instance_mode == 0 &&
        it->second.next == dungeon && it->second.difficulty == difficulty &&
        SameCohort(party, it->second, 5);
}

void AbortPreparedSelection(CUser* manager) {
    CParty* const party = manager ? manager->GetParty() : 0;
    const std::map<CParty*, Offer>::const_iterator it = offers.find(party);
    if (it == offers.end() || !it->second.prepared ||
        party->getManager() != manager) return;
    ResetParty(party);
    // A later ordinary admission guard can reject the prepared CMD15.
    // The completed reward state is already retired; use the native town
    // owner instead of leaving a state-3 user trapped in the result screen.
    party->ReturnToVillage();
}

void OnSelectionComplete(CParty* party) { ResetParty(party); }

bool KeepPartyForContinuation(CParty* party, CUser* manager, int command) {
    const std::map<CParty*, Offer>::const_iterator it = offers.find(party);
    return command == 0 && it != offers.end() &&
        CompletedSource(party, manager, it->second);
}

void LogEplpRequest(CParty* party, CUser* manager, int request, int command) {
    std::map<CParty*, Offer>::iterator it = offers.find(party);
    if (it == offers.end() || !party || it->second.request_logs >= 8) return;
    ++it->second.request_logs;
    LogManager::logFormat(1, __FILE__, __PRETTY_FUNCTION__, 0,
        "[LINKED_DUNGEON][EPLP_REQUEST] party=%d source=%d next=%d request=%d command=%d state=%d eplp=%d manager=%d pending=%d",
        party->GetPartyIndex(), it->second.source, it->second.next,
        request, command, party->get_state(), party->GetEPLPState(),
        party->getManager() == manager ? 1 : 0,
        it->second.pending ? 1 : 0);
}

bool MarkContinuation(CParty* party, CUser* manager, int command) {
    if (!KeepPartyForContinuation(party, manager, command)) return false;
    offers.find(party)->second.pending = true;
    return true;
}

static void CarryPendingToTown(CParty* party) {
    const std::map<CParty*, Offer>::const_iterator it = offers.find(party);
    if (it == offers.end() || !party) return;
    CUser* const manager = party->getManager();
    if (it->second.pending && party->GetEPLPState() == 3 &&
        CompletedSource(party, manager, it->second)) {
        PruneTownCarries();
        if (town_carries.size() < kMaximumTownCarries ||
            town_carries.find(manager) != town_carries.end()) {
            TownCarry carry;
            carry.offer = it->second;
            carry.origin_party = party;
            carry.manager = manager;
            carry.manager_uid = manager->GetUID();
            carry.manager_character = manager->getCurCharacNo();
            carry.created_at = std::time(0);
            int count = 0;
            for (int seat = 0; seat < 4; ++seat)
                if (party->get_user(seat))
                    carry.members[count++] = party->get_user(seat);
            if (count == carry.offer.count) {
                town_carries[manager] = carry;
                LogManager::logFormat(1, __FILE__, __PRETTY_FUNCTION__, 0,
                    "[LINKED_DUNGEON][TOWN_CARRY] party=%d source=%d next=%d members=%d",
                    party->GetPartyIndex(), carry.offer.source,
                    carry.offer.next, carry.offer.count);
            }
        }
    }
}

void AttachForNativeSelection(CUser* manager, int dungeon, int difficulty,
                              int selection_mode, int instance_mode) {
    if (!manager) return;
    std::map<CUser*, TownCarry>::iterator it = town_carries.find(manager);
    if (it == town_carries.end()) return;
    const TownCarry carry = it->second;
    town_carries.erase(it);
    CParty* const party = manager->GetParty();
    if (!IsFresh(carry.created_at) ||
        carry.offer.next != dungeon ||
        carry.offer.difficulty != difficulty ||
        selection_mode != 0 || instance_mode != 0 ||
        manager->GetUID() != carry.manager_uid ||
        manager->getCurCharacNo() != carry.manager_character ||
        manager->get_state() != 5 ||
        !party || party->getManager() != manager ||
        party->get_state() != 1 || party->GetEPLPState() != 0 ||
        !SameTownCohort(party, carry)) {
        LogManager::logFormat(1, __FILE__, __PRETTY_FUNCTION__, 0,
            "[LINKED_DUNGEON][TOWN_CARRY_REJECT] next=%d requested=%d difficulty=%d mode=%d/%d",
            carry.offer.next, dungeon, difficulty,
            selection_mode, instance_mode);
        return;
    }
    Offer offer = carry.offer;
    offer.pending = false;
    offer.prepared = true;
    offer.prepared_at = std::time(0);
    offers[party] = offer;
    LogManager::logFormat(1, __FILE__, __PRETTY_FUNCTION__, 0,
        "[LINKED_DUNGEON][TOWN_ATTACH] party=%d source=%d next=%d difficulty=%d members=%d",
        party->GetPartyIndex(), offer.source, offer.next,
        offer.difficulty, offer.count);
}
}
