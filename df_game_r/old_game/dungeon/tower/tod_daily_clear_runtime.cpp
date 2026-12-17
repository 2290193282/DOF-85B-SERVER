#include "old_game/dungeon/tower/tod_daily_clear_runtime.h"

#include <cstring>
#include <ctime>
#include <map>
#include <mutex>

#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "old_data/db/dungeon/db_tod_daily_clear.h"
#include "old_game/dungeon/instance/tod_user_state_runtime.h"
#include "old_game/player/core/cuser.h"
#include "old_game/world/region/game_world.h"
#include "old_game/player/session/client_basic_notification_protocol.h"
#include "infra/log/format/log_manager.h"

namespace tod_daily_clear {
namespace {

struct Session {
    Session() : uid(-1), account(0), character(0), server_group(-1),
                login_id(0), generation(0), epoch(0), loaded(false),
                loading(false), load_serial(0), completed(0), last_floor(0),
                last_time(0), attempted(false), admitted(false), clearing(false),
                attempt_floor(0), pending(false), required_floor(0),
                required_time(0), load_send(0), commit_send(0) {
        std::memset(token, 0, sizeof(token));
        std::memset(&commit, 0, sizeof(commit));
    }
    int uid;
    uint32_t account, character;
    int server_group;
    uint32_t login_id, generation, epoch;
    bool loaded, loading;
    uint32_t load_serial, completed, last_floor, last_time;
    bool attempted, admitted, clearing;
    uint32_t attempt_floor, token[4];
    bool pending;
    Message commit;
    uint32_t required_floor, required_time;
    std::time_t load_send, commit_send;
};

std::mutex g_mutex;
std::map<CUser*, Session> g_sessions;
uint32_t g_sequence = 0;

uint32_t Next() {
    ++g_sequence;
    if (!g_sequence) ++g_sequence;
    return g_sequence;
}

bool Identity(CUser* user, const Session& state) {
    return user && user->getCurCharacR() && user->GetUID() == state.uid &&
           static_cast<uint32_t>(user->get_acc_id()) == state.account &&
           static_cast<uint32_t>(user->getCurCharacNo()) == state.character &&
           user->GetServerGroup() == state.server_group &&
           static_cast<uint32_t>(user->get_unique_id()) == state.login_id;
}

Message Make(CUser* user, const Session& state, uint16_t operation,
             uint32_t epoch) {
    Message request = {};
    request.magic = kMagic;
    request.version = kVersion;
    request.operation = operation;
    request.result = kPending;
    request.account_id = state.account;
    request.charac_no = state.character;
    request.server_group = state.server_group;
    request.reply_uid = state.uid;
    request.session_id = state.login_id;
    request.generation = state.generation;
    request.serial = Next();
    request.day_epoch = epoch;
    (void)user;
    return request;
}

void Refresh(CUser* user) {
    if (user && user->getCurCharacR())
        user->SendNotiPacket(static_cast<CUser::eSendTarget>(1),
                             ENUM_NOTIPACKET_USERINFO, 1);
}

bool QueueLoad(CUser* user, Session& state) {
    if (state.loading || !state.epoch) return false;
    const Message request = Make(user, state, kLoad, state.epoch);
    state.load_send = std::time(0);
    if (!QueueRequest(request)) return false;
    state.loading = true;
    state.load_serial = request.serial;
    return true;
}

void ChangeDay(CUser* user, Session& state, uint32_t epoch) {
    if (!epoch || state.epoch == epoch) return;
    state.epoch = epoch;
    state.loaded = false;
    state.loading = false;
    state.load_serial = 0;
    state.completed = 0;
    // Preserve the active dungeon and any previous-day clear. A clear at the
    // reset boundary belongs to the day of TOD_UserState::ClearLayer time.
    QueueLoad(user, state);
}

bool Ready(const Session& state) {
    if (!state.loaded || state.loading || state.pending || state.clearing ||
        state.completed >= kDailyMaximum ||
        state.epoch != CurrentEpoch()) return false;
    // A stale MyISAM snapshot must not reopen the next floor while an older
    // successful clear is still awaiting sidecar/legacy reconciliation.
    return !state.required_time ||
           (state.last_time >= state.required_time &&
            (state.last_time > state.required_time ||
             state.last_floor == state.required_floor));
}

}  // namespace

void BeginSession(CUser* user) {
    if (!user || !user->getCurCharacR() || user->GetUID() < 0 ||
        user->get_acc_id() <= 0 || user->getCurCharacNo() <= 0) return;
    std::lock_guard<std::mutex> lock(g_mutex);
    Session state;
    state.uid = user->GetUID();
    state.account = static_cast<uint32_t>(user->get_acc_id());
    state.character = static_cast<uint32_t>(user->getCurCharacNo());
    state.server_group = user->GetServerGroup();
    state.login_id = static_cast<uint32_t>(user->get_unique_id());
    state.generation = Next();
    state.epoch = CurrentEpoch();
    g_sessions[user] = state;
    QueueLoad(user, g_sessions[user]);
}

void RefreshDay(CUser* user) {
    std::lock_guard<std::mutex> lock(g_mutex);
    std::map<CUser*, Session>::iterator it = g_sessions.find(user);
    if (it == g_sessions.end() || !Identity(user, it->second)) return;
    ChangeDay(user, it->second, CurrentEpoch());
}

void ResetSession(CUser* user) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_sessions.erase(user);
}

bool CanEnter(CUser* user) {
    std::lock_guard<std::mutex> lock(g_mutex);
    std::map<CUser*, Session>::const_iterator it = g_sessions.find(user);
    return it != g_sessions.end() && Identity(user, it->second) &&
           Ready(it->second);
}

bool PrepareAdmission(CUser* user, unsigned int floor) {
    if (!floor || floor > 100u) return false;
    std::lock_guard<std::mutex> lock(g_mutex);
    std::map<CUser*, Session>::iterator it = g_sessions.find(user);
    if (it == g_sessions.end() || !Identity(user, it->second) ||
        !Ready(it->second)) return false;
    Session& state = it->second;
    // A new accepted entry supersedes an uncleared failed run. A repeated
    // clear cannot supersede its own attempt: clearing remains fail-closed.
    if (state.clearing) return false;
    state.attempted = true;
    state.admitted = false;
    state.attempt_floor = floor;
    const uint32_t nonce = Next();
    state.token[0] = state.character;
    state.token[1] = state.generation;
    state.token[2] = static_cast<uint32_t>(std::time(0));
    state.token[3] = nonce;
    return true;
}

void AbortAdmission(CUser* user) {
    std::lock_guard<std::mutex> lock(g_mutex);
    std::map<CUser*, Session>::iterator it = g_sessions.find(user);
    if (it == g_sessions.end() || !Identity(user, it->second)) return;
    if (it->second.attempted && !it->second.admitted) {
        it->second.attempted = false;
        it->second.attempt_floor = 0;
    }
}

void CompleteAdmission(CUser* user) {
    std::lock_guard<std::mutex> lock(g_mutex);
    std::map<CUser*, Session>::iterator it = g_sessions.find(user);
    if (it != g_sessions.end() && Identity(user, it->second) &&
        it->second.attempted) it->second.admitted = true;
}

bool BeginClear(CUser* user, unsigned int floor) {
    std::lock_guard<std::mutex> lock(g_mutex);
    std::map<CUser*, Session>::iterator it = g_sessions.find(user);
    if (it == g_sessions.end() || !Identity(user, it->second)) return false;
    Session& state = it->second;
    if (!state.attempted || !state.admitted || state.clearing ||
        state.attempt_floor != floor || state.pending) return false;
    state.clearing = true;
    return true;
}

void CompleteClear(CUser* user, unsigned int floor, unsigned int clear_time) {
    if (!floor || floor > 100u || !clear_time) return;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        std::map<CUser*, Session>::iterator it = g_sessions.find(user);
        if (it == g_sessions.end() || !Identity(user, it->second)) return;
        Session& state = it->second;
        if (!state.clearing || state.attempt_floor != floor || state.pending)
            return;
        const uint32_t epoch = EpochForTime(clear_time);
        if (!epoch) return;
        state.commit = Make(user, state, kCommit, epoch);
        state.commit.cleared_layer = floor;
        state.commit.last_clear_layer = floor;
        state.commit.clear_time = clear_time;
        std::memcpy(state.commit.clear_token, state.token, sizeof(state.token));
        state.pending = true;
        state.required_floor = floor;
        state.required_time = clear_time;
        state.attempted = false;
        state.admitted = false;
        state.clearing = false;
        state.commit_send = std::time(0);
        (void)QueueRequest(state.commit);
    }
    Refresh(user);
}

void RetryPending() {
    const std::time_t now = std::time(0);
    std::lock_guard<std::mutex> lock(g_mutex);
    for (std::map<CUser*, Session>::iterator it = g_sessions.begin();
         it != g_sessions.end();) {
        CUser* const user = it->first;
        Session& state = it->second;
        GameWorld* const world = G_GameWorld();
        if (!world ||
            world->find_user_from_world_byaccid(state.account) != user ||
            !Identity(user, state)) {
            it = g_sessions.erase(it);
            continue;
        }
        if (state.pending && now - state.commit_send >= 10) {
            state.commit_send = now;
            (void)QueueRequest(state.commit);
        }
        const uint32_t epoch = CurrentEpoch();
        if (state.epoch != epoch) ChangeDay(user, state, epoch);
        if (state.loading && now - state.load_send >= 10)
            state.loading = false;
        if (!state.loading && (!state.loaded ||
            (state.required_time && state.last_time < state.required_time)) &&
            now - state.load_send >= 10) {
            QueueLoad(user, state);
        }
        ++it;
    }
}

void ApplyReply(const Message& reply) {
    if (!ValidReply(reply)) return;
    GameWorld* const world = G_GameWorld();
    CUser* const user = world
        ? world->find_user_from_world_byaccid(reply.account_id) : 0;
    if (!user) return;
    bool refresh = false;
    bool matched = false;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        std::map<CUser*, Session>::iterator it = g_sessions.find(user);
        if (it == g_sessions.end() || !Identity(user, it->second)) return;
        Session& state = it->second;
        if (reply.reply_uid != state.uid ||
            reply.session_id != state.login_id ||
            reply.generation != state.generation ||
            reply.account_id != state.account ||
            reply.charac_no != state.character ||
            reply.server_group != state.server_group) return;
        if (reply.operation == kLoad) {
            if (!state.loading || reply.serial != state.load_serial ||
                reply.day_epoch != state.epoch) return;
            matched = true;
            state.loading = false;
            if (reply.result == kOk) {
                state.loaded = true;
                state.completed = reply.completed_count;
                state.last_floor = reply.last_clear_layer;
                state.last_time = reply.last_clear_time;
                TOD_UserState* const legacy = static_cast<TOD_UserState*>(
                    user->GetCharacExpandData(
                        static_cast<ENUM_CHARAC_EXPAND_TYPE>(13)));
                if (legacy && static_cast<uint32_t>(
                        legacy->getLastClearTime()) > state.last_time)
                    state.loaded = false;
                if (legacy &&
                    (state.last_time > static_cast<uint32_t>(
                         legacy->getLastClearTime()) ||
                     (state.last_time == static_cast<uint32_t>(
                          legacy->getLastClearTime()) &&
                      state.last_floor !=
                          legacy->getLastEnterLayer().GetLayer()))) {
                    legacy->ReconcileClearState(state.last_floor,
                                                state.last_time);
                    legacy->saveData(user);
                }
                if (state.pending && state.commit.day_epoch == state.epoch)
                    (void)QueueRequest(state.commit);
            } else {
                state.loaded = false;
            }
            refresh = true;
        } else {
            if (!state.pending || reply.serial != state.commit.serial ||
                reply.day_epoch != state.commit.day_epoch ||
                std::memcmp(reply.clear_token, state.commit.clear_token,
                            sizeof(reply.clear_token)) != 0) return;
            matched = true;
            if (reply.result == kOk) {
                state.pending = false;
                if (state.epoch != reply.day_epoch) {
                    state.loaded = false;
                    QueueLoad(user, state);
                } else {
                    // A LOAD queued before this COMMIT can return a stale
                    // count later. Its old serial must not reopen quota.
                    state.loading = false;
                    state.load_serial = 0;
                    state.completed = reply.completed_count;
                    state.last_floor = reply.last_clear_layer;
                    state.last_time = reply.last_clear_time;
                    state.loaded = true;
                }
                refresh = true;
            } else if (reply.result == kStaleEpoch) {
                // Old-day commit was not accepted. Keep its floor barrier
                // until a fresh LOAD observes the legacy/sidecar recovery.
                state.pending = false;
                state.loaded = false;
                ChangeDay(user, state, CurrentEpoch());
                QueueLoad(user, state);
                refresh = true;
            }
        }
    }
    if (matched) {
        LogManager::logFormat(1, __FILE__, __FUNCTION__, __LINE__,
            "[TOD_DAILY] op=%u char=%u day=%u result=%u count=%u floor=%u",
            static_cast<unsigned int>(reply.operation), reply.charac_no,
            reply.day_epoch, reply.result, reply.completed_count,
            reply.last_clear_layer);
    }
    if (refresh) Refresh(user);
}

Reply::Reply() : TaiwanInterfaceInterDispatcher(
    static_cast<TaiwanInternalPack::T>(kTaiwanInnerCode)) {}
Reply::~Reply() {}

int Reply::dispatch_sig(CUser* user, char* payload, int payload_size) {
    (void)user;
    if (!payload || payload_size != static_cast<int>(sizeof(Message))) return 0;
    Message reply = {};
    std::memcpy(&reply, payload, sizeof(reply));
    if (!ValidReply(reply)) return 0;
    ApplyReply(reply);
    // Inter callbacks return zero when handled; nonzero reaches the outer
    // disconnect branch. QueueRequest/DB::dispatch use a different contract.
    return 0;
}

}  // namespace tod_daily_clear
