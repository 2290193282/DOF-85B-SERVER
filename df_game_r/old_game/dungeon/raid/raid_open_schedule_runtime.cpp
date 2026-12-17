#include "old_game/dungeon/raid/raid_open_schedule_runtime.h"
#include "old_game/dungeon/raid/raid_open_schedule_policy.h"

#include "common/manager/global_data.h"
#include "old_game/activity/reward/event_manager_abi.h"
#include "old_game/world/region/game_world.h"
#include "infra/log/format/trace.h"

#include <cerrno>
#include <cstdio>
#include <ctime>
#include <pthread.h>
#include <string>
#include <utility>

namespace raid_open_runtime {
namespace {

pthread_mutex_t g_state_mutex = PTHREAD_MUTEX_INITIALIZER;
class StateLock {
public:
    StateLock() { pthread_mutex_lock(&g_state_mutex); }
    ~StateLock() { pthread_mutex_unlock(&g_state_mutex); }
private:
    StateLock(const StateLock&);
    StateLock& operator=(const StateLock&);
};

struct RuntimeState {
    RuntimeState() : initialized(false), last_announced_open(false),
                     config(), last_error() {}
    bool initialized;
    bool last_announced_open;
    raid_open_schedule::Config config;
    std::string last_error;
};

RuntimeState& State() {
    static RuntimeState state;
    return state;
}

bool ReadConfig(raid_open_schedule::Config* config, std::string* error,
                bool* missing) {
    *missing = false;
    FILE* file = std::fopen(ConfigurationPath(), "rb");
    if (!file) {
        if (errno == ENOENT) {
            *missing = true;
            return raid_open_schedule::Parse("", config, error);
        }
        *error = "cannot read configuration file";
        return false;
    }
    char bytes[raid_open_schedule::kMaximumConfigBytes + 1];
    const size_t size = std::fread(bytes, 1, sizeof(bytes), file);
    const bool read_error = std::ferror(file) != 0;
    const int close_result = std::fclose(file);
    if (read_error || close_result != 0) {
        *error = "configuration read failed";
        return false;
    }
    if (size > raid_open_schedule::kMaximumConfigBytes) {
        *error = "configuration exceeds 16384 bytes";
        return false;
    }
    return raid_open_schedule::Parse(std::string(bytes, size), config, error);
}

void ReportError(RuntimeState& state, const std::string& error) {
    if (state.last_error == error) return;
    state.last_error = error;
    cMyTrace trace("raid_open_runtime::ReadConfig", 0, 5);
    trace("[RAID_OPEN_SCHEDULE] path=%s error=%s action=%s",
          ConfigurationPath(), error.c_str(),
          state.initialized ? "retain_previous_gate_policy" : "initial_gate_closed");
}

void Reload(RuntimeState& state) {
    raid_open_schedule::Config next;
    std::string error;
    bool missing = false;
    if (!ReadConfig(&next, &error, &missing)) {
        ReportError(state, error);
        if (!state.initialized) state.config.enabled = false;
        return;
    }
    const bool changed = !state.initialized ||
        !raid_open_schedule::SameConfig(state.config, next) ||
        !state.last_error.empty();
    state.config.enabled = next.enabled;
    state.config.weekdays_mask = next.weekdays_mask;
    state.config.time_ranges.swap(next.time_ranges);
    state.last_error.clear();
    if (changed) {
        cMyTrace trace("raid_open_runtime::Reload", 0, 0);
        trace("[RAID_OPEN_SCHEDULE] path=%s source=%s enabled=%u weekdays_mask=%u ranges=%u timezone=server-local",
              ConfigurationPath(), missing ? "default_all_day" : "configuration",
              state.config.enabled ? 1u : 0u,
              static_cast<unsigned int>(state.config.weekdays_mask),
              static_cast<unsigned int>(state.config.time_ranges.size()));
    }
}

bool Evaluate(const raid_open_schedule::Config& config) {
    const std::time_t now = std::time(0);
    struct tm local = {};
    if (now == static_cast<std::time_t>(-1) || !localtime_r(&now, &local)) {
        return false;
    }
    const int weekday = local.tm_wday == 0 ? 7 : local.tm_wday;
    return raid_open_schedule::IsOpenAt(
        config, weekday, local.tm_hour * 60 + local.tm_min, local.tm_sec);
}

void EnsureInitialized(RuntimeState& state) {
    if (state.initialized) return;
    Reload(state);
    state.initialized = true;
    state.last_announced_open = Evaluate(state.config);
}

}  // namespace

const char* ConfigurationPath() {
    return "cfg/raid_open_schedule.cfg";
}

bool IsOpenNow() {
    StateLock lock;
    RuntimeState& state = State();
    EnsureInitialized(state);
    return Evaluate(state.config);
}

void OnMinuteTick() {
    bool open = false;
    {
        StateLock lock;
        RuntimeState& state = State();
        const bool was_initialized = state.initialized;
        EnsureInitialized(state);
        if (was_initialized) Reload(state);
        open = Evaluate(state.config);
        if (open == state.last_announced_open ||
            !GlobalData::s_event_manager || !G_GameWorld()) return;
        state.last_announced_open = open;
    }
    // Native NOTI108 replaces its active-event map, so omission closes181.
    // NOTI619 does not clear that map on CN12 and must not be used here.
    // Release the policy lock first: broadcasting calls IsOpenNow again.
    GlobalData::s_event_manager->BroadcastEventInfo();
    cMyTrace trace("raid_open_runtime::OnMinuteTick", 0, 0);
    trace("[RAID_OPEN_SCHEDULE] event=181 open=%u snapshot_broadcast=1",
          open ? 1u : 0u);
}

}  // namespace raid_open_runtime
