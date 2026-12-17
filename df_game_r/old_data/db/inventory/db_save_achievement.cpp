#include "old_data/db/inventory/db_save_achievement.h"
#include "old_data/db/character/gm_web_job/legacy_writer_gate.h"
#include "old_game/progression/quest/gm_web_job/legacy_save_ack.h"

#include "common/types/compressed_blob.h"
#include "common/manager/global_data.h"
#include "old_data/db/core/db_mgr.h"
#include "old_data/db/core/mysql.h"
#include "old_data/db/inventory/achievement_payload.h"
#include "infra/network/packet/stream.h"

#include <cstring>
#include <vector>

namespace {

const unsigned int kAchievementCompressedBytes = 7399u;

bool VerifyAchievementPostImage(MySQL* database, const stAchievement_DBSaveData& expected, bool& exists) {
  exists = true;
  if (!database || !database->set_query("SELECT achievement FROM charac_achievement WHERE charac_no=%u LIMIT 2", expected.charac_no) ||
      !database->exec_redacted() || !database->is_valid_col(0) || database->is_valid_col(1)) return false;
  const int rows = database->get_n_rows();
  if (rows == 0) { exists = false; return false; }
  if (rows != 1 || !database->fetch()) return false;
  const int size = database->get_binary_length(0);
  if (size < 5 || size > static_cast<int>(kAchievementCompressedBytes)) return false;
  std::vector<char> compressed(size), raw(sizeof(expected.achievements));
  unsigned count = raw.size();
  return database->get_binary(0, compressed.data(), size) &&
      uncompress_zip(raw.data(), count, compressed.data(), compressed.size()) == 1 && count == raw.size() &&
      !std::memcmp(raw.data(), expected.achievements, raw.size());
}

}  // namespace

// IDA_EA: 0x844F84A
// IDA_NAME: _ZN18DB_SaveAchievementC2Ev
// DEMANGLED: DB_SaveAchievement::DB_SaveAchievement(void)
DB_SaveAchievement::DB_SaveAchievement() : DBDispatcher() {}

// IDA_EA: 0x845FA9C
// IDA_NAME: _ZN18DB_SaveAchievementD2Ev
// DEMANGLED: DB_SaveAchievement::~DB_SaveAchievement()
// IDA_EA: 0x845FACC
// IDA_NAME: _ZN18DB_SaveAchievementD0Ev
// DEMANGLED: DB_SaveAchievement::~DB_SaveAchievement()
DB_SaveAchievement::~DB_SaveAchievement() {}

// IDA_EA: 0x840DEAA
// IDA_NAME: _ZN18DB_SaveAchievement8dispatchEiiP6Stream
// DEMANGLED: DB_SaveAchievement::dispatch(int,int,Stream *)
bool DB_SaveAchievement::dispatch(int signal, int user_idx, Stream* stream) {
  (void)signal;
  (void)user_idx;

  MySQL* const db_handle = GlobalData::s_db_mgr->GetDBHandle(static_cast<ENUM_DB_HANDLE_IDX>(2),
                                                             static_cast<ENUM_SERVER_GROUP>(0));
  stAchievement_DBSaveData* const payload = stream->GetOutBuffer<stAchievement_DBSaveData>();
  if (!payload)
    return false;
  gm_legacy_save_ack::DatabaseReceipt ack(stream, signal, user_idx, payload, sizeof(*payload));
  if (!ack.Allowed())
    return false;
  gm_web_job_legacy::WriteGuard write_guard;
  if (!write_guard.AcquireRouted(user_idx, 0, payload->charac_no))
    return false;

  char compressed[kAchievementCompressedBytes];
  std::memset(compressed, 0, sizeof(compressed));
  unsigned int compressed_len = sizeof(compressed);
  if (compress_zip(compressed,
                   compressed_len,
                   reinterpret_cast<const char*>(payload->achievements),
                   sizeof(payload->achievements)) != 1) {
    return false;
  }

  char* achievement_blob = db_handle->blob_to_str(0, compressed, compressed_len);
  db_handle->set_query(
      "upDate charac_achievement set achievement='%s', last_update_time=now() where charac_no=%u",
      achievement_blob,
      payload->charac_no);
  ack.BeforeWrite();
  if (db_handle->exec(true) != true) {
    return false;
  }
  const bool changed = db_handle->getAffectedRowCount() != 0u;
  bool exists = false;
  if (gm_legacy_save_ack::Enabled()) {
    const bool confirmed = VerifyAchievementPostImage(db_handle, *payload, exists);
    if (confirmed) {
      const bool saved = write_guard.Finish(true);
      return ack.Finish(saved && write_guard.StorageCommitted());
    }
    if (exists)
      return false;
  } else if (changed) {
    const bool saved = write_guard.Finish(true);
    return ack.Finish(saved && write_guard.StorageCommitted());
  }

  achievement_blob = db_handle->blob_to_str(0, compressed, compressed_len);
  db_handle->set_query(
      "inSert into charac_achievement(charac_no, achievement, last_update_time) values(%u, '%s', now())",
      payload->charac_no,
      achievement_blob);
  const bool inserted = db_handle->exec(true) == true;
  const bool confirmed = inserted && (!gm_legacy_save_ack::Enabled() ||
                                      VerifyAchievementPostImage(db_handle, *payload, exists));
  const bool saved = write_guard.Finish(confirmed);
  return ack.Finish(saved && write_guard.StorageCommitted());
}


