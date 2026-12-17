#include "old_game/dungeon/raid/raid_phase_result_service.h"

#include <climits>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <time.h>
#include <vector>

#include "common/manager/global_lifecycle.h"
#include "core/config/env/environment.h"
#include "infra/log/format/trace.h"
#include "infra/network/packet/packet_guard.h"
#include "old_data/PVF/map/datamanager/map_runtime.h"
#include "old_game/dungeon/raid/raid_definition_catalog.h"
#include "old_game/dungeon/raid/raid_manager.h"
#include "old_game/dungeon/raid/raid_phase_runtime_store.h"
#include "old_game/dungeon/raid/raid_phase_reward_plan.h"
#include "old_game/dungeon/raid/raid_phase_reward_delivery.h"
#include "old_game/dungeon/raid/raid_inventory_reward.h"
#include "old_game/dungeon/raid/raid_reward_packet_protocol.h"
#include "old_game/dungeon/raid/raid_state_notification_protocol.h"
#include "old_game/dungeon/raid/raid_timer_notification_lifecycle.h"
#include "old_game/player/core/cuser.h"
#include "old_game/social/party/party.h"
#include "old_game/world/region/game_world.h"

namespace raid {
namespace {
typedef raid_phase_reward_delivery::Message Delivery;
// Native 0x5752C0 destroys an existing value before std::map::insert; a
// duplicate key therefore leaves NULL, not an updated reward. Types 0/1
// share category 0. Card position is NOT part of this key.
typedef std::pair<int, std::pair<uint16_t, uint32_t> > RewardViewKey;
// Current CN12/PVF sequence: title 800ms + time 700ms + numeric rolls
// 500/200ms + rank 1100ms, then the native 2000ms slot introduction and
// 2000ms selection clock (55C7A0/55B700/55B620/55B3E0/558340).
// Round 7.3s up to 9s for frame dispatch + our second-resolution tick.
// The native 50s animation fail-safe is NOT the normal selection duration.
// Keep this server-owned: no private CMD661 operation or client hook.
const uint64_t kPartyAutoSelectSeconds = 9u;
const uint64_t kPartyRevealSeconds = 3u;

struct Participant {
    Participant() : clears(0), party(0), uid(0), reply_uid(-1), server_group(-1), pcroom(false),
        planned(false), delivered(false), reserved(false), next_attempt(0), selected(-1), operations(0),
        movie_finished(false), movie_finished_at(0), ui_opened_at(0), ui_ready_at(0), party_sent_at(0), squad_sent_at(0),
        published_rows(), plan(), delivery() {}
    int clears;
    int party;
    uint16_t uid;
    int reply_uid;
    int server_group;
    bool pcroom;
    bool planned;
    bool delivered;
    bool reserved;
    uint64_t next_attempt;
    int selected;
    unsigned operations;
    bool movie_finished;
    uint64_t movie_finished_at;
    uint64_t ui_opened_at;
    uint64_t ui_ready_at;
    uint64_t party_sent_at;
    uint64_t squad_sent_at;
    // Receiver-local, phase-local native cache ledger. 600 and states 3/4/5
    // do not clear the client reward model, so Replay must retain this set.
    std::set<RewardViewKey> published_rows;
    RaidPhaseRewardPlan plan;
    Delivery delivery;
};

struct PhaseResult {
    PhaseResult() : deaths(0), start(0), finished(0), presented(0), cards_at(0),
        squad_at(0), rank(-1), frozen(false), movie_done(false), complete(false), timeout_sent(false), token(), members() {}
    int deaths;
    uint64_t start;
    uint64_t finished;
    uint64_t presented;
    uint64_t cards_at;
    uint64_t squad_at;
    int rank;
    bool frozen;
    bool movie_done;
    bool complete;
    bool timeout_sent;
    uint32_t token[4];
    std::map<RaidUserIdentity, Participant> members;
};
typedef std::pair<int32_t, int32_t> ResultKey;
std::map<ResultKey, PhaseResult> g_results;

RaidUserIdentity Identity(CUser* user) {
    return user ? RaidUserIdentity(user->get_acc_id(), user->get_charac_no(-1)) : RaidUserIdentity();
}
CUser* Resolve(const RaidUserIdentity& identity) {
    GameWorld* const world = G_GameWorld();
    CUser* const user = world ? world->find_user_from_world_byaccid(identity.account_id) : 0;
    return user && Identity(user) == identity ? user : 0;
}
void State(CUser* user, int state, int phase) {
    PacketGuard packet;
    if (user && packet.get() && BuildRaidStateNotification(*packet.get(), state, phase)) user->Send(packet);
}
void Message(CUser* user, const char* text) {
    PacketGuard packet;
    if (user && packet.get() && BuildRaidMessageNotification(*packet.get(), 0, text, std::strlen(text))) user->Send(packet);
}
bool NewToken(uint32_t* token) {
    FILE* const source = std::fopen("/dev/urandom", "rb");
    if (!source) return false;
    const bool read = std::fread(token, sizeof(uint32_t), 4u, source) == 4u;
    std::fclose(source);
    return read && (token[0] || token[1] || token[2] || token[3]);
}
void TrackStart(PhaseResult& result, const RaidPhaseRuntimeSnapshot& phase) {
    if (result.start || phase.lifecycle != RAID_PHASE_RUNNING) return;
    RaidDefinition definition;
    if (CopyRaidDefinition(phase.raid_config_index, &definition) && phase.phase_index >= 0 &&
        static_cast<size_t>(phase.phase_index) < definition.script.phase_time_over_values.size()) {
        const int duration = definition.script.phase_time_over_values[phase.phase_index];
        if (duration > 0 && phase.phase_deadline_seconds >= static_cast<uint64_t>(duration))
            result.start = phase.phase_deadline_seconds - duration;
    }
}
int Elapsed(const PhaseResult& result) {
    return result.finished >= result.start && result.start && result.finished - result.start <= INT_MAX
        ? static_cast<int>(result.finished - result.start) : 0;
}
bool SameRaid(CUser* user, int raid_id) {
    return user && GetRaidManager().GetActiveRaidId(Identity(user)) == raid_id;
}
void ReturnToWaitingRoom(const RaidRuntimeSnapshot& raid) {
    std::set<CParty*> returned;
    for (size_t i = 0; i < raid.members.size(); ++i) {
        CUser* const user = Resolve(raid.members[i].identity);
        if (!SameRaid(user, raid.raid_id) || user->get_state() != 5) continue;
        CParty* const party = user->GetParty();
        if (!party || !returned.insert(party).second) continue;
        const CDungeon* const dungeon = party->battle_field().get_dungeon();
        if (dungeon && dungeon->isRaidDungeon()) {
            if (party->GetEPLPState() == 2) party->ReturnToVillage();
            else party->giveup_game(user, false, false, true);
        }
    }
}
bool Freeze(PhaseResult& result, const RaidRuntimeSnapshot& raid,
            const RaidPhaseRuntimeSnapshot& phase, uint64_t now) {
    if (result.frozen) return true;
    if (phase.phase_index < 0 || phase.phase_index > 1 || !result.start) return false;
    PhaseResult& staged = result;
    if (!(staged.token[0] || staged.token[1] || staged.token[2] || staged.token[3])) {
        if (!NewToken(staged.token)) return false;
        // Freeze the current Raid roster, not recycled ordinary party slots.
        for (std::map<RaidUserIdentity, Participant>::iterator it = staged.members.begin(); it != staged.members.end();) {
            const RaidMember* current = 0;
            for (size_t j = 0; j < raid.members.size(); ++j)
                if (raid.members[j].identity == it->first) { current = &raid.members[j]; break; }
            if (!current) { staged.members.erase(it++); continue; }
            it->second.party = current->party_group ? current->party_group : -it->first.character_id;
            it->second.uid = current->user_id;
            ++it;
        }
    }
    if (!staged.finished) staged.finished = phase.current_time_seconds;
    RaidDefinition definition;
    if (!CopyRaidDefinition(raid.raid_config_index, &definition) ||
        !ResolveRaidPhaseRewardRank(definition.script.phases[phase.phase_index], staged.deaths, &staged.rank)) return false;
    for (std::map<RaidUserIdentity, Participant>::iterator it = staged.members.begin();
         it != staged.members.end(); ++it) {
        Participant& member = it->second;
        if (member.clears < 1 || member.planned) continue;
        RaidPhaseRewardPlanRequest request;
        request.raid_config_index = raid.raid_config_index;
        request.phase_index = phase.phase_index;
        request.completed_clear_count = member.clears;
        request.phase_death_count = staged.deaths;
        request.pcroom = member.pcroom;
        if (!BuildRaidPhaseRewardPlan(request, &member.plan)) return false;
        std::memset(&member.delivery, 0, sizeof(member.delivery));
        Delivery& delivery = member.delivery;
        delivery.account_id = it->first.account_id;
        delivery.charac_no = it->first.character_id;
        std::memcpy(delivery.grant_token, staged.token, sizeof(staged.token));
        delivery.server_group = member.server_group;
        delivery.reply_user_idx = member.reply_uid;
        delivery.operation = raid_phase_reward_delivery::kOperationDeliver;
        delivery.phase = static_cast<uint8_t>(phase.phase_index);
        delivery.entry_count = static_cast<uint8_t>(member.plan.count);
        delivery.reserved[0] = 1; // new direct-bag receipt owner, not legacy mail
        for (size_t j = 0; j < member.plan.count; ++j) {
            const RaidPhaseRewardPlanEntry& reward = member.plan.entries[j];
            if (reward.rare_flag > UCHAR_MAX) return false;
            delivery.entries[j].kind = static_cast<uint8_t>(reward.kind);
            delivery.entries[j].rare = static_cast<uint8_t>(reward.rare_flag);
            if (reward.is_gold) delivery.entries[j].gold = reward.quantity;
            else delivery.entries[j].item = reward.item;
        }
        member.planned = true;
    }
    staged.frozen = true;
    LogManager::logFormat(1, "raid_phase_result", "Freeze", 0,
        "[RAID_PHASE_RESULT] raid=%d phase=%d elapsed=%d deaths=%d rank=%d eligible=%u",
        raid.raid_id, phase.phase_index, Elapsed(result), result.deaths, result.rank,
        static_cast<unsigned>(result.members.size()));
    (void)now;
    return true;
}
const RaidPhaseRewardPlanEntry* Reward(const Participant& member, int kind) {
    for (size_t i = 0; i < member.plan.count; ++i)
        if (member.plan.entries[i].kind == kind) return &member.plan.entries[i];
    return 0;
}
bool SendList(CUser* user, int type, const std::vector<raid_reward_protocol::RaidRewardListEntry>& entries,
              Participant& receiver) {
    if (!user || entries.empty()) return false;
    const int category = type < 2 ? 0 : type - 1;
    std::vector<raid_reward_protocol::RaidRewardListEntry> delta;
    std::set<RewardViewKey> staged(receiver.published_rows);
    for (size_t i = 0; i < entries.size(); ++i) {
        const raid_reward_protocol::RaidRewardListEntry& row = entries[i];
        const RewardViewKey key(category, std::make_pair(row.member_key, static_cast<uint32_t>(row.value_07)));
        if (staged.insert(key).second) delta.push_back(row);
    }
    if (delta.empty()) return false;
    PacketGuard packet;
    if (!packet.get() || !raid_reward_protocol::BuildRaidRewardListNotification(
        *packet.get(), type, &delta[0], delta.size())) return false;
    // Record before attempting transport. A failed/ambiguous write must not
    // cause a destructive same-cache replay; TCP owns retransmission.
    receiver.published_rows.swap(staged);
    const int sent = user->Send(packet);
    if (type < 3) receiver.party_sent_at = static_cast<uint64_t>(time(0));
    LogManager::logFormat(1, "raid_party_cards", "SendList", 0,
        "[RAID_CARD_VIEW] recipient=%d type=%d rows=%u sent=%d",
        user->GetUID(), type, static_cast<unsigned>(delta.size()), sent);
    return true;
}
raid_reward_protocol::RaidRewardListEntry Row(const Participant& member,
    const RaidPhaseRewardPlanEntry& reward, int card, bool revealed, bool squad) {
    (void)squad;
    raid_reward_protocol::RaidRewardListEntry row = {};
    row.member_key = member.uid;
    row.card_index = static_cast<uint8_t>(card);
    row.value_03 = reward.rare_flag; // PVF special/highlight flag, not a reveal bit.
    row.value_07 = revealed ? reward.item_id : reward.container_item_id;
    row.value_0b = revealed ? reward.quantity : (reward.is_gold ? reward.quantity : 1u);
    return row;
}
void PartyCards(CUser* recipient, const PhaseResult& result, Participant& receiver, bool revealed) {
    if (!revealed || !receiver.ui_ready_at || receiver.squad_sent_at) return;
    for (int kind = RAID_PHASE_REWARD_GOLD; kind <= RAID_PHASE_REWARD_PCROOM_CARD; ++kind) {
        std::vector<raid_reward_protocol::RaidRewardListEntry> rows;
        for (std::map<RaidUserIdentity, Participant>::const_iterator it = result.members.begin();
             it != result.members.end(); ++it) {
            const Participant& member = it->second;
            if (member.party != receiver.party || !member.delivered) continue;
            const RaidPhaseRewardPlanEntry* reward = Reward(member, kind);
            if (!reward) continue;
            if (revealed) {
                if (member.selected < 0 || !(member.operations & (1u << kind))) continue;
                rows.push_back(Row(member, *reward, member.selected, true, false));
            }
        }
        SendList(recipient, kind, rows, receiver);
    }
}
bool SquadCards(CUser* user, const PhaseResult& result, Participant& receiver) {
    std::vector<raid_reward_protocol::RaidRewardListEntry> rows;
    for (std::map<RaidUserIdentity, Participant>::const_iterator it = result.members.begin();
         it != result.members.end(); ++it) {
        const Participant& member = it->second;
        const RaidPhaseRewardPlanEntry* reward = Reward(member, RAID_PHASE_REWARD_SQUAD_ITEM);
        if (reward && member.delivered) rows.push_back(Row(member, *reward, 1, true, true));
    }
    return SendList(user, 3, rows, receiver);
}
void ResultMovie(CUser* user, const PhaseResult& result, int phase, bool failed) {
    PacketGuard packet;
    if (packet.get() && raid_reward_protocol::BuildRaidResultNotification(*packet.get(),
        failed ? 1 : 0, phase, Elapsed(result), result.deaths, result.rank + 2)) {
        user->Send(packet);
        State(user, failed ? 6 : 3, phase);
    }
}
bool AllDelivered(const PhaseResult& result) {
    for (std::map<RaidUserIdentity, Participant>::const_iterator it = result.members.begin();
         it != result.members.end(); ++it) if (it->second.planned && !it->second.delivered &&
             !(it->second.reserved && !Resolve(it->first))) return false;
    return true;
}
void DriveDeliveries(PhaseResult& result, uint64_t now) {
    if (!result.frozen) return;
    for (std::map<RaidUserIdentity, Participant>::iterator it = result.members.begin();
         it != result.members.end(); ++it) {
        Participant& member = it->second;
        if (!member.planned || member.delivered || now < member.next_attempt) continue;
        CUser* const user = Resolve(it->first);
        if (user) member.delivery.reply_user_idx = user->GetUID();
        if (raid_inventory_reward::QueuePlan(member.delivery)) member.next_attempt = now + 15u;
        else member.next_attempt = now + 3u;
    }
}
bool AllSelected(const PhaseResult& result) {
    for (std::map<RaidUserIdentity, Participant>::const_iterator it = result.members.begin();
         it != result.members.end(); ++it) {
        const unsigned required = it->second.pcroom ? 7u : 3u;
        if (it->second.planned && (it->second.operations & required) != required) return false;
    }
    return true;
}
int AvailableCard(const PhaseResult& result, const Participant& member, int requested) {
    bool taken[4] = {};
    for (std::map<RaidUserIdentity, Participant>::const_iterator it = result.members.begin();
         it != result.members.end(); ++it) {
        if (&it->second != &member && it->second.party == member.party && it->second.selected >= 0)
            taken[it->second.selected] = true;
    }
    if (requested >= 0 && requested < 4) return taken[requested] ? -1 : requested;
    for (int i = 0; i < 4; ++i) if (!taken[i]) return i;
    return -1;
}
void BroadcastCards(const RaidRuntimeSnapshot& raid, PhaseResult& result, bool revealed, bool squad) {
    for (size_t i = 0; i < raid.members.size(); ++i) {
        const std::map<RaidUserIdentity, Participant>::iterator participant = result.members.find(raid.members[i].identity);
        CUser* const user = Resolve(raid.members[i].identity);
        if (!SameRaid(user, raid.raid_id) || participant == result.members.end() || !participant->second.delivered) continue;
        if (squad) {
            Participant& receiver = participant->second;
            const uint64_t now = static_cast<uint64_t>(time(0));
            if (!receiver.squad_sent_at && receiver.party_sent_at &&
                now >= receiver.party_sent_at + kPartyRevealSeconds &&
                SquadCards(user, result, receiver)) receiver.squad_sent_at = now;
        }
        else PartyCards(user, result, participant->second, revealed);
    }
}
PhaseResult* CurrentResult(CUser* user, RaidRuntimeSnapshot* raid) {
    if (!user || !GetRaidManager().GetSnapshot(Identity(user), raid)) return 0;
    RaidPhaseRuntimeSnapshot phase;
    if (!GetRaidPhaseRuntimeSnapshot(raid->raid_id, &phase)) return 0;
    std::map<ResultKey, PhaseResult>::iterator found = g_results.find(ResultKey(raid->raid_id, phase.phase_index));
    return found != g_results.end() && found->second.frozen ? &found->second : 0;
}
}  // namespace

void RecordRaidPhaseClear(CParty* party, const RaidRuntimeSnapshot& raid,
                          const RaidPhaseRuntimeSnapshot& before) {
    if (!party || before.lifecycle != RAID_PHASE_RUNNING || before.phase_index < 0) return;
    PhaseResult& result = g_results[ResultKey(raid.raid_id, before.phase_index)];
    TrackStart(result, before);
    if (result.frozen) return;
    result.finished = static_cast<uint64_t>(time(0));
    for (int seat = 0; seat < 4; ++seat) {
        CUser* const user = party->get_user(seat);
        if (!SameRaid(user, raid.raid_id) || user->get_state() != 5) continue;
        Participant& member = result.members[Identity(user)];
        if (member.clears < INT_MAX) ++member.clears;
        member.party = party->GetPartyIndex();
        member.uid = static_cast<uint16_t>(user->get_unique_id());
        member.reply_uid = user->GetUID();
        member.server_group = user->GetServerGroup();
        member.pcroom = user->IsPCRoomUser() != 0;
    }
}

void RecordRaidPhaseDeath(CParty* party, CUser* user) {
    if (!party || !user) return;
    const CDungeon* const dungeon = party->battle_field().get_dungeon();
    RaidRuntimeSnapshot raid;
    RaidPhaseRuntimeSnapshot phase;
    if (!dungeon || !dungeon->isRaidDungeon() ||
        !GetRaidManager().GetSnapshot(Identity(user), &raid) ||
        !GetRaidPhaseRuntimeSnapshot(raid.raid_id, &phase) || phase.lifecycle != RAID_PHASE_RUNNING) return;
    PhaseResult& result = g_results[ResultKey(raid.raid_id, phase.phase_index)];
    TrackStart(result, phase);
    if (!result.frozen && result.deaths < INT_MAX) ++result.deaths;
}

void ProcessRaidPhaseResult(const RaidRuntimeSnapshot& raid,
                            const RaidPhaseRuntimeSnapshot& phase, uint64_t now) {
    if (phase.phase_index < 0) return;
    PhaseResult& result = g_results[ResultKey(raid.raid_id, phase.phase_index)];
    TrackStart(result, phase);
    if (phase.lifecycle == RAID_PHASE_RUNNING || phase.lifecycle == RAID_PHASE_CREATED) return;
    if (phase.lifecycle == RAID_PHASE_TIMED_OUT) {
        if (!result.timeout_sent) {
            ReturnToWaitingRoom(raid);
            if (!result.frozen) result.finished = now;
            for (size_t i = 0; i < raid.members.size(); ++i) {
                CUser* const user = Resolve(raid.members[i].identity);
                if (SameRaid(user, raid.raid_id)) ResultMovie(user, result, phase.phase_index, true);
            }
            result.complete = true;
            result.timeout_sent = true;
        }
        return;
    }
    if (!Freeze(result, raid, phase, now)) return;
    if (!result.presented) {
        ReturnToWaitingRoom(raid);
        for (size_t i = 0; i < raid.members.size(); ++i) {
            CUser* const user = Resolve(raid.members[i].identity);
            if (!SameRaid(user, raid.raid_id)) continue;
            if (result.members.find(raid.members[i].identity) != result.members.end())
                ResultMovie(user, result, phase.phase_index, false);
            else Message(user, "Raid phase cleared. No reward: no dungeon clear in this phase.");
        }
        result.presented = now;
    }
    DriveDeliveries(result, now);
    if (result.complete) return;
    if (!AllDelivered(result)) return;
    if (!result.cards_at && (result.movie_done || now >= result.presented + 8u)) {
        result.cards_at = now;
        for (size_t i = 0; i < raid.members.size(); ++i) {
            CUser* const user = Resolve(raid.members[i].identity);
            std::map<RaidUserIdentity, Participant>::iterator member = result.members.find(raid.members[i].identity);
            if (SameRaid(user, raid.raid_id) && member != result.members.end()) {
                State(user, 4, phase.phase_index);
                member->second.ui_opened_at = now;
            }
        }
        BroadcastCards(raid, result, false, false);
    }
    if (!result.cards_at) return;
    // State 4 starts the native stats drawer, not the 2s card clock. Use the
    // verified complete presentation budget, separately for every receiver.
    // A late original movie-complete acknowledgement delays ONLY its owner;
    // a reconnect must not inherit the original raid-wide expired deadline.
    for (std::map<RaidUserIdentity, Participant>::iterator it = result.members.begin();
         it != result.members.end(); ++it) {
        Participant& member = it->second;
        if (!member.planned) continue;
        uint64_t opened = member.ui_opened_at ? member.ui_opened_at : result.cards_at;
        if (member.movie_finished_at > opened) opened = member.movie_finished_at;
        if (now < opened + kPartyAutoSelectSeconds) continue;
        if (!member.ui_ready_at && member.ui_opened_at && SameRaid(Resolve(it->first), raid.raid_id))
            member.ui_ready_at = now;
        const unsigned required = member.pcroom ? 7u : 3u;
        if ((member.operations & required) != required) {
            if (member.selected < 0) member.selected = AvailableCard(result, member, -1);
            if (member.selected >= 0) {
                member.operations |= required;
                LogManager::logFormat(1, "raid_party_cards", "AutoSelect", 0,
                    "[RAID_CARD_AUTO] raid=%d phase=%d uid=%d card=%d mask=%u source=server_deadline",
                    raid.raid_id, phase.phase_index, member.reply_uid, member.selected, member.operations);
            }
        }
    }
    // Replay only previously unpublished keys to newly-ready receivers.
    BroadcastCards(raid, result, true, false);
    if (AllSelected(result)) {
        BroadcastCards(raid, result, true, true);
    }
    bool views_complete = AllSelected(result);
    for (std::map<RaidUserIdentity, Participant>::const_iterator it = result.members.begin();
         views_complete && it != result.members.end(); ++it) {
        if (SameRaid(Resolve(it->first), raid.raid_id) &&
            (!it->second.squad_sent_at || now < it->second.squad_sent_at + 5u)) views_complete = false;
    }
    if (!result.complete && views_complete) {
        result.squad_at = now;
        for (size_t i = 0; i < raid.members.size(); ++i) {
            CUser* const user = Resolve(raid.members[i].identity);
            if (!SameRaid(user, raid.raid_id)) continue;
            State(user, phase.lifecycle == RAID_PHASE_BREAK ? 5 : 6, phase.phase_index);
            RaidTimerNotificationBatch timers;
            if (BuildRaidTimerNotificationBatch(phase, now, &timers))
                for (size_t j = 0; j < timers.size(); ++j) user->Send(*timers.packet(j));
        }
        result.complete = true;
    }
}

bool IsRaidPhaseResultComplete(int32_t raid_id, int32_t phase_index) {
    const std::map<ResultKey, PhaseResult>::const_iterator found = g_results.find(ResultKey(raid_id, phase_index));
    return found != g_results.end() && found->second.complete;
}

bool HandleRaidRewardSelection(CUser* user, uint8_t operation, uint8_t card) {
    if (operation > 2u || card > 3u) return false;
    RaidRuntimeSnapshot raid;
    PhaseResult* const result = CurrentResult(user, &raid);
    if (!result || !result->cards_at) return false;
    std::map<RaidUserIdentity, Participant>::iterator found = result->members.find(Identity(user));
    if (found == result->members.end() || !found->second.delivered ||
        (operation == 2u && !found->second.pcroom)) return false;
    Participant& member = found->second;
    if (member.selected >= 0 && member.selected != card) return false;
    if (result->complete && (member.operations & (1u << operation))) return true;
    if (result->complete) return false;
    if (!member.ui_ready_at) member.ui_ready_at = static_cast<uint64_t>(time(0));
    if (member.selected < 0) member.selected = AvailableCard(*result, member, card);
    if (member.selected < 0) return false;
    member.operations |= 1u << operation;
    LogManager::logFormat(1, "raid_party_cards", "Select", 0,
        "[RAID_CARD_SELECT] raid=%d uid=%d operation=%u card=%u mask=%u",
        raid.raid_id, user->GetUID(), static_cast<unsigned>(operation), static_cast<unsigned>(card), member.operations);
    BroadcastCards(raid, *result, true, false);
    return true;
}

bool HandleRaidResultMovie(CUser* user, uint8_t state) {
    if (state > 1u) return false;
    RaidRuntimeSnapshot raid;
    PhaseResult* const result = CurrentResult(user, &raid);
    if (!result || !result->presented) return false;
    if (state == 1u) {
        std::map<RaidUserIdentity, Participant>::iterator finished = result->members.find(Identity(user));
        if (finished != result->members.end() && !finished->second.movie_finished) {
            finished->second.movie_finished = true;
            finished->second.movie_finished_at = static_cast<uint64_t>(time(0));
        }
        bool all_finished = true;
        for (std::map<RaidUserIdentity, Participant>::const_iterator it = result->members.begin();
             it != result->members.end(); ++it)
            if (SameRaid(Resolve(it->first), raid.raid_id) && !it->second.movie_finished) all_finished = false;
        result->movie_done = all_finished;
    }
    PacketGuard packet;
    if (packet.get() && raid_reward_protocol::BuildRaidMovieSkipNotification(*packet.get())) user->Send(packet);
    return true;
}

void OnPhaseRewardReserved(const Delivery& delivery) {
    const RaidUserIdentity identity(delivery.account_id, delivery.charac_no);
    for (std::map<ResultKey, PhaseResult>::iterator flow=g_results.begin(); flow!=g_results.end(); ++flow) {
        if (flow->first.second!=delivery.phase || std::memcmp(flow->second.token,delivery.grant_token,16)) continue;
        std::map<RaidUserIdentity,Participant>::iterator found=flow->second.members.find(identity);
        if (found!=flow->second.members.end() && found->second.planned &&
            found->second.delivery.server_group==delivery.server_group && found->second.delivery.entry_count==delivery.entry_count &&
            !std::memcmp(found->second.delivery.entries,delivery.entries,sizeof(delivery.entries))) found->second.reserved=true;
    }
}

void OnPhaseRewardDelivery(CUser* user, const Delivery& delivery) {
    if (delivery.operation != raid_phase_reward_delivery::kOperationDeliver ||
        (delivery.result != raid_phase_reward_delivery::kResultSuccess &&
         delivery.result != raid_phase_reward_delivery::kResultAlreadyDelivered)) return;
    const RaidUserIdentity identity(delivery.account_id, delivery.charac_no);
    if (user && !(Identity(user) == identity)) return;
    for (std::map<ResultKey, PhaseResult>::iterator flow = g_results.begin(); flow != g_results.end(); ++flow) {
        if (flow->first.second != delivery.phase ||
            std::memcmp(flow->second.token, delivery.grant_token, sizeof(delivery.grant_token)) != 0) continue;
        std::map<RaidUserIdentity, Participant>::iterator found = flow->second.members.find(identity);
        if (found == flow->second.members.end() || !found->second.planned) return;
        Participant& member = found->second;
        if (member.delivery.server_group != delivery.server_group || member.delivery.entry_count != delivery.entry_count ||
            std::memcmp(member.delivery.entries, delivery.entries, sizeof(delivery.entries)) != 0 ||
            delivery.delivered_mask != ((1u << delivery.entry_count) - 1u)) return;
        if (member.delivered) return;
        member.delivered = true;
        CUser* const current = Resolve(identity);
        if (current && current->GetServerGroup() == delivery.server_group)
            Message(current, delivery.reserved[0] == 1
                ? (delivery.reserved[2] ? "Raid rewards received. Inventory/gold capacity overflow was mailed."
                                        : "Raid phase rewards have been added to your inventory.")
                : "Raid phase rewards have been delivered by mail.");
        return;
    }
}

void ReplayRaidPhaseResult(CUser* user) {
    RaidRuntimeSnapshot raid;
    PhaseResult* const result = CurrentResult(user, &raid);
    if (!result) return;
    RaidPhaseRuntimeSnapshot phase;
    if (!GetRaidPhaseRuntimeSnapshot(raid.raid_id, &phase)) return;
    if (phase.lifecycle == RAID_PHASE_TIMED_OUT) {
        ResultMovie(user, *result, phase.phase_index, true);
        return;
    }
    std::map<RaidUserIdentity, Participant>::iterator found = result->members.find(Identity(user));
    if (found != result->members.end()) {
        Participant& receiver = found->second;
        const bool new_session = receiver.reply_uid != user->GetUID();
        receiver.uid = static_cast<uint16_t>(user->get_unique_id());
        receiver.reply_uid = user->GetUID();
        if (!result->complete) {
            // A replay is not a new reward. For a new transport explicitly
            // reset the native reward model before establishing a fresh
            // ledger, instead of assuming reconnect/NOTI600 clears it.
            // State 0 does not rebuild live slots: still wait for this
            // receiver's manual 661 or its own presentation deadline before
            // projection. A different user's click never marks it ready.
            if (new_session) {
                State(user, 0, phase.phase_index);
                receiver.published_rows.clear();
                receiver.ui_ready_at = 0;
                receiver.party_sent_at = 0;
                receiver.squad_sent_at = 0;
                receiver.movie_finished = false;
                receiver.movie_finished_at = 0;
            }
            ResultMovie(user, *result, phase.phase_index, false);
            if (result->cards_at && receiver.delivered) {
                State(user, 4, phase.phase_index);
                if (new_session || !receiver.ui_opened_at)
                    receiver.ui_opened_at = static_cast<uint64_t>(time(0));
                // Do not replay NOTI599 here: existing rows survive a
                // same-session replay, and a new session is not yet ready.
            }
            return;
        }
    }
    State(user, phase.lifecycle == RAID_PHASE_BREAK ? 5 : 6, phase.phase_index);
}

void TickRaidPhaseDeliveries(uint64_t now) {
    std::vector<RaidRuntimeSnapshot> active;
    const size_t copied = GetRaidManager().GetAllSnapshots(&active);
    const bool can_prune = copied == GetRaidManager().GetRaidCount();
    std::set<int32_t> active_ids;
    for (size_t i = 0; i < active.size(); ++i) active_ids.insert(active[i].raid_id);
    for (std::map<ResultKey, PhaseResult>::iterator it = g_results.begin(); it != g_results.end();) {
        DriveDeliveries(it->second, now);
        if (can_prune && !active_ids.count(it->first.first) &&
            (!it->second.frozen || AllDelivered(it->second))) g_results.erase(it++);
        else ++it;
    }
}
}  // namespace raid
