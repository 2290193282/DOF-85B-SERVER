#include "old_data/db/inventory/db_save_title_book.h"
#include "old_data/db/character/gm_web_job/legacy_writer_gate.h"
#include "old_game/progression/quest/gm_web_job/legacy_save_ack.h"

#include "common/types/compressed_blob.h"
#include "common/manager/global_data.h"
#include "old_data/db/core/db_mgr.h"
#include "old_data/db/core/mysql.h"
#include "old_data/db/inventory/title_book_payload.h"
#include "infra/network/packet/stream.h"

#include <cstring>
#include <cstdio>

namespace {

const unsigned int kGeneralCompressedBytes = 5136u;
const unsigned int kSpecificCompressedBytes = 14652u;
const unsigned int kDespairCompressedBytes = 8796u;
const unsigned int kEventCompressedBytes = 4404u;
// MySQL's legacy blob buffers have 24577 bytes; escaping can double size.
const unsigned int kMaximumEscapableBlobBytes = 12288u;
const int kMaximumQueryBytes = 24575;
const char kSaveTitleBookQuery[] =
    "INSERT INTO charac_titlebook(charac_no, general_section, specific_section, despair, event) "
    "VALUES(%u, '%s','%s','%s','%s') ON DUPLICATE KEY UPDATE "
    "general_section=VALUES(general_section), specific_section=VALUES(specific_section), "
    "despair=VALUES(despair), event=VALUES(event)";

}  // namespace

// IDA_EA: 0x844F82E
// IDA_NAME: _ZN16DB_SaveTitleBookC2Ev
// DEMANGLED: DB_SaveTitleBook::DB_SaveTitleBook(void)
DB_SaveTitleBook::DB_SaveTitleBook() : DBDispatcher() {}

// IDA_EA: 0x845FAEA
// IDA_NAME: _ZN16DB_SaveTitleBookD2Ev
// DEMANGLED: DB_SaveTitleBook::~DB_SaveTitleBook()
// IDA_EA: 0x845FB1A
// IDA_NAME: _ZN16DB_SaveTitleBookD0Ev
// DEMANGLED: DB_SaveTitleBook::~DB_SaveTitleBook()
DB_SaveTitleBook::~DB_SaveTitleBook() {}

// IDA_EA: 0x840DB00
// IDA_NAME: _ZN16DB_SaveTitleBook8dispatchEiiP6Stream
// DEMANGLED: DB_SaveTitleBook::dispatch(int,int,Stream *)
bool DB_SaveTitleBook::dispatch(int signal, int user_idx, Stream* stream) {
  (void)signal;
  (void)user_idx;

  if (stream == 0 || !stream->enable_out(sizeof(stTitleBook_Save)) || GlobalData::s_db_mgr == 0) {
    return false;
  }
  stTitleBook_Save* const payload = stream->GetOutBuffer<stTitleBook_Save>();
  if (payload == 0) {
    return false;
  }
  gm_legacy_save_ack::DatabaseReceipt ack(stream, signal, user_idx, payload, sizeof(*payload));
  if (!ack.Allowed())
    return false;
  gm_web_job_legacy::WriteGuard write_guard;
  if (!write_guard.AcquireRouted(user_idx, 0, payload->charac_no))
    return false;
  MySQL* const db_handle = GlobalData::s_db_mgr->GetDBHandle(static_cast<ENUM_DB_HANDLE_IDX>(2),
                                                             static_cast<ENUM_SERVER_GROUP>(0));
  if (db_handle == 0) {
    return false;
  }

  char general_blob[kGeneralCompressedBytes];
  std::memset(general_blob, 0, sizeof(general_blob));
  unsigned int general_len = sizeof(general_blob);
  if (compress_zip(general_blob,
                   general_len,
                   reinterpret_cast<const char*>(payload->general_section),
                   sizeof(payload->general_section)) != 1 ||
      general_len == 0 || general_len > sizeof(general_blob)) {
    return false;
  }

  char specific_blob[kSpecificCompressedBytes];
  std::memset(specific_blob, 0, sizeof(specific_blob));
  unsigned int specific_len = sizeof(specific_blob);
  if (compress_zip(specific_blob,
                   specific_len,
                   reinterpret_cast<const char*>(payload->specific_section),
                   sizeof(payload->specific_section)) != 1 ||
      specific_len == 0 || specific_len > sizeof(specific_blob)) {
    return false;
  }

  char despair_blob[kDespairCompressedBytes];
  std::memset(despair_blob, 0, sizeof(despair_blob));
  unsigned int despair_len = sizeof(despair_blob);
  if (compress_zip(despair_blob,
                   despair_len,
                   reinterpret_cast<const char*>(payload->despair),
                   sizeof(payload->despair)) != 1 ||
      despair_len == 0 || despair_len > sizeof(despair_blob)) {
    return false;
  }

  char event_blob[kEventCompressedBytes];
  std::memset(event_blob, 0, sizeof(event_blob));
  unsigned int event_len = sizeof(event_blob);
  if (compress_zip(event_blob,
                   event_len,
                   reinterpret_cast<const char*>(payload->event),
                   sizeof(payload->event)) != 1 ||
      event_len == 0 || event_len > sizeof(event_blob)) {
    return false;
  }

  if (general_len > kMaximumEscapableBlobBytes || specific_len > kMaximumEscapableBlobBytes ||
      despair_len > kMaximumEscapableBlobBytes || event_len > kMaximumEscapableBlobBytes) {
    return false;
  }
  char* event = db_handle->blob_to_str(3, event_blob, event_len);
  char* despair = db_handle->blob_to_str(2, despair_blob, despair_len);
  char* specific = db_handle->blob_to_str(1, specific_blob, specific_len);
  char* general = db_handle->blob_to_str(0, general_blob, general_len);
  if (event == 0 || despair == 0 || specific == 0 || general == 0) {
    return false;
  }
  // set_query uses an unbounded legacy formatter before it checks length.
  // Measure first, so an incompressible snapshot cannot corrupt its buffer.
  const int query_bytes = std::snprintf(
      0, 0, kSaveTitleBookQuery, payload->charac_no, general, specific, despair, event);
  if (query_bytes < 0 || query_bytes > kMaximumQueryBytes) {
    return false;
  }

  // These are absolute snapshots. An unchanged UPDATE affects zero rows;
  // it does not mean the primary-key row is missing. Save atomically, and
  // propagate real SQL failures instead of retrying them as an INSERT.
  if (!db_handle->set_query(
          kSaveTitleBookQuery, payload->charac_no, general, specific, despair, event)) {
    return false;
  }
  ack.BeforeWrite();
  const bool saved = write_guard.Finish(db_handle->exec(true) == true);
  return ack.Finish(saved && write_guard.StorageCommitted());
}


