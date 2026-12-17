#include "old_data/db/inventory/db_update_avatar_inventory_expansion_slot_count.h"
#include "old_data/db/character/gm_web_job/legacy_writer_gate.h"

#include "common/config.h"
#include "common/manager/db_mgr.h"
#include "common/manager/global_data.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/log/format/trace.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "old_data/db/core/mysql.h"
#include "old_game/economy/inventory/avatar_inventory_expansion.h"

DB_UpdateAvatarInventoryExpansionSlotCount::
    DB_UpdateAvatarInventoryExpansionSlotCount() {}

DB_UpdateAvatarInventoryExpansionSlotCount::
    ~DB_UpdateAvatarInventoryExpansionSlotCount() {}

bool DB_UpdateAvatarInventoryExpansionSlotCount::dispatch(int signal,
                                                          int user_idx,
                                                          Stream* stream) {
  (void)user_idx;
  if (!stream || signal != avatar_inventory_expansion_db::kDbSignal) {
    return false;
  }

  int server_group = -1;
  unsigned int charac_no = 0;
  int expected_expansion_slot_count = -1;
  int target_expansion_slot_count = -1;
  if (stream->get_binary(&server_group, sizeof(server_group)) != 1 ||
      stream->get_binary(&charac_no, sizeof(charac_no)) != 1 ||
      stream->get_binary(&expected_expansion_slot_count, sizeof(expected_expansion_slot_count)) !=
          1 ||
      stream->get_binary(&target_expansion_slot_count, sizeof(target_expansion_slot_count)) != 1 ||
      stream->length() != 0 || server_group < 0 || charac_no == 0u ||
      !avatar_inventory_expansion::IsValidExpansionSlotCount(expected_expansion_slot_count) ||
      !avatar_inventory_expansion::IsValidExpansionSlotCount(target_expansion_slot_count) ||
      (target_expansion_slot_count != expected_expansion_slot_count &&
       target_expansion_slot_count !=
           expected_expansion_slot_count + oldsrv::config::kAvatarInventoryExpansionSlotStep &&
       target_expansion_slot_count !=
           expected_expansion_slot_count - oldsrv::config::kAvatarInventoryExpansionSlotStep)) {
    return false;
  }

  MySQL* const db_handle = GlobalData::s_db_mgr->GetDBHandle(
      static_cast<ENUM_DB_HANDLE_IDX>(3), static_cast<ENUM_SERVER_GROUP>(server_group));
  if (!db_handle) {
    return false;
  }
  gm_web_job_legacy::WriteGuard write_guard;
  if (!write_guard.AcquireForCharacter(server_group, charac_no))
    return false;
  const bool update_query_set =
      db_handle->set_query("upDate inventory set avatar_inventory_expansion_slot_count=%u "
                           "where charac_no=%u and avatar_inventory_expansion_slot_count=%u",
                           static_cast<unsigned int>(target_expansion_slot_count),
                           charac_no,
                           static_cast<unsigned int>(expected_expansion_slot_count));
  if (update_query_set && db_handle->exec(true) == true && db_handle->getAffectedRowCount() == 1u) {
    return write_guard.Finish(true);
  }

  // affected=0 is successful only for an idempotent replay that already
  // reached target.  A stale expected value must never roll 105 back to 7.
  unsigned int persisted_expansion_slot_count = 0;
  const bool readback_query_set =
      db_handle->set_query("seLect avatar_inventory_expansion_slot_count from inventory "
                           "where charac_no=%u",
                           charac_no);
  if (readback_query_set && db_handle->exec(true) == true && db_handle->get_n_rows() == 1 &&
      db_handle->fetch() == true &&
      db_handle->get_uint(0, persisted_expansion_slot_count) == true &&
      persisted_expansion_slot_count == static_cast<unsigned int>(target_expansion_slot_count)) {
    return write_guard.Finish(true);
  }

  cMyTrace trace(
      "virtual bool DB_UpdateAvatarInventoryExpansionSlotCount::dispatch(int, int, Stream*)", 0, 5);
  trace("avatar inventory expansion CAS failed charac_no=%u expected=%d target=%d persisted=%u",
        charac_no,
        expected_expansion_slot_count,
        target_expansion_slot_count,
        persisted_expansion_slot_count);
  return false;
}


bool DB_UpdateAvatarInventoryExpansionSlotCount::QueueRequest(
    ENUM_SERVER_GROUP server_group,
    int user_idx,
    unsigned int charac_no,
    int expected_expansion_slot_count,
    int target_expansion_slot_count) {
    if (static_cast<int>(server_group) < 0 || charac_no == 0u ||
        !avatar_inventory_expansion::IsValidExpansionSlotCount(
            expected_expansion_slot_count) ||
        !avatar_inventory_expansion::IsValidExpansionSlotCount(
            target_expansion_slot_count) ||
        (target_expansion_slot_count != expected_expansion_slot_count &&
         target_expansion_slot_count !=
             expected_expansion_slot_count +
                 oldsrv::config::kAvatarInventoryExpansionSlotStep &&
         target_expansion_slot_count !=
             expected_expansion_slot_count -
                 oldsrv::config::kAvatarInventoryExpansionSlotStep) ||
        !GlobalData::stream_pool() || !GlobalData::msgq_mgr()) {
        return false;
    }
    Stream* const stream = GlobalData::stream_pool()->Acquire(
        "DB_UpdateAvatarInventoryExpansionSlotCount.cpp", 1);
    if (!stream) {
        return false;
    }
    CStreamGuard guard(stream, true);
    *guard << avatar_inventory_expansion_db::kDbSignal;
    *guard << -1;
    *guard << server_group;
    *guard << charac_no;
    *guard << expected_expansion_slot_count;
    *guard << target_expansion_slot_count;
    const int queued = GlobalData::msgq_mgr()->put(MsgQueueMgr::DB_Q, guard);
    (void)user_idx;
    return queued == 1;
}
