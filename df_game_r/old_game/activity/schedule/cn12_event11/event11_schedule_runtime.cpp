#include "event11_schedule_runtime.h"
#include "event11_schedule_policy.h"

#include <pthread.h>
#include <set>
#include <string.h>

#include "common/manager/db_mgr.h"
#include "common/manager/global_data.h"
#include "infra/log/format/clog.h"
#include "old_data/db/core/mysql.h"

namespace cn12_event11 {
namespace runtime {
namespace {

pthread_mutex_t snapshot_mutex = PTHREAD_MUTEX_INITIALIZER;
ScheduleSnapshot published_snapshot;
bool load_attempted = false;

class SnapshotLock {
public:
    SnapshotLock() : locked_(pthread_mutex_lock(&snapshot_mutex) == 0) {}
    ~SnapshotLock() { if (locked_) pthread_mutex_unlock(&snapshot_mutex); }
    bool locked() const { return locked_; }
private:
    bool locked_;
    SnapshotLock(const SnapshotLock&);
    SnapshotLock& operator=(const SnapshotLock&);
};

class ResultGuard {
public:
    explicit ResultGuard(MySQL* db) : database_(db) {}
    ~ResultGuard() { database_->clear_result_set(); }
private:
    MySQL* database_;
    ResultGuard(const ResultGuard&);
    ResultGuard& operator=(const ResultGuard&);
};

bool Fail(const char* reason) {
    CLog* const log = CLog::instance();
    if (log) log->logError("[event11-schedule-startup] closed reason=%s", reason);
    return false;
}

bool ReadUnsigned(MySQL* db, int column, uint64_t maximum, uint64_t* output) {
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

bool ReadCompleteSnapshot(ScheduleSnapshot* candidate) {
    if (!candidate || !GlobalData::s_db_mgr) return Fail("DB_MANAGER_UNAVAILABLE");
    MySQL* const db = GlobalData::s_db_mgr->GetDBHandle(DB_HANDLE_1, SERVER_GROUP_DEFAULT);
    if (!db) return Fail("DB_HANDLE_1_UNAVAILABLE");
    ResultGuard result_guard(db);

    // The dnf_event_info rows for the CN12 client indices carry the same
    // schedule the legacy cn12_event_schedule table used to: a row with both
    // dates set is enabled, either date 0000-00-00 maps to disabled, and the
    // inclusive Beijing-date window converts to the same UTC-second contract
    // (end_date covers through 23:59:59).  Disabled/future/expired rows are
    // read too; filtering could hide unknown IDs.  LIMIT 12 makes an
    // oversized table rejectable with bounded row storage.
    if (!db->set_query(
            "seLect event_id, "
            "if(start_date='0000-00-00' or end_date='0000-00-00',0,1), "
            "if(start_date='0000-00-00',0,"
            "TIMESTAMPDIFF(SECOND,'1970-01-01 08:00:00',start_date)), "
            "if(end_date='0000-00-00',0,"
            "TIMESTAMPDIFF(SECOND,'1970-01-01 08:00:00',"
            "end_date + interval 1 day) - 1) "
            "from d_taiwan.dnf_event_info "
            "where event_id in (116,363,364,366,367,380,425,433,457,458,10028) "
            "order by event_id limit 12") ||
        !db->exec(true)) return Fail("QUERY_FAILED");
    // A failed mysql_store_result can otherwise look like an empty result
    // because the existing wrapper returns true with fields_=0.
    if (!db->is_valid_col(3) || db->is_valid_col(4)) return Fail("RESULT_SCHEMA_INVALID");
    const int count = db->get_n_rows();
    if (count < 0 || count > 11) return Fail("ROW_COUNT_INVALID");
    std::vector<ScheduleRow> rows;
    rows.reserve(static_cast<unsigned int>(count));
    for (int i = 0; i < count; ++i) {
        if (!db->fetch()) return Fail("FETCH_INCOMPLETE");
        uint64_t id = 0, enabled = 0, start = 0, end = 0;
        if (!ReadUnsigned(db, 0, 65535u, &id) ||
            !ReadUnsigned(db, 1, 1u, &enabled) ||
            !ReadUnsigned(db, 2, 2147483647u, &start) ||
            !ReadUnsigned(db, 3, 2147483647u, &end)) return Fail("COLUMN_INVALID");
        const ScheduleRow row = {static_cast<uint32_t>(id), static_cast<uint32_t>(enabled),
                                 static_cast<int64_t>(start), static_cast<int64_t>(end)};
        rows.push_back(row);
    }
    // The wrapper buffers mysql_store_result. Its declared count must match
    // the materialized result; no truncated or extra rows are publishable.
    if (db->fetch()) return Fail("ROW_COUNT_MISMATCH");
    if (!candidate->Load(rows, true)) return Fail("SNAPSHOT_INVALID");
    return true;
}

}  // namespace

bool LoadOnceAtStartup() {
    {
        SnapshotLock lock;
        if (!lock.locked()) return false;
        if (load_attempted) return published_snapshot.loaded();
        load_attempted = true;
    }
    // No mutex is held across DB IO. Readers observe the initial closed
    // snapshot until every row has been fetched and validated.
    ScheduleSnapshot candidate;
    if (!ReadCompleteSnapshot(&candidate)) return false;
    SnapshotLock lock;
    if (!lock.locked()) return false;
    published_snapshot = candidate;
    return true;
}

bool IsLoaded() {
    SnapshotLock lock;
    return lock.locked() && published_snapshot.loaded();
}

bool IsScheduled(uint32_t id, int64_t now) {
    SnapshotLock lock;
    return lock.locked() && published_snapshot.IsScheduled(id, now);
}

bool AppendReadyDescriptors(const std::vector<ReadyDescriptor>& ready,
                            int64_t now, std::vector<ReadyDescriptor>* output) {
    if (!output || ready.size() > 11 || output->size() > 65535u) return false;
    std::set<uint32_t> validated;
    for (std::vector<ReadyDescriptor>::const_iterator it = ready.begin(); it != ready.end(); ++it) {
        if (!IsKnownEvent(it->event_index) || it->event_index == 116 ||
            it->name.size() > 0x1ffu || it->explain.size() > 0x1ffu ||
            !validated.insert(it->event_index).second) return false;
    }
    SnapshotLock lock;
    if (!lock.locked() || !published_snapshot.loaded()) return false;
    std::set<uint32_t> existing;
    for (std::vector<ReadyDescriptor>::const_iterator it = output->begin(); it != output->end(); ++it)
        existing.insert(it->event_index);
    std::vector<ReadyDescriptor> pending;
    for (std::vector<ReadyDescriptor>::const_iterator it = ready.begin(); it != ready.end(); ++it) {
        if (published_snapshot.IsScheduled(it->event_index, now) &&
            existing.insert(it->event_index).second) pending.push_back(*it);
    }
    if (output->size() + pending.size() > 65535u) return false;
    output->insert(output->end(), pending.begin(), pending.end());
    return true;
}

#ifdef CN12_EVENT11_SCHEDULE_TESTING
void ResetForTests() {
    SnapshotLock lock;
    if (!lock.locked()) return;
    published_snapshot = ScheduleSnapshot();
    load_attempted = false;
}
#endif

}  // namespace runtime
}  // namespace cn12_event11
