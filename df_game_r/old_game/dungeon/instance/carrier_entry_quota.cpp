#include "old_game/dungeon/instance/carrier_entry_quota.h"
#include "old_data/db/dungeon/db_carrier_entry_quota.h"
#include "old_data/PVF/map/datamanager/dungeon_runtime.h"
#include "old_data/PVF/map/datamanager/map_runtime.h"
#include "old_game/player/core/cuser.h"
#include "old_game/social/party/party.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/log/format/log_manager.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <map>
#include <mutex>
#include <vector>

namespace carrier_entry_quota {
namespace {
struct State {
    uint32_t charac_no, account_id, session_id, generation, load_serial, charge_serial;
    uint32_t epoch, charged_run, pending_run, last_load, last_charge;
    int uid;
    bool loaded, loading, pending, charged;
    CParty* party;
    Message charge;
    Row rows[kRowCount];
    State() { std::memset(this, 0, sizeof(*this)); }
};
std::mutex mutex;
std::map<CUser*, State> states;
std::map<CParty*, uint32_t> runs;
uint32_t sequence = 0u;

uint32_t Next() { if (++sequence == 0u) ++sequence; return sequence; }
bool Identity(CUser* user, const State& state) {
    return user && user->get_state() > 2 && user->getCurCharacR() && user->GetUID() == state.uid &&
        user->getCurCharacNo() == static_cast<int>(state.charac_no) &&
        user->get_acc_id() == static_cast<int>(state.account_id) &&
        user->get_unique_id() == static_cast<int>(state.session_id);
}
bool Records(Message* message) {
    std::vector<dungeon_runtime::InCountRecord> records;
    if (!message || !dungeon_runtime::GetDailyEntryQuotaRecords(&records) ||
        records.empty() || records.size() > kRowCount) return false;
    std::memset(message->rows, 0, sizeof(message->rows));
    for (unsigned int i = 0; i < records.size(); ++i) {
        message->rows[i].dungeon_index = records[i].dungeon_index;
        message->rows[i].maximum = records[i].maximum_count;
        message->rows[i].used = 0u;
    }
    return true;
}
bool Token(uint32_t token[4]) {
    // No PID/timestamp-only token: retries and server restarts must not alias
    // a retained entry journal row. Failure to obtain entropy is fail-closed.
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
    message.epoch = CurrentEpoch();
    return message;
}
bool FindRemaining(const State& state, int dungeon, int* maximum, int* remaining) {
    if (!state.loaded || state.epoch != CurrentEpoch()) return false;
    Message current;
    std::memset(&current, 0, sizeof(current));
    if (!Records(&current)) return false;
    for (unsigned int i = 0; i < kRowCount; ++i) {
        if (state.rows[i].dungeon_index != static_cast<uint32_t>(dungeon)) continue;
        if (state.rows[i].dungeon_index != current.rows[i].dungeon_index ||
            state.rows[i].maximum != current.rows[i].maximum) return false;
        if (maximum) *maximum = state.rows[i].maximum;
        if (remaining) *remaining = state.rows[i].used >= state.rows[i].maximum
            ? 0 : state.rows[i].maximum - state.rows[i].used;
        return true;
    }
    return false;
}
void Refresh(CUser* user) {
    user->SendNotiPacket(static_cast<CUser::eSendTarget>(1),
                         ENUM_NOTIPACKET_USERINFO, 1);
}
}

bool IsManaged(int dungeon) {
    return dungeon_runtime::IsCarrierDungeon(dungeon) ||
           dungeon_runtime::IsGothLoliDungeon(dungeon);
}

void Load(CUser* user) {
    if (!user || user->get_state() <= 2 || !user->getCurCharacR() || user->getCurCharacNo() <= 0 ||
        user->get_acc_id() <= 0) return;
    Message message;
    {
        std::lock_guard<std::mutex> lock(mutex);
        State& state = states[user];
        if (!Identity(user, state)) {
            state = State();
            state.uid = user->GetUID();
            state.charac_no = user->getCurCharacNo();
            state.account_id = user->get_acc_id();
            state.session_id = user->get_unique_id();
            state.generation = Next();
        }
        const uint32_t now = static_cast<uint32_t>(std::time(0));
        if (state.loading && now - state.last_load < 10u) return;
        bool current_config = state.loaded && state.epoch == CurrentEpoch();
        Message current;
        std::memset(&current, 0, sizeof(current));
        current_config = current_config && Records(&current);
        for (unsigned int i = 0; current_config && i < kRowCount; ++i)
            current_config = state.rows[i].dungeon_index == current.rows[i].dungeon_index &&
                             state.rows[i].maximum == current.rows[i].maximum;
        if (current_config) return;
        message = Make(user, state, kLoad);
        if (!Records(&message) || !message.epoch) return;
        state.loading = true;
        state.loaded = false;
        state.last_load = now;
        state.load_serial = message.serial;
    }
    if (!Queue(user->GetUID(), message)) {
        std::lock_guard<std::mutex> lock(mutex);
        State& state = states[user];
        if (state.generation == message.generation &&
            state.load_serial == message.serial) state.loading = false;
    }
}

void ResetUser(CUser* user) {
    std::lock_guard<std::mutex> lock(mutex);
    states.erase(user);
}

bool GetRemaining(CUser* user, int dungeon, int* maximum, int* remaining) {
    std::lock_guard<std::mutex> lock(mutex);
    const std::map<CUser*, State>::const_iterator it = states.find(user);
    return it != states.end() && Identity(user, it->second) &&
        FindRemaining(it->second, dungeon, maximum, remaining);
}

bool CanEnter(CUser* user, int dungeon) {
    if (!IsManaged(dungeon)) return true;
    int remaining = 0;
    if (GetRemaining(user, dungeon, 0, &remaining)) return remaining > 0;
    Load(user);
    return false;
}

void BeginRun(CParty* party) {
    if (!party) return;
    std::lock_guard<std::mutex> lock(mutex);
    runs[party] = Next();
    for (std::map<CUser*, State>::iterator it = states.begin(); it != states.end(); ++it) {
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
        std::lock_guard<std::mutex> lock(mutex);
        std::map<CUser*, State>::iterator it = states.find(user);
        std::map<CParty*, uint32_t>::iterator run = runs.find(party);
        if (it == states.end() || run == runs.end() || !Identity(user, it->second)) return -1;
        State& state = it->second;
        if (state.party == party && state.charged && state.charged_run == run->second) return 1;
        const uint32_t now = static_cast<uint32_t>(std::time(0));
        if (state.party == party && state.pending && state.pending_run == run->second) {
            if (now - state.last_charge < 2u) return 0;
            message = state.charge; // bounded replay asks the SAME journal token.
            retry = true;
        } else {
            int remaining = 0;
            if (!FindRemaining(state, dungeon->get_index(), 0, &remaining) || remaining <= 0)
                return -1;
            message = Make(user, state, kCharge);
            message.dungeon_index = dungeon->get_index();
            if (!Records(&message) || !Token(message.token)) return -1;
            state.party = party;
            state.pending_run = run->second;
            state.pending = true;
            state.charged = false;
            state.charge_serial = message.serial;
            state.charge = message;
            state.loading = false; // any earlier load snapshot is now obsolete.
        }
        state.last_charge = now;
    }
    if (Queue(user->GetUID(), message)) return 0;
    if (retry) return 0; // original request may already be committed/in flight.
    std::lock_guard<std::mutex> lock(mutex);
    State& state = states[user];
    if (state.generation == message.generation && state.charge_serial == message.serial)
        state.pending = false;
    return -1;
}

void CancelPending(CParty* party) {
    std::lock_guard<std::mutex> lock(mutex);
    for (std::map<CUser*, State>::iterator it = states.begin(); it != states.end(); ++it) {
        State& state = it->second;
        if (state.party == party && state.pending) {
            LogManager::logFormat(1, __FILE__, "carrier_entry_quota::CancelPending", 0,
                "[CARRIER_QUOTA_TIMEOUT] char=%u dungeon=%u day=%u token=%08x%08x%08x%08x no_refund_no_release",
                state.charac_no, state.charge.dungeon_index, state.charge.epoch,
                state.charge.token[0], state.charge.token[1], state.charge.token[2], state.charge.token[3]);
            state.pending = false;
            state.loaded = false; // next load reads authoritative committed used.
        }
    }
}

int Reply::dispatch_sig(CUser* user, char* payload, int bytes) {
    if (!user || !payload || bytes != static_cast<int>(sizeof(Message))) return 1;
    if (user->get_state() <= 2) {
        ResetUser(user);
        return 1;
    }
    Message reply;
    std::memcpy(&reply, payload, sizeof(reply));
    if (reply.magic != kMagic || reply.version != kVersion ||
        (reply.operation != kLoad && reply.operation != kCharge) ||
        (reply.result != kSuccess && reply.result != kDatabaseFailure)) return 1;
    CParty* continue_party = 0;
    bool fail_entry = false, refresh = false;
    {
        std::lock_guard<std::mutex> lock(mutex);
        std::map<CUser*, State>::iterator it = states.find(user);
        if (it == states.end() || !Identity(user, it->second)) return 1;
        State& state = it->second;
        if (reply.account_id != state.account_id || reply.charac_no != state.charac_no ||
            reply.session_id != state.session_id || reply.generation != state.generation ||
            reply.server_group != user->GetServerGroup()) return 1;
        if (reply.operation == kLoad) {
            if (!state.loading || reply.serial != state.load_serial) return 1;
            state.loading = false;
        } else {
            if (!state.pending || reply.serial != state.charge_serial ||
                std::memcmp(reply.token, state.charge.token, sizeof(reply.token)) != 0 ||
                reply.dungeon_index != state.charge.dungeon_index ||
                reply.epoch != state.charge.epoch ||
                runs[state.party] != state.pending_run) return 1;
            state.pending = false;
            continue_party = state.party;
            fail_entry = reply.result != kSuccess;
        }
        Message expected;
        std::memset(&expected, 0, sizeof(expected));
        bool valid_rows = Records(&expected);
        for (unsigned int i = 0; i < kRowCount; ++i) {
            valid_rows = valid_rows && reply.rows[i].dungeon_index == expected.rows[i].dungeon_index &&
                reply.rows[i].maximum == expected.rows[i].maximum && reply.rows[i].used <= 127u;
        }
        if (reply.result == kSuccess && valid_rows && reply.epoch == CurrentEpoch() &&
            reply.epoch >= state.epoch) {
            // Within one daily epoch used is monotone, including an older
            // load ACK that races another channel/entry snapshot.
            if (reply.epoch == state.epoch) {
                for (unsigned int i = 0; i < kRowCount; ++i)
                    reply.rows[i].used = std::max(reply.rows[i].used, state.rows[i].used);
            }
            std::memcpy(state.rows, reply.rows, sizeof(state.rows));
            state.epoch = reply.epoch;
            state.loaded = true;
            refresh = true;
            if (continue_party) {
                state.charged = true;
                state.charged_run = state.pending_run;
            }
        } else {
            state.loaded = false;
            if (continue_party) {
                state.charged = false;
                fail_entry = true;
            }
        }
    }
    if (refresh) Refresh(user);
    // A recycled party/session or a late ACK after timeout may never open a room.
    if (continue_party && user->GetParty() == continue_party && continue_party->get_state() == 2) {
        const int seat = continue_party->get_party_seatno(user);
        CDungeon* const dungeon = continue_party->battle_field().get_dungeon();
        if (seat >= 0 && seat < 4 && dungeon &&
            dungeon->get_index() == static_cast<int>(reply.dungeon_index) &&
            !continue_party->battle_data().member_start_map_finish_loading(seat)) {
            if (fail_entry) continue_party->giveup_game(user, false, false, false);
            else continue_party->finish_loading(user);
        }
    }
    return 0;
}
}
