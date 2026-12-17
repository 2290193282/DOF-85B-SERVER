#include "old_game/progression/quest/gm_web_job/job_runtime.h"
#include "old_game/progression/quest/gm_web_job/native_load_publication.h"
#include "old_game/progression/quest/gm_web_job/legacy_save_ack.h"
#include "old_game/progression/quest/gm_reward_owner/native_projector.h"

#include <cstring>

namespace gm_web_job {
namespace {

class NativeTransport : public Transport {
public:
  virtual bool Read(const gm_web_job_db::Message& message) {
    return (message.operation == gm_web_job_db::kReadDomain || message.operation == gm_web_job_db::kReadOwnerState ||
        message.operation == gm_web_job_db::kReadEntitlementState) &&
        message.chunk_offset == 0u ?
        gm_web_job_db::QueueSnapshotAfterLegacy(message) : gm_web_job_db::Queue(message);
  }


  virtual bool Reward(const gm_reward_db::Message& message, bool fenced) {
    return fenced ? gm_reward_db::QueueLegacyFence(message) : gm_reward_db::Queue(message);
  }


};

NativeTransport transport;
Owner* owner = 0;

}  // namespace

bool Configure(Hooks& hooks, const Capabilities& capabilities) {
  if (owner || !capabilities.Ready()) return false;
  owner = new Owner(hooks, transport, capabilities);
  return owner->Enabled();
}


Owner* Instance() {
  return owner;
}


bool BindOwnerThread() {
  const bool bound = owner && owner->BindOwnerThread();
  if (bound)
    (void)gm_legacy_save_ack::BindOwnerThread();
  return bound;
}


bool CaptureLiveSession(CUser* user, uint64_t uid, uint64_t epoch, Identity& identity) {
  return gm_reward_owner::CaptureSession(user, uid, epoch, identity);
}


bool HasPendingUser(int routing_user) {
  return owner && owner->HasPendingUser(routing_user);
}


bool CanMutate(CUser* user) {
  return gm_legacy_save_ack::CanMutate(user) && (!owner || owner->CanMutate(user));
}


bool CanSaveSnapshot(CUser* user) {
  // Disjoint normal save kinds may queue together. ACK::Prepare rejects
  // overlapping snapshots; its stronger AnyPending check is for GM ingress.
  return gm_legacy_save_ack::CanMutate(user) && (!owner || owner->CanSaveSnapshot(user));
}


bool CanPublishCharacterLoad(CUser* user) {
  return !owner || owner->CanPublishCharacterLoad(user);
}


void ResetLiveSidecar(CUser* user) {
  if (owner)
    owner->Detach(user);
  gm_legacy_save_ack::ResetLiveSidecar(user);
}


void Tick() {
  gm_legacy_save_ack::Tick();
  if (owner)
    owner->Tick();
  TickNativeLoadPublication();
}


int InterJobRead::dispatch_sig(CUser* user, char* payload, int size) {
  if (!owner || !user || !payload || size != static_cast<int>(sizeof(gm_web_job_db::Message))) return 0;
  gm_web_job_db::Message reply;
  std::memcpy(&reply, payload, sizeof(reply));
  (void)owner->OnReadReply(user, reply);
  return 0;
}


int InterReward::dispatch_sig(CUser* user, char* payload, int size) {
  if (!owner || !user || !payload || size != static_cast<int>(sizeof(gm_reward_db::Message))) return 0;
  gm_reward_db::Message reply;
  std::memcpy(&reply, payload, sizeof(reply));
  (void)owner->OnRewardReply(user, reply);
  return 0;
}


}  // namespace gm_web_job
