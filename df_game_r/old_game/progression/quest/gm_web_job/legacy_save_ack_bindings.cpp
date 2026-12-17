#include "old_game/progression/quest/gm_web_job/legacy_save_ack.h"
#include "common/manager/global_data.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"

#include <cstring>

namespace gm_legacy_save_ack {


bool QueueAck(const Message& message) {
  BigStreamPool* pool = GlobalData::big_stream_pool();
  MsgQueueMgr* queues = GlobalData::msgq_mgr();
  if (!pool || !queues)
    return false;
  Stream* stream = pool->Acquire(__FILE__, __LINE__);
  if (!stream)
    return false;
  CStreamGuard guard(stream, true);
  if (!stream->enable_in(sizeof(message) + 8u))
    return false;
  *guard << static_cast<int>(kSignal);
  *guard << message.identity.routing_user;
  void* body = guard.GetInBufferUntyped(sizeof(message));
  if (!body)
    return false;
  std::memcpy(body, &message, sizeof(message));
  return queues->put(MsgQueueMgr::DISPATCH_Q, guard) == 1;
}


} // namespace gm_legacy_save_ack
