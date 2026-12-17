#include "old_game/world/region/character_siege_buff.h"
#include "old_data/db/core/mysql.h"

#ifndef CHARACTER_SIEGE_DB_TEST
#include "common/manager/global_data.h"
#include "old_data/db/core/db_mgr.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#endif

#include <climits>
#include <cstring>
#include <locale>
#include <sstream>

namespace character_siege_buff {
namespace {

#ifndef CHARACTER_SIEGE_DB_TEST


bool Send(const Query& message, MsgQueueMgr::QUEUE_IDX queue) {
  StreamPool* pool = GlobalData::stream_pool();
  MsgQueueMgr* queues = GlobalData::msgq_mgr();
  if (!pool || !queues)
    return false;
  Stream* stream = pool->Acquire(__FILE__, __LINE__);
  if (!stream)
    return false;
  CStreamGuard guard(stream, true);
  *guard << kSignal;
  *guard << (queue == MsgQueueMgr::DISPATCH_Q ? -1 : message.uid);
  Query* output = reinterpret_cast<Query*>(guard.GetInBufferUntyped(sizeof(Query)));
  if (!output)
    return false;
  *output = message;
  return queues->put(queue, guard) == 1;
}


#endif

} // namespace


bool QueryValid(const Query& query) {
  return query.magic == kMagic && query.uid >= 0 && query.group >= 0 && query.group < 18 &&
         query.unique && query.account && query.account <= INT_MAX && query.character &&
         query.character <= INT_MAX && query.generation && query.sequence;
}


bool ReadConfiguration(MySQL* database, Query& query) {
  query.code = 1;
  query.enabled = 0;
  if (!database || !QueryValid(query))
    return false;
  std::ostringstream sql;
  sql.imbue(std::locale::classic());
  sql << "SELECT enabled FROM taiwan_login.cn12_character_siege_buff WHERE server_group="
      << query.group << " AND charac_no=" << query.character;
  if (!database->set_query("%s", sql.str().c_str()) || !database->exec_redacted() ||
      !database->is_valid_col(0) || database->is_valid_col(1))
    return false;
  const int rows = database->get_n_rows();
  if (rows == 0) {
    query.code = 0;
    return true;
  }
  if (rows != 1 || !database->fetch() || !database->is_valid_data(0) ||
      database->get_binary_length(0) != 1)
    return false;
  char enabled[2] = {};
  if (!database->get_str(0, enabled, sizeof(enabled)) || (enabled[0] != '0' && enabled[0] != '1') ||
      enabled[1] != 0)
    return false;
  query.enabled = enabled[0] == '1';
  query.code = 0;
  return true;
}


#ifndef CHARACTER_SIEGE_DB_TEST


bool Queue(const Query& query) {
  return QueryValid(query) && query.code == 0 && query.enabled == 0 &&
         Send(query, MsgQueueMgr::FEATURE_DB_Q);
}


bool Database::dispatch(int signal, int uid, Stream* stream) {
  if (signal != kSignal || !stream || stream->length() != sizeof(Query))
    return false;
  Query query;
  std::memcpy(&query, stream->get_buffer(), sizeof(query));
  if (!QueryValid(query) || uid != query.uid || query.code || query.enabled)
    return false;
  MySQL* database = GlobalData::s_db_mgr
                        ? GlobalData::s_db_mgr->GetDBHandleExact(
                              DB_HANDLE_FEATURE_DB2, static_cast<ENUM_SERVER_GROUP>(query.group))
                        : 0;
  (void)ReadConfiguration(database, query);
  return Send(query, MsgQueueMgr::DISPATCH_Q);
}


int Reply::dispatch_sig(CUser*, char* payload, int size) {
  if (payload && size == sizeof(Query)) {
    Query query;
    std::memcpy(&query, payload, sizeof(query));
    if (QueryValid(query) && query.code <= 1 && query.enabled <= 1)
      OnResult(query);
  }
  return 0;
}


#endif

} // namespace character_siege_buff
