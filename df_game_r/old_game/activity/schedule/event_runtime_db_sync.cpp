#include "event11_runtime_bridge.h"
#include "event11_schedule_policy.h"
#include "old_game/activity/schedule/cn12_jumping_creation_runtime.h"
#include "event11_schedule_runtime.h"
#include "old_game/activity/schedule/event_runtime_db_sync.h"

#include <map>
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <vector>

#include "common/manager/db_mgr.h"
#include "common/manager/global_data.h"
#include "infra/log/format/clog.h"
#include "old_data/db/core/mysql.h"
#include "old_game/activity/reward/event_base.h"
#include "old_game/activity/reward/event_manager_abi.h"

namespace event_runtime_db_sync {
namespace {

struct EventParameters {
    EventParameters() : parameter1(0), parameter2(0) {}
    EventParameters(uint32_t first, uint32_t second)
        : parameter1(first), parameter2(second) {}

    uint32_t parameter1;
    uint32_t parameter2;
};

struct EventRow {
    EventRow(uint32_t id, const EventParameters& event_parameters,
             int64_t start, int64_t end)
        : event_id(id), parameters(event_parameters),
          window_start(start), window_end(end) {}

    uint32_t event_id;
    EventParameters parameters;
    // Inclusive UTC-second window converted from the Beijing-calendar
    // start_date..end_date columns (end_date covers through 23:59:59).
    int64_t window_start;
    int64_t window_end;
};

// Keep the SQL `order by event_id` result sequence intact.  A map is
// used only for duplicate counts below and never as the activation iterator.
typedef std::vector<EventRow> RawRows;

// Published once by SyncInitial during bootstrap, before the timer and DB
// worker threads exist; OnMinuteTick only reads it afterwards.  Operator
// edits to dnf_event_info require a restart, while the configured date
// windows open/close the activities automatically at their edges.
RawRows g_window_rows;
bool g_snapshot_loaded = false;

void LogRowState(const char* level,
                 uint32_t event_id,
                 const char* state,
                 const EventParameters& parameters,
                 uint32_t row_count) {
    if (level[0] == 'N') {
        CLog::instance()->logNotice(
            "[event-db-startup] event_id=%u state=%s rows=%u parameter1=%u parameter2=%u",
            event_id,
            state,
            row_count,
            parameters.parameter1,
            parameters.parameter2);
        return;
    }
    CLog::instance()->logError(
        "[event-db-startup] event_id=%u state=%s rows=%u parameter1=%u parameter2=%u",
        event_id,
        state,
        row_count,
        parameters.parameter1,
        parameters.parameter2);
}

bool ReadUnsignedColumn(MySQL* db, int column, uint64_t maximum,
                        uint64_t* output) {
    // Same strict parsing contract as the cn12_event11 schedule reader:
    // MySQL::get_uint/get_longlong do not validate NULL, overflow or junk.
    // Check data before get_str, and check length before its truncating copy.
    if (!output || !db->is_valid_data(column)) return false;
    const int length = db->get_binary_length(column);
    char text[16] = {};
    if (length <= 0 || length >= static_cast<int>(sizeof(text)) ||
        !db->get_str(column, text, sizeof(text)) ||
        static_cast<int>(strlen(text)) != length) return false;
    uint64_t value = 0;
    for (int i = 0; i < length; ++i) {
        if (text[i] < '0' || text[i] > '9') return false;
        const unsigned int digit = static_cast<unsigned int>(text[i] - '0');
        if (digit > maximum || value > (maximum - digit) / 10u) return false;
        value = value * 10u + digit;
    }
    *output = value;
    return true;
}

bool ReadCompleteSnapshot(RawRows* snapshot) {
    if (!snapshot || !GlobalData::s_db_mgr) {
        CLog::instance()->logError(
            "[event-db-startup] database runtime is not initialized");
        return false;
    }

    MySQL* const database = GlobalData::s_db_mgr->GetDBHandle(
        DB_HANDLE_1, SERVER_GROUP_DEFAULT);
    if (!database) {
        CLog::instance()->logError(
            "[event-db-startup] DB_HANDLE_1 is unavailable");
        return false;
    }

    // dnf_event_info is the sole native enable/schedule authority (CN12
    // unification, 2026-09-28).  A row activates while the Beijing calendar
    // date is inside [start_date, end_date]; either date being 0000-00-00
    // closes the activity, so those rows are not even loaded.  Out-of-window
    // rows ARE loaded so OnMinuteTick can open them at the window edge
    // without polling the database.  There is deliberately no runtime DB
    // re-read competing with the legacy DB worker for this handle.
    if (!database->set_query(
            "seLect event_id, parameter1, parameter2, "
            "TIMESTAMPDIFF(SECOND,'1970-01-01 08:00:00',start_date), "
            "TIMESTAMPDIFF(SECOND,'1970-01-01 08:00:00',"
            "end_date + interval 1 day) - 1 "
            "from dnf_event_info "
            "where start_date <> '0000-00-00' and end_date <> '0000-00-00' "
            "order by event_id") ||
        !database->exec(true)) {
        CLog::instance()->logError(
            "[event-db-startup] authoritative snapshot query failed");
        return false;
    }

    RawRows candidate;
    const int row_count = database->get_n_rows();
    if (row_count < 0) {
        CLog::instance()->logError(
            "[event-db-startup] authoritative query returned a negative row count");
        return false;
    }

    for (int row = 0; row < row_count; ++row) {
        if (!database->fetch()) {
            CLog::instance()->logError(
                "[event-db-startup] authoritative snapshot fetch is incomplete");
            return false;
        }

        // Materialize every field at full width.  Per-id validation and
        // narrowing happen only after the entire result has been fetched.
        uint64_t event_id = 0;
        uint64_t parameter1 = 0;
        uint64_t parameter2 = 0;
        uint64_t window_start = 0;
        uint64_t window_end = 0;
        if (!ReadUnsignedColumn(database, 0, 65535u, &event_id) ||
            !ReadUnsignedColumn(database, 1, 65535u, &parameter1) ||
            !ReadUnsignedColumn(database, 2, 65535u, &parameter2) ||
            !ReadUnsignedColumn(database, 3, 2147483647u, &window_start) ||
            !ReadUnsignedColumn(database, 4, 2147483647u, &window_end) ||
            window_end < window_start) {
            CLog::instance()->logError(
                "[event-db-startup] authoritative snapshot has an invalid row");
            return false;
        }
        candidate.push_back(EventRow(
            static_cast<uint32_t>(event_id),
            EventParameters(static_cast<uint32_t>(parameter1),
                            static_cast<uint32_t>(parameter2)),
            static_cast<int64_t>(window_start),
            static_cast<int64_t>(window_end)));
    }

    // Publish only a fully materialized result.  No partially fetched set can
    // start a subset of activities before bootstrap fails.
    snapshot->swap(candidate);
    return true;
}

bool IsInWindow(const EventRow& row, int64_t now) {
    return now >= row.window_start && now <= row.window_end;
}

void StartSnapshotRows(const RawRows& rows, CEventManager* manager,
                       int64_t now) {
    typedef std::map<uint32_t, uint32_t> RowCountMap;
    RowCountMap row_counts;
    for (RawRows::const_iterator it = rows.begin(); it != rows.end(); ++it) {
        ++row_counts[it->event_id];
    }

    // Track ids already handled so a duplicate id is rejected exactly once at
    // the position of its first SQL row and can never be partially activated.
    std::map<uint32_t, bool> handled_ids;
    bool needs_final_broadcast = false;
    for (RawRows::const_iterator it = rows.begin(); it != rows.end(); ++it) {
        const uint32_t event_id = it->event_id;
        if (handled_ids.find(event_id) != handled_ids.end()) {
            continue;
        }
        handled_ids[event_id] = true;

        const EventParameters& parameters = it->parameters;
        const uint32_t row_count = row_counts[event_id];

        // Event ids and both parameters use unsigned-word protocol fields.
        // Bad rows stay in the operator's table for correction and never
        // narrow into another native or plugin event.
        if (event_id > 0xffffu) {
            LogRowState("ERROR", event_id, "INVALID_EVENT_ID", parameters,
                        row_count);
            continue;
        }
        if (row_count != 1u) {
            LogRowState("ERROR", event_id, "INVALID_DUPLICATE_ROWS",
                        parameters, row_count);
            continue;
        }
        if (parameters.parameter1 > 0xffffu ||
            parameters.parameter2 > 0xffffu) {
            LogRowState("ERROR", event_id, "INVALID_PARAMETER_RANGE",
                        parameters, 1u);
            continue;
        }
        // The cn12_event11 runtime owns its client indices (including 116,
        // which collides with the compiled CAradRyosikaEvent); its snapshot
        // evaluates the same dnf_event_info rows independently.
        if (cn12_event11::IsKnownEvent(event_id)) {
            LogRowState("NOTICE", event_id, "DEFERRED_EXTERNAL_HANDLER",
                        parameters, 1u);
            continue;
        }
        if (!IsInWindow(*it, now)) {
            // Loaded for OnMinuteTick edge transitions; nothing to start yet.
            LogRowState("NOTICE", event_id, "WINDOW_INACTIVE",
                        parameters, 1u);
            continue;
        }
        CEventBase* const handler =
            manager->GetRepeatEvent(static_cast<int>(event_id));
        if (!handler) {
            // A plugin may own this id or register it in a different runtime.
            // Absence of a native handler is never a server-startup failure.
            LogRowState("NOTICE", event_id, "DEFERRED_EXTERNAL_HANDLER",
                        parameters, 1u);
            continue;
        }
        if (handler->IsEventFlagSet()) {
            // Do not re-run or adopt a handler already activated by an
            // explicit plugin/legacy startup hook.
            LogRowState("NOTICE", event_id, "DEFERRED_EXTERNAL_ACTIVE",
                        parameters, 1u);
            continue;
        }

        const Word_Param packed(
            parameters.parameter1 | (parameters.parameter2 << 16));
        if (!manager->TriggerEventStart(static_cast<int>(event_id), packed) ||
            !handler->IsEventFlagSet()) {
            // Handler-local/PVF readiness remains the fail-closed boundary.
            // A single unavailable activity must not stop unrelated rows or
            // prevent the game process from starting.
            if (manager->GetRepeatEvent(static_cast<int>(event_id)) == handler &&
                manager->TriggerEventEnd(static_cast<int>(event_id))) {
                needs_final_broadcast = true;
            }
            LogRowState("ERROR", event_id, "START_FAILED", parameters, 1u);
            continue;
        }
        LogRowState("NOTICE", event_id, "STARTED", parameters, 1u);
    }

    // TriggerEventEnd publishes before EndEvent in the official sequence.
    // Publish once more after cleanup so clients observe the final off flags.
    if (needs_final_broadcast) {
        manager->BroadcastEventInfo();
    }
}

}  // namespace

bool SyncInitial() {
    // Bootstrap owns the PVF lexer and DB1 here, before worker activity.
    (void)cn12_event11::runtime::LoadOnceAtStartup();
    (void)cn12_jumping_creation::InitializeProfile();
    // Mail-backed activity owners are initialized after server_str.xml loads.
    CEventManager* const manager = GlobalData::s_event_manager;
    if (!manager) {
        CLog::instance()->logError(
            "[event-db-startup] event manager is not initialized");
        return false;
    }

    RawRows rows;
    if (!ReadCompleteSnapshot(&rows)) {
        return false;
    }
    StartSnapshotRows(rows, manager, static_cast<int64_t>(time(0)));
    g_window_rows = rows;
    g_snapshot_loaded = true;
    return true;
}

void OnMinuteTick() {
    // Pure in-memory window evaluation; never touches the database from the
    // timer thread.  The cn12_event11 snapshot evaluates its own rows via
    // IsScheduled, so only natively owned ids are transitioned here.
    if (!g_snapshot_loaded) {
        return;
    }
    CEventManager* const manager = GlobalData::s_event_manager;
    if (!manager) {
        return;
    }
    const int64_t now = static_cast<int64_t>(time(0));
    bool changed = false;
    // Log each failing id once per process run; the next successful
    // transition clears the mark.
    static std::map<uint32_t, bool> transition_failure_logged;
    for (RawRows::const_iterator it = g_window_rows.begin();
         it != g_window_rows.end(); ++it) {
        const uint32_t event_id = it->event_id;
        if (event_id > 0xffffu || cn12_event11::IsKnownEvent(event_id)) {
            continue;
        }
        CEventBase* const handler =
            manager->GetRepeatEvent(static_cast<int>(event_id));
        if (!handler) {
            continue;
        }
        if (IsInWindow(*it, now) && !handler->IsEventFlagSet()) {
            const Word_Param packed(
                it->parameters.parameter1 | (it->parameters.parameter2 << 16));
            if (manager->TriggerEventStart(static_cast<int>(event_id), packed) &&
                handler->IsEventFlagSet()) {
                transition_failure_logged.erase(event_id);
                changed = true;
                CLog::instance()->logNotice(
                    "[event-db-tick] event_id=%u state=WINDOW_OPEN parameter1=%u parameter2=%u",
                    event_id, it->parameters.parameter1,
                    it->parameters.parameter2);
            } else if (!transition_failure_logged[event_id]) {
                transition_failure_logged[event_id] = true;
                CLog::instance()->logError(
                    "[event-db-tick] event_id=%u state=START_FAILED",
                    event_id);
            }
        } else if (!IsInWindow(*it, now) && handler->IsEventFlagSet()) {
            if (manager->TriggerEventEnd(static_cast<int>(event_id))) {
                transition_failure_logged.erase(event_id);
                changed = true;
                CLog::instance()->logNotice(
                    "[event-db-tick] event_id=%u state=WINDOW_CLOSE",
                    event_id);
            } else if (!transition_failure_logged[event_id]) {
                transition_failure_logged[event_id] = true;
                CLog::instance()->logError(
                    "[event-db-tick] event_id=%u state=END_FAILED",
                    event_id);
            }
        }
    }
    if (changed) {
        manager->BroadcastEventInfo();
    }
}

}  // namespace event_runtime_db_sync
