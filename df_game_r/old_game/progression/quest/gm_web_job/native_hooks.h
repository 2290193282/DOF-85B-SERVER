#ifndef CN12_GM_WEB_NATIVE_HOOKS_H_
#define CN12_GM_WEB_NATIVE_HOOKS_H_

#include "old_game/progression/quest/gm_web_job/job_runtime.h"
#include "old_data/db/character/gm_reward_owner/mysql_reward_store.h"
#include "old_game/progression/quest/gm_reward_owner/achievement_projector.h"
#include "old_game/progression/quest/gm_reward_owner/account_quest_projector.h"
#include "old_game/progression/quest/gm_reward_owner/completion_projector.h"

#include <map>
#include <mutex>
#include <set>

namespace gm_web_job {

struct NativeConfiguration {
  Digest pvf_hash;
  Digest rule_hash;
  bool ordinary_enabled;
  bool closed_delivery_topology_audited;
  bool native_periodic_policy_audited;
  bool exp_effect_consumers_audited;
  bool account_enabled;
  NativeConfiguration();
};

bool MergeNativeAccountEligibility(const Bytes& canonical_character_clear,
                                   const gm_reward_owner::AccountQuestImage&,
                                   Bytes& eligibility_only);

// These are trusted runtime/transport boundaries, not browser booleans.
// Every Q6 method receives immutable identity/payload only, NEVER CUser.
// Root installs concrete login UID proof, legacy drain, native effect and
// audit/durability consumers; default configuration enables no operation.
class NativeRuntime {
public:
  virtual ~NativeRuntime();
  virtual uint64_t MonotonicMilliseconds() const = 0;
  virtual bool IngressOpen() const = 0;
  virtual bool ResolveAuthenticatedUid(CUser*, uint64_t&) const = 0;
  virtual bool OtherNativeOwnerBusy(CUser*) const = 0;
  virtual bool FreezeBeforeSnapshot(CUser*, const Identity&, bool recovery) = 0;
  virtual bool ReleaseFrozen(CUser*, const Identity&, bool load) = 0;
  virtual bool
  CompletedStorageProof(const Identity&, const Digest&, const Digest&, uint64_t revision) const = 0;
  virtual bool FrozenIntentAccepted(CUser*, const Identity&, const Intent&, const Digest&) = 0;
  virtual Result PreflightEffects(CUser*, const Intent&) const = 0;
  virtual Result
  ReserveAchievementIdentities(CUser*,
                               const Identity&,
                               const Request&,
                               const gm_reward_owner::AchievementRule&,
                               std::vector<gm_reward_owner::AchievementGuidReservation>&) = 0;
  virtual Result QuoteEquipmentMail(CUser*,
                                    const Identity&,
                                    const Intent&,
                                    uint32_t source,
                                    uint32_t item_id,
                                    uint64_t count,
                                    std::vector<Bytes>&) = 0;
  virtual Result
  PreflightAccountCache(CUser*, const Identity&, const Intent&, const Digest&, uint64_t) const = 0;
  virtual Result
  ApplyAccountCache(CUser*, const Identity&, const Intent&, const Digest&, uint64_t) = 0;
  virtual bool ScheduleEffects(const Identity& current, const Intent& frozen, const Digest&) = 0;
  virtual Result ConfirmImmutableEffect(const Identity& accepted,
                                        const gm_reward_owner::EffectIntent&) const = 0;
  virtual bool
  LegacyStorageDurable(const Identity& accepted, const Digest&, const Digest&) const = 0;
  virtual bool
  LegacyStorageProofValid(const Identity& accepted, const Digest&, const Digest&) const = 0;
  virtual bool PublishAudit(
      CUser*, const Identity&, const Digest& job, uint16_t node, Result, bool whole_batch) = 0;
  virtual void Detached(const Identity&) = 0;
};

// Registered on DispatchThread; Q6 uses only copied immutable read envelopes.
// A first frame must pass the actual kind20 completion before SELECT; later
// chunks require the first SELECT's exact hash/size/nonce and envelope.
class NativeSnapshotGate : public gm_web_job_db::SnapshotReadGate {
public:
  bool Register(const gm_web_job_db::Message&);
  void Detach(const Identity&);
  bool HasRegistration(const Identity&, const Digest& job) const;
  virtual bool AuthorizeSnapshotRead(const gm_web_job_db::Message&) const;
  virtual bool RecordLegacyDrained(const gm_web_job_db::Message&);
  virtual bool BindSnapshotHash(const gm_web_job_db::Message&, const Digest&, uint32_t size);

private:
  struct Permit {
    gm_web_job_db::Message first;
    bool drained;
    Digest hash;
    uint32_t size;
  };

  mutable std::mutex mutex_;
  std::map<uint64_t, Permit> permits_;
};

class NativeHooks : public Hooks, public gm_reward_db::AccessGate {
public:
  struct ImmutablePublication {
    Identity current;
    Digest job;
    Digest request_hash;
    Intent accepted;
    Digest hash;
    bool frozen;
    bool projected;
    uint64_t revision;
  };

  NativeHooks(NativeRuntime&, const NativeConfiguration&);
  NativeSnapshotGate& SnapshotGate();
  bool SnapshotPublication(const Identity&,
                           const Digest& key,
                           const Digest& hash,
                           ImmutablePublication&) const;
  virtual uint64_t MonotonicMilliseconds() const;
  virtual bool IngressOpen() const;
  virtual bool ResolveAuthenticatedUid(CUser*, uint64_t&) const;
  virtual bool Capture(CUser*, uint64_t, uint64_t, Identity&) const;
  virtual bool MayStart(CUser*) const;
  virtual bool Freeze(CUser*, const Identity&, bool);
  virtual Result BuildAuditedStep(CUser*, const Identity&, const Request&, Intent&);
  virtual bool SnapshotReadAllowed(const Identity&, const Digest&) const;
  virtual bool RegisterSnapshotRead(CUser*, const gm_web_job_db::Message&);
  virtual bool AcceptSnapshotDomain(CUser*,
                                    const Identity&,
                                    uint16_t,
                                    const std::vector<gm_reward_owner::Cell>&);
  virtual bool AcceptOwnerState(CUser*, const Identity&, const gm_web_job_db::OwnerStateFacts&);
  virtual bool
  AcceptEntitlementState(CUser*, const Identity&, const gm_web_job_db::EntitlementFacts&);
  virtual bool ScheduleDurableOutbox(const Identity&, const Digest&, const Digest&);
  // Root recovery caller supplies the already reader-verified immutable
  // accepted intent here before ScheduleDurableOutbox (never re-quote it).
  bool AcceptFrozenIntent(CUser*, const Identity& current, const Intent&, const Digest&);
  virtual bool RebaseLiveAndCache(CUser*, const Identity&, const Intent&, const Digest&, uint64_t);
  virtual bool
  PublishCompleted(CUser*, const Identity&, const Intent&, const Digest&, uint64_t, bool);
  virtual bool PublishRejected(CUser*, const Identity&, const Digest&, Result);
  virtual bool PublishFinished(CUser*, const Identity&, const Request&);
  virtual bool ReleaseFreeze(CUser*, const Identity&, bool);
  virtual void Detached(CUser*, const Identity&);

  // Q6-safe access proof: immutable publications, not hooks/Owner::states_
  // and not getters of a live CUser on the worker thread.
  virtual bool
  Authorize(const Identity&, const Digest& job, const Digest& plan, bool recovery) const;
  virtual bool ProjectionRebased(const Identity&, const Digest&, const Digest&) const;
  virtual bool LegacyStorageDurable(const Identity&, const Digest&, const Digest&) const;
  virtual bool LegacyStorageProofValid(const Identity&, const Digest&, const Digest&) const;
  virtual Result ConfirmEffect(const Identity&, const gm_reward_owner::EffectIntent&) const;
  virtual Result PreflightEffect(const Intent&, const gm_reward_owner::EffectIntent&) const;

private:
  struct State {
    Identity identity;
    Digest job;
    Digest request_hash;
    bool frozen;
    bool owner_loaded;
    gm_web_job_db::OwnerStateFacts owner;
    std::map<uint16_t, std::vector<gm_reward_owner::Cell>> domains;
    std::map<std::string, gm_web_job_db::EntitlementFacts> entitlements;
    std::set<uint16_t> finished;
    std::map<uint16_t, gm_reward_owner::AchievementRule> achievement_rules;
    std::map<uint16_t, gm_reward_owner::AccountQuestRule> account_rules;
    std::map<uint16_t, gm_reward_owner::CompletionRule> completion_rules;
    Intent intent;
    Digest hash;
    uint64_t projected_revision;
    State();
  };

  struct Publication {
    Identity current;
    Digest job;
    Intent accepted;
    Digest hash;
    Digest request_hash;
    bool frozen;
    bool projected;
    uint64_t revision;
  };

  State* Matched(CUser*, const Identity&);
  const State* Matched(CUser*, const Identity&) const;
  bool PublishImmutable(const State&);
  NativeRuntime& runtime_;
  const NativeConfiguration configuration_;
  NativeSnapshotGate snapshot_gate_;
  std::map<CUser*, State> states_; // owner thread only
  mutable std::mutex publications_mutex_;
  std::map<int, Publication> publications_;
};

} // namespace gm_web_job
#endif
