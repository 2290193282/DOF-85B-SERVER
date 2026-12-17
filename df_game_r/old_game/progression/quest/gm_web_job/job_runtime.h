#ifndef CN12_GM_WEB_JOB_RUNTIME_H_
#define CN12_GM_WEB_JOB_RUNTIME_H_

#include "old_data/db/character/gm_web_job/job_reader.h"
#include "old_data/db/legacy_dispatch/sig_dispatcher.h"

#include <map>
#include <thread>

class CUser;

namespace gm_web_job {

struct Capabilities {
  bool registry_781_and_786_installed;
  bool authenticated_uid_resolver_installed;
  bool live_busy_and_mutation_gates_installed;
  bool every_legacy_save_gate_installed;
  bool selection_epoch_and_detach_hooks_installed;
  bool login_cache_publication_barrier_installed;
  bool initial_snapshot_after_legacy_drain_installed;
  bool complete_ordinary_step_builder_installed;
  bool exact_live_and_cache_rebase_installed;
  bool final_drain_and_durable_storage_proofs_installed;
  bool reward_database_configured;
  bool actual_dispatch_owner_thread_bind_installed;
  Capabilities();
  bool Ready() const;
};

// Trusted native integration, never populated from a JSON plan. Returning
// Retry while preparing a snapshot keeps the actor frozen; NoPending is only
// an audited skip/end result, never a newly awarded reward.
class Hooks {
public:
  virtual ~Hooks();
  virtual uint64_t MonotonicMilliseconds() const = 0;
  virtual bool IngressOpen() const = 0;
  virtual bool ResolveAuthenticatedUid(CUser*, uint64_t&) const = 0;
  virtual bool Capture(CUser*, uint64_t uid, uint64_t epoch, Identity&) const = 0;
  virtual bool MayStart(CUser*) const = 0;
  virtual bool Freeze(CUser*, const Identity&, bool recovery) = 0;
  virtual Result BuildAuditedStep(CUser*, const Identity&, const Request&, Intent&) = 0;
  virtual bool SnapshotReadAllowed(const Identity&, const Digest& job) const = 0;
  virtual bool RegisterSnapshotRead(CUser*, const gm_web_job_db::Message&) = 0;
  virtual bool AcceptSnapshotDomain(CUser*, const Identity&, uint16_t, const std::vector<gm_reward_owner::Cell>&) = 0;
  virtual bool AcceptOwnerState(CUser*, const Identity&, const gm_web_job_db::OwnerStateFacts&) = 0;
  virtual bool AcceptEntitlementState(CUser*, const Identity&, const gm_web_job_db::EntitlementFacts&) = 0;
  virtual bool AcceptFrozenIntent(CUser*, const Identity& current, const Intent& accepted, const Digest& hash) = 0;
  virtual bool ScheduleDurableOutbox(const Identity&, const Digest&, const Digest&) = 0;
  virtual bool RebaseLiveAndCache(CUser*, const Identity&, const Intent&, const Digest&, uint64_t revision) = 0;
  virtual bool PublishCompleted(CUser*, const Identity&, const Intent&, const Digest&, uint64_t revision, bool recovery) = 0;
  virtual bool PublishRejected(CUser*, const Identity&, const Digest& job, Result) = 0;
  virtual bool PublishFinished(CUser*, const Identity&, const Request&) = 0;
  virtual bool ReleaseFreeze(CUser*, const Identity&, bool load_publication) = 0;
  virtual void Detached(CUser*, const Identity&) = 0;
};

class Transport {
public:
  virtual ~Transport();
  virtual bool Read(const gm_web_job_db::Message&) = 0;
  virtual bool Reward(const gm_reward_db::Message&, bool legacy_fence) = 0;
};

class Owner {
public:
  Owner(Hooks&, Transport&, const Capabilities&);
  bool Enabled() const;
  // Root calls this from the actual DispatchThread, not startup Configure or HTTP.
  bool BindOwnerThread();
  bool IsOwnerThread() const;
  // Must run before character cache publication. Epoch is allocated locally.
  bool BeginRecovery(CUser*);
  // Only job key/hash selectors enter. The private 781 reply authenticates
  // canonical request bytes and DB ownership; no browser plan is accepted.
  bool BeginJob(CUser*, const Digest& job_key, const Digest& request_hash);
  bool QueueDomainRead(CUser*, uint16_t domain);
  bool QueueOwnerStateRead(CUser*);
  bool QueueEntitlementStateRead(CUser*, uint16_t node, const std::string& period, uint8_t node_kind = 1, uint8_t scope = 1);
  bool OnReadReply(CUser*, const gm_web_job_db::Message&);
  bool OnRewardReply(CUser*, const gm_reward_db::Message&);
  void Tick();
  void Detach(CUser*);
  bool HasPendingUser(int routing_user) const;
  bool CanMutate(CUser*) const;
  bool CanSaveSnapshot(CUser*) const;
  bool CanPublishCharacterLoad(CUser*) const;
  uint64_t Epoch(CUser*) const;
  bool HasInitialDrainReceipt(CUser*, const Identity&, const Digest& key, const Digest& hash) const;
  bool HasCompletedReceipt(CUser*, const Identity&, const Digest& key,
      const Digest& hash, uint64_t revision) const;
  bool HasReleasedReceipt(CUser*, const Identity&, const Digest& key,
      const Digest& hash, uint64_t revision) const;

private:
  enum Phase { kQuerying, kReadingJob, kBuilding, kReadingDomain, kReadingOwnerState, kReadingEntitlement, kBlockedOwnerState,
               kStagingIntent, kInitialDrain, kRolling, kReadingIntent, kBindingFrozen, kRebasing, kFinalDrain, kPublishing, kIdle };
  struct State {
    CUser* owner_pointer;
    Identity identity;
    Request request;
    Intent intent;
    Digest hash;
    Bytes bytes;
    gm_web_job_db::Message read;
    gm_reward_db::Message reward;
    uint32_t read_size;
    Digest read_hash;
    Phase phase;
    uint64_t completed_revision;
    uint64_t retry_after;
    bool detached;
    bool recovery;
    bool load_ready;
    bool projecting;
    bool owner_state_loaded;
    uint64_t owner_revision;
    bool discovery_pending;
    Digest discovery_after;
    State();
  };
  typedef std::map<CUser*, State> States;
  bool Matches(CUser*, const State&) const;
  bool OtherOwner(const Identity&, CUser*) const;
  bool SendRead(State&, uint8_t operation, const Digest& job, const Digest& key, const Digest& hash,
      uint16_t domain = 0, const Bytes* selectors = 0);
  bool SendReward(State&, uint8_t operation);
  bool StageNext(State&);
  bool Build(CUser*, State&);
  bool BindFrozen(CUser*, State&);
  bool Rebase(CUser*, State&);
  bool Publish(CUser*, State&);
  bool Release(CUser*, State&, bool load);
  Hooks& hooks_;
  Transport& transport_;
  Capabilities capabilities_;
  States states_;
  std::thread::id owner_thread_;
};

// Root installs one game-thread owner during startup. Default has no owner;
// jobs remain disabled and no registry slot is installed by these functions.
bool Configure(Hooks&, const Capabilities&);
Owner* Instance();
bool BindOwnerThread();
bool CaptureLiveSession(CUser*, uint64_t authenticated_uid, uint64_t trusted_epoch, Identity&);
bool HasPendingUser(int routing_user);
bool CanMutate(CUser*);
bool CanSaveSnapshot(CUser*);
bool CanPublishCharacterLoad(CUser*);
void ResetLiveSidecar(CUser*);
void Tick();

class InterJobRead : public ISigDispatcher {
public:
  virtual int dispatch_sig(CUser*, char*, int);
};

class InterReward : public ISigDispatcher {
public:
  virtual int dispatch_sig(CUser*, char*, int);
};

}  // namespace gm_web_job
#endif
