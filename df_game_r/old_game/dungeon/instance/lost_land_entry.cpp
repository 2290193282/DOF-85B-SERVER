#include "old_game/dungeon/instance/lost_land_entry.h"

#include "infra/log/format/log_manager.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"
#include "old_data/PVF/map/datamanager/dungeon_runtime.h"
#include "old_data/PVF/map/datamanager/map_runtime.h"
#include "old_data/db/dungeon/db_lost_land_entry.h"
#include "old_game/dungeon/instance/lost_land_entry_policy.h"
#include "old_game/dungeon/progress/dungeon_event_progress_notification_protocol.h"
#include "old_game/player/core/cuser.h"
#include "old_game/social/party/party.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <map>
#include <mutex>

namespace lost_land_entry {
namespace {

struct State {
    uint32_t charac_no;
    uint32_t account_id;
    uint32_t session_id;
    uint32_t generation;
    uint32_t load_serial;
    uint32_t load_day_epoch;
    uint32_t initial_load_day_epoch;
    uint32_t earn_serial;
    uint32_t charge_serial;
    uint32_t day_epoch;
    uint32_t pending_run;
    uint32_t charged_run;
    uint32_t last_load;
    uint32_t last_earn;
    uint32_t last_charge;
    uint32_t deferred_used_fatigue;
    int uid;
    bool loaded;
    bool loading;
    bool earning;
    bool pending;
    bool charged;
    CParty* party;
    policy::DailyState daily;
    Message charge;

    State() { std::memset(this, 0, sizeof(*this)); }
};

std::mutex g_mutex;
std::map<CUser*, State> g_states;
std::map<CParty*, uint32_t> g_runs;
uint32_t g_sequence = 0u;

uint32_t Next() {
    if (++g_sequence == 0u) ++g_sequence;
    return g_sequence;
}

int IgnoreStaleReply(const Message& reply, const char* reason) {
    LogManager::logFormat(
        1, __FILE__, "lost_land_entry::Reply", 0,
        "[LOST_LAND_ENTRY_STALE] char=%u op=%u serial=%u generation=%u reason=%s",
        reply.charac_no, reply.operation, reply.serial, reply.generation, reason);
    // InterDispatcher treats nonzero as a fatal session error. A delayed
    // DB ACK is consumed without applying it to the newer session/request.
    return 0;
}

bool ResolveDungeon(uint32_t* dungeon_index) {
    if (!dungeon_index) return false;
    dungeon_runtime::InCountRecord record;
    if (!dungeon_runtime::GetLostLandInCountRecord(&record) ||
        record.dungeon_index <= 0 || record.dungeon_index > 65535 ||
        record.maximum_count != policy::kDisplayedMaximum) {
        return false;
    }
    *dungeon_index = static_cast<uint32_t>(record.dungeon_index);
    return true;
}

bool Identity(CUser* user, const State& state) {
    return user && user->get_state() > 2 && user->getCurCharacR() &&
           user->GetUID() == state.uid &&
           user->getCurCharacNo() == static_cast<int>(state.charac_no) &&
           user->get_acc_id() == static_cast<int>(state.account_id) &&
           user->get_unique_id() == static_cast<int>(state.session_id);
}

bool Token(uint32_t token[4]) {
    FILE* const input = std::fopen("/dev/urandom", "rb");
    if (!input) return false;
    const bool read = std::fread(token, sizeof(uint32_t), 4u, input) == 4u;
    std::fclose(input);
    return read && (token[0] | token[1] | token[2] | token[3]) != 0u;
}

Message Make(CUser* user, const State& state, uint32_t operation) {
    Message message;
    std::memset(&message, 0, sizeof(message));
    message.magic = kMagic;
    message.version = kVersion;
    message.operation = operation;
    message.account_id = state.account_id;
    message.charac_no = state.charac_no;
    message.session_id = state.session_id;
    message.generation = state.generation;
    message.serial = Next();
    message.server_group = user->GetServerGroup();
    message.day_epoch = CurrentDayEpoch();
    (void)ResolveDungeon(&message.dungeon_index);
    return message;
}

unsigned int TotalRemaining(const State& state) {
    return state.loaded && state.day_epoch == CurrentDayEpoch()
               ? policy::TotalRemaining(state.daily)
               : 0u;
}

void Refresh(CUser* user, const State& state) {
    if (!user) return;
    uint32_t dungeon_index = 0u;
    PacketGuard notification;
    if (ResolveDungeon(&dungeon_index) &&
        dungeon_event_progress_notification_protocol::
            BuildDungeonEnterCountInfoNotification(
                notification,
                static_cast<uint16_t>(dungeon_index),
                static_cast<uint8_t>(policy::DisplayedRemaining(state.daily)))) {
        user->Send(notification);
    } else {
        // USERINFO subtype 1 remains the authoritative full-list fallback.
        user->SendNotiPacket(static_cast<CUser::eSendTarget>(1),
                             ENUM_NOTIPACKET_USERINFO, 1);
    }
}

bool BeginEarn(CUser* user, uint32_t used_fatigue) {
    Message message;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        std::map<CUser*, State>::iterator found = g_states.find(user);
        if (found == g_states.end() || !Identity(user, found->second))
            return false;
        State& state = found->second;
        if (!state.loaded || state.day_epoch != CurrentDayEpoch() ||
            state.earning || state.daily.bonus_earned) {
            return false;
        }
        message = Make(user, state, kEarnBonus);
        if (!message.day_epoch || !message.dungeon_index) return false;
        message.used_fatigue = used_fatigue;
        state.earning = true;
        state.earn_serial = message.serial;
        state.last_earn = static_cast<uint32_t>(std::time(0));
    }
    if (Queue(user->GetUID(), message)) return true;
    std::lock_guard<std::mutex> lock(g_mutex);
    State& state = g_states[user];
    if (state.generation == message.generation &&
        state.earn_serial == message.serial) {
        // OnFatigueChanged immediately calls Load after a queue failure.
        // Force that load past the same-day loaded fast path so the DB owner
        // can reconcile the persisted used-fatigue value.
        policy::RecoverEarnQueueFailure(&state);
    }
    return false;
}

}  // namespace

bool IsManaged(int dungeon_index) {
    return dungeon_runtime::IsLostLandDungeon(dungeon_index);
}

void Load(CUser* user) {
    if (!user || user->get_state() <= 2 || !user->getCurCharacR() ||
        user->getCurCharacNo() <= 0 || user->get_acc_id() <= 0) return;
    Message message;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        State& state = g_states[user];
        if (!Identity(user, state)) {
            state = State();
            state.uid = user->GetUID();
            state.charac_no = static_cast<uint32_t>(user->getCurCharacNo());
            state.account_id = static_cast<uint32_t>(user->get_acc_id());
            state.session_id = static_cast<uint32_t>(user->get_unique_id());
            state.generation = Next();
        }
        const uint32_t now = static_cast<uint32_t>(std::time(0));
        const uint32_t current_day = CurrentDayEpoch();
        // Old-day asynchronous work/deferred fatigue is retired immediately.
        // A same-day lost Earn ACK is idempotently reconciled by reloading.
        (void)policy::PrepareAsyncStateForLoad(&state, current_day, now);
        if (state.loading && now - state.last_load < 10u) return;
        if (state.loaded && state.day_epoch == current_day) return;
        message = Make(user, state, kLoad);
        if (!message.day_epoch || !message.dungeon_index) return;
        // Keep the first valid request day until a DB snapshot supplies its
        // own epoch. Retrying across midnight must not relabel the character's
        // still-loaded old fatigue as new-day fatigue on the second retry.
        if (!state.initial_load_day_epoch)
            state.initial_load_day_epoch = message.day_epoch;
        // A live daily rollover may run before every legacy character field
        // has been reset.  Never carry yesterday's used-fatigue value into a
        // newer entry epoch.  A fresh/relogged state has no prior epoch and
        // may safely reconcile a missed 99->100 DB acknowledgement.
        const uint32_t loaded_used_fatigue = static_cast<uint32_t>(
            static_cast<uint16_t>(user->getCurCharacUsedFatigue()));
        message.used_fatigue =
            policy::ReconcileBonusFromLoadedFatigue(
                state.day_epoch ? state.day_epoch : state.initial_load_day_epoch,
                message.day_epoch, loaded_used_fatigue)
                ? loaded_used_fatigue
                : 0u;
        state.loading = true;
        state.loaded = false;
        state.load_serial = message.serial;
        state.load_day_epoch = message.day_epoch;
        state.last_load = now;
    }
    if (!Queue(user->GetUID(), message)) {
        std::lock_guard<std::mutex> lock(g_mutex);
        State& state = g_states[user];
        if (state.generation == message.generation &&
            state.load_serial == message.serial) state.loading = false;
    }
}

void ResetUser(CUser* user) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_states.erase(user);
}

bool GetRemaining(CUser* user, int dungeon_index,
                  int* maximum, int* remaining) {
    if (!IsManaged(dungeon_index)) return false;
    bool reload = false;
    bool resolved = false;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        std::map<CUser*, State>::iterator found = g_states.find(user);
        if (found == g_states.end() || !Identity(user, found->second))
            return false;
        State& state = found->second;
        const uint32_t current_day = CurrentDayEpoch();
        const uint32_t now = static_cast<uint32_t>(std::time(0));
        if (policy::IsEarnRequestExpired(
                state.earning, state.day_epoch, current_day,
                now, state.last_earn)) {
            state.earning = false;
            state.loaded = false;
            reload = true;
        } else if (state.loaded && state.day_epoch == current_day) {
            if (maximum) *maximum = policy::kDisplayedMaximum;
            if (remaining) *remaining = static_cast<int>(
                policy::DisplayedRemaining(state.daily));
            resolved = true;
        }
    }
    if (reload) Load(user);
    return resolved;
}

bool CanEnter(CUser* user, int dungeon_index) {
    if (!IsManaged(dungeon_index)) return true;
    int remaining = 0;
    if (GetRemaining(user, dungeon_index, 0, &remaining))
        return remaining > 0;
    Load(user);
    return false;
}

void OnFatigueChanged(CUser* user, uint32_t before, uint32_t after) {
    if (!user || !policy::CrossesBonusThreshold(before, after)) return;
    if (!BeginEarn(user, after)) {
        Load(user);
        std::lock_guard<std::mutex> lock(g_mutex);
        State& state = g_states[user];
        if (Identity(user, state) && !state.daily.bonus_earned)
            state.deferred_used_fatigue = std::max(state.deferred_used_fatigue,
                                                   after);
    }
}

void BeginRun(CParty* party) {
    if (!party) return;
    std::lock_guard<std::mutex> lock(g_mutex);
    g_runs[party] = Next();
    for (std::map<CUser*, State>::iterator it = g_states.begin();
         it != g_states.end(); ++it) {
        if (it->second.party == party) {
            it->second.pending = false;
            it->second.charged = false;
        }
    }
}

int GateFirstRoom(CParty* party, CUser* user) {
    if (!party || !user) return -1;
    CDungeon* const dungeon = party->battle_field().get_dungeon();
    if (!dungeon || !IsManaged(dungeon->get_index()) ||
        party->battle_field().instance_dungeon_mode() == 1) return 1;
    Message message;
    bool retry = false;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        std::map<CUser*, State>::iterator found = g_states.find(user);
        std::map<CParty*, uint32_t>::iterator run = g_runs.find(party);
        if (found == g_states.end() || run == g_runs.end() ||
            !Identity(user, found->second)) return -1;
        State& state = found->second;
        if (state.party == party && state.charged &&
            state.charged_run == run->second) return 1;
        const uint32_t now = static_cast<uint32_t>(std::time(0));
        if (state.party == party && state.pending &&
            state.pending_run == run->second) {
            if (now - state.last_charge < 2u) return 0;
            message = state.charge;
            retry = true;
        } else {
            if (!state.loaded || state.day_epoch != CurrentDayEpoch() ||
                TotalRemaining(state) == 0u) return -1;
            message = Make(user, state, kCharge);
            if (!message.day_epoch || !message.dungeon_index ||
                !Token(message.token)) return -1;
            state.party = party;
            state.pending_run = run->second;
            state.pending = true;
            state.charged = false;
            state.charge_serial = message.serial;
            state.charge = message;
            state.loading = false;
        }
        state.last_charge = now;
    }
    if (Queue(user->GetUID(), message)) return 0;
    if (retry) return 0;
    std::lock_guard<std::mutex> lock(g_mutex);
    State& state = g_states[user];
    if (state.generation == message.generation &&
        state.charge_serial == message.serial) state.pending = false;
    return -1;
}

void CancelPending(CParty* party) {
    std::lock_guard<std::mutex> lock(g_mutex);
    for (std::map<CUser*, State>::iterator it = g_states.begin();
         it != g_states.end(); ++it) {
        State& state = it->second;
        if (state.party == party && state.pending) {
            LogManager::logFormat(
                1, __FILE__, "lost_land_entry::CancelPending", 0,
                "[LOST_LAND_ENTRY_TIMEOUT] char=%u day=%u no_refund_no_release",
                state.charac_no, state.charge.day_epoch);
            state.pending = false;
            state.loaded = false;
        }
    }
}

int Reply::dispatch_sig(CUser* user, char* payload, int payload_size) {
    if (!user || !payload || payload_size != static_cast<int>(sizeof(Message)))
        return 1;
    Message reply;
    std::memcpy(&reply, payload, sizeof(reply));
    if (reply.magic != kMagic || reply.version != kVersion ||
        (reply.operation != kLoad && reply.operation != kEarnBonus &&
         reply.operation != kCharge) ||
        (reply.result != kSuccess && reply.result != kDatabaseFailure)) {
        return 1;
    }
    const uint32_t reply_token = reply.token[0] | reply.token[1] |
                                 reply.token[2] | reply.token[3];
    if ((reply.operation == kCharge) != (reply_token != 0u)) return 1;
    if (reply.reserved_47 != 0u ||
        !IsManaged(static_cast<int>(reply.dungeon_index))) return 1;
    CParty* continue_party = 0;
    bool fail_entry = false;
    bool refresh = false;
    bool flush_earn = false;
    bool reload_after_failure = false;
    uint32_t deferred_fatigue = 0u;
    State snapshot;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        std::map<CUser*, State>::iterator found = g_states.find(user);
        if (found == g_states.end() || !Identity(user, found->second))
            return IgnoreStaleReply(reply, "session_retired");
        State& state = found->second;
        if (reply.account_id != state.account_id ||
            reply.charac_no != state.charac_no ||
            reply.session_id != state.session_id ||
            reply.generation != state.generation ||
            reply.server_group != user->GetServerGroup())
            return IgnoreStaleReply(reply, "identity_changed");
        const uint32_t current_day = CurrentDayEpoch();
        if (reply.operation == kLoad) {
            if (!state.loading || reply.serial != state.load_serial)
                return IgnoreStaleReply(reply, "load_superseded");
            state.loading = false;
        } else if (reply.operation == kEarnBonus) {
            if (!state.earning || reply.serial != state.earn_serial)
                return IgnoreStaleReply(reply, "earn_superseded");
            state.earning = false;
        } else {
            const std::map<CParty*, uint32_t>::const_iterator run =
                g_runs.find(state.party);
            if (!state.pending || reply.serial != state.charge_serial ||
                run == g_runs.end() || run->second != state.pending_run)
                return IgnoreStaleReply(reply, "charge_superseded");
            if (std::memcmp(reply.token, state.charge.token,
                            sizeof(reply.token)) != 0 ||
                reply.dungeon_index != state.charge.dungeon_index) return 1;
            state.pending = false;
            continue_party = state.party;
            fail_entry = reply.result != kSuccess;
        }
        policy::DailyState daily = {
            reply.free_used, reply.bonus_earned, reply.bonus_used};
        if (reply.result == kSuccess && policy::IsValid(daily) &&
            reply.day_epoch == current_day &&
            reply.day_epoch >= state.day_epoch) {
            if (reply.day_epoch == state.day_epoch) {
                daily.free_used = std::max(daily.free_used,
                                           state.daily.free_used);
                daily.bonus_earned = std::max(daily.bonus_earned,
                                              state.daily.bonus_earned);
                daily.bonus_used = std::max(daily.bonus_used,
                                            state.daily.bonus_used);
            }
            if (!policy::IsValid(daily)) return 1;
            state.daily = daily;
            state.day_epoch = reply.day_epoch;
            state.loaded = true;
            state.charge.dungeon_index = reply.dungeon_index;
            refresh = true;
            if (continue_party) {
                state.charged = true;
                state.charged_run = state.pending_run;
            }
        } else {
            state.loaded = false;
            reload_after_failure = policy::ShouldReloadAfterRejectedReply(
                reply.operation == kLoad, reply.operation == kEarnBonus,
                reply.day_epoch, current_day);
            if (continue_party) {
                state.charged = false;
                fail_entry = true;
            }
        }
        if (state.loaded && !state.daily.bonus_earned &&
            state.deferred_used_fatigue >= policy::kFatigueThreshold &&
            !state.earning) {
            deferred_fatigue = state.deferred_used_fatigue;
            state.deferred_used_fatigue = 0u;
            flush_earn = true;
        } else if (state.loaded && state.daily.bonus_earned) {
            // A Load or Charge reply is equally authoritative proof that a
            // possibly lost Earn ACK committed. Do not carry that request's
            // in-flight bit into the next daily epoch.
            state.earning = false;
            state.earn_serial = 0u;
            state.deferred_used_fatigue = 0u;
        }
        snapshot = state;
    }
    if (refresh) Refresh(user, snapshot);
    if (flush_earn) (void)BeginEarn(user, deferred_fatigue);
    if (reload_after_failure) Load(user);
    if (continue_party && user->GetParty() == continue_party &&
        continue_party->get_state() == 2) {
        const int seat = continue_party->get_party_seatno(user);
        CDungeon* const dungeon = continue_party->battle_field().get_dungeon();
        if (seat >= 0 && seat < 4 && dungeon &&
            IsManaged(dungeon->get_index()) &&
            !continue_party->battle_data().member_start_map_finish_loading(seat)) {
            if (fail_entry)
                continue_party->giveup_game(user, false, false, false);
            else
                continue_party->finish_loading(user);
        }
    }
    return 0;
}

}  // namespace lost_land_entry
