#ifndef CN12_GM_WEB_NATIVE_RUNTIME_H_
#define CN12_GM_WEB_NATIVE_RUNTIME_H_

#include "old_game/progression/quest/gm_web_job/native_hooks.h"
#include "old_game/progression/quest/gm_web_job/native_audit.h"
#include "old_data/db/character/gm_web_job/legacy_writer_gate.h"
#include "old_game/progression/quest/gm_reward_owner/account_quest_projector.h"
#include "old_game/progression/quest/gm_web_job/native_load_publication.h"
#include "old_data/db/character/gm_web_job/private_raw_load.h"
#include "old_game/progression/quest/gm_web_job/native_guid_helper.h"

namespace gm_web_job {

struct NativeRuntimeConfiguration {
  Capabilities capabilities;
  gm_web_job_db::Configuration reader;
  gm_reward_db::Integration reward;
  bool registry_783_verified;
  NativeFrozenIntentSink* frozen_sink;
  bool closed_canonical_baseline_audited;
  bool registry_779_verified;
  NativeRuntimeConfiguration();
};

// Main-thread CUser state and Q6 immutable state are deliberately separate.
// Root binds this once, after Configure(Hooks,..), then binds Owner on the
// actual DispatchThread. Every default capability remains closed.
class ConcreteNativeRuntime : public NativeRuntime,
                              public NativeAuditGate,
                              public gm_web_job_legacy::RecoveryLoadGate,
                              public NativePrivateRawLoadBridge,
                              public gm_web_job_raw::ReadGate,
                              public gm_web_job_guid::Gate,
                              public gm_web_job_guid::GuidReservationAuthority,
                              public gm_reward_owner::AccountQuestCacheAuthority {
public:
  explicit ConcreteNativeRuntime(const NativeRuntimeConfiguration&);
  bool Bind(NativeHooks&, Owner&);
  bool Bind(NativeHooks&, Owner&, NativeFrozenIntentSink&);
  virtual bool CopyPrivateRawLoadProof(const Identity&,
                                       const Digest&,
                                       const Digest&,
                                       uint8_t,
                                       gm_web_job_legacy::RecoveryLoadProof&) const;
  virtual bool RegisterPrivateRawRead(const gm_web_job_raw::Message&);
  virtual bool CopyPrivateOwnerPairProof(const Identity&,
                                         gm_web_job_legacy::RecoveryLoadProof&) const;
  virtual bool RegisterPrivateOwnerPairRead(const gm_web_job_raw::Message&);
  virtual bool AuthorizeOwnerPairRead(const gm_web_job_raw::Message&, MySQL*) const;
  virtual bool AuthorizeRead(const gm_web_job_raw::Message&, MySQL*, Intent&) const;
  virtual bool RecordLegacyDrained(const gm_web_job_raw::Message&);
  virtual bool BindSnapshotHash(const gm_web_job_raw::Message&, const Digest&, uint32_t);
  virtual bool AllowUnaffectedBaseline(const gm_web_job_raw::Message&, const Intent&) const;
  // Root calls only after an immutable accepted journal was read, before
  // queuing the separate side-effect-free raw baseline materializers.
  bool PublishPrivateRawLoadPermits(CUser*, const Identity&, const Digest&, const Digest&);
  virtual bool FindPrivateRawLoad(int,
                                  const gm_web_job_legacy::Route&,
                                  uint8_t,
                                  gm_web_job_legacy::RecoveryLoadProof&) const;
  virtual bool AuthorizePrivateRawLoad(MySQL*,
                                       const gm_web_job_legacy::Route&,
                                       const gm_web_job_legacy::RecoveryLoadProof&) const;
  virtual uint64_t MonotonicMilliseconds() const;
  virtual bool IngressOpen() const;
  virtual bool ResolveAuthenticatedUid(CUser*, uint64_t&) const;
  virtual bool OtherNativeOwnerBusy(CUser*) const;
  virtual bool FreezeBeforeSnapshot(CUser*, const Identity&, bool recovery);
  virtual bool ReleaseFrozen(CUser*, const Identity&, bool load);
  virtual bool CompletedStorageProof(const Identity&, const Digest&, const Digest&, uint64_t) const;
  virtual bool FrozenIntentAccepted(CUser*, const Identity&, const Intent&, const Digest&);
  virtual Result PreflightEffects(CUser*, const Intent&) const;
  virtual Result
  ReserveAchievementIdentities(CUser*,
                               const Identity&,
                               const Request&,
                               const gm_reward_owner::AchievementRule&,
                               std::vector<gm_reward_owner::AchievementGuidReservation>&);
  virtual Result QuoteEquipmentMail(
      CUser*, const Identity&, const Intent&, uint32_t, uint32_t, uint64_t, std::vector<Bytes>&);
  virtual bool AuthorizeGuidRequest(const gm_web_job_guid::Message&) const;
  virtual bool AcceptGuidReply(CUser*, const gm_web_job_guid::Message&);
  virtual bool
  AuthorizeCapturedGuid(const Identity&, const Digest&, const Digest&, const Bytes&) const;
  virtual Result
  PreflightAccountCache(CUser*, const Identity&, const Intent&, const Digest&, uint64_t) const;
  virtual Result ApplyAccountCache(CUser*, const Identity&, const Intent&, const Digest&, uint64_t);
  virtual bool Authorize(CUser*, const gm_reward_owner::AccountQuestCacheProjection&) const;
  virtual bool ScheduleEffects(const Identity&, const Intent&, const Digest&);
  virtual Result ConfirmImmutableEffect(const Identity&,
                                        const gm_reward_owner::EffectIntent&) const;
  virtual bool LegacyStorageDurable(const Identity&, const Digest&, const Digest&) const;
  virtual bool LegacyStorageProofValid(const Identity&, const Digest&, const Digest&) const;
  virtual bool PublishAudit(CUser*, const Identity&, const Digest&, uint16_t, Result, bool);
  virtual void Detached(const Identity&);
  virtual bool AuthorizeAudit(const NativeAuditMessage&) const;
  virtual bool AcceptAuditReply(CUser*, const NativeAuditMessage&);

private:
  struct Frozen {
    Identity identity;
    bool recovery;
  };

  struct StorageProof {
    Identity current;
    Digest key;
    Digest hash;
    Bytes postimages;
    uint32_t db2_mask;
    uint32_t db3_mask;
  };

  struct AuditPending {
    NativeAuditMessage message;
    bool acknowledged;
    uint64_t sent_at;
  };

  struct RawLoadPermit {
    gm_web_job_legacy::RecoveryLoadProof proof;
    uint64_t expires_at;
  };

  struct RawReadPermit {
    gm_web_job_raw::Message first;
    bool drained;
    Digest snapshot;
    uint32_t size;
    uint64_t expires_at;
  };

  struct OwnerPairPermit {
    Identity current;
    uint64_t token;
  };

  struct GuidPending {
    gm_web_job_guid::Message request;
    gm_web_job_guid::Snapshot snapshot;
    bool completed;
    Result last_result;
    uint64_t sent_at;
  };

  bool OnOwnerThread() const;
  CUser* FrozenUser(const Identity&) const;
  bool ReadPostimages(
      const NativeHooks::ImmutablePublication&, Intent&, Bytes&, uint32_t&, uint32_t&) const;
  bool SubmitAchievementMails(CUser*, const Identity&, const Intent&) const;
  Result NativeItemSnapshot(CUser*,
                            const Identity&,
                            const Digest& job,
                            const Digest& request_hash,
                            const Digest& business,
                            const gm_reward_owner::AchievementItemRule&,
                            uint16_t purpose,
                            gm_web_job_guid::Snapshot&);
  const NativeRuntimeConfiguration configuration_;
  NativeHooks* hooks_;
  Owner* owner_;
  NativeFrozenIntentSink* frozen_sink_;
  std::map<CUser*, Frozen> frozen_; // DispatchThread only; never visited by Q6.
  mutable std::mutex proof_mutex_;
  mutable std::map<std::string, StorageProof> storage_proofs_;
  mutable std::mutex audit_mutex_;
  std::map<std::string, AuditPending> audit_pending_;
  mutable std::mutex raw_load_mutex_;
  std::map<std::string, RawLoadPermit> raw_load_permits_;
  std::map<uint64_t, RawReadPermit> raw_reads_;
  std::map<int, OwnerPairPermit> owner_pair_permits_;
  mutable std::mutex guid_mutex_;
  std::map<std::string, GuidPending> guid_pending_;
  uint64_t next_nonce_;
};

} // namespace gm_web_job
#endif
