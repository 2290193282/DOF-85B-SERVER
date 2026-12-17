#ifndef CN12_GM_WEB_NATIVE_LOAD_PUBLICATION_H_
#define CN12_GM_WEB_NATIVE_LOAD_PUBLICATION_H_

#include "old_game/progression/quest/gm_web_job/job_runtime.h"
#include "old_data/db/character/gm_web_job/legacy_writer_gate.h"
#include "old_game/player/core/character_messages.h"
#include "old_game/progression/quest/gm_reward_owner/account_quest_projector.h"

#include <map>

struct SIG_LOAD_ETC;

namespace gm_web_job_raw { struct Message; }

namespace gm_web_job {

class NativeFrozenIntentSink {
public:
  virtual ~NativeFrozenIntentSink();
  virtual bool AcceptedFrozen(CUser*, const Identity&, const Intent&, const Digest&) = 0;
  virtual bool RecoveryReleased(CUser*, const Identity&) = 0;
  virtual void Detached(const Identity&) = 0;
};

class NativePrivateRawLoadBridge {
public:
  virtual ~NativePrivateRawLoadBridge();
  // DispatchThread only. The concrete runtime copies an existing immutable
  // permit; the main load owner cannot manufacture a worker authorization.
  virtual bool CopyPrivateRawLoadProof(const Identity&, const Digest&, const Digest&,
      uint8_t section, gm_web_job_legacy::RecoveryLoadProof&) const = 0;
  virtual bool RegisterPrivateRawRead(const gm_web_job_raw::Message&) = 0;
  virtual bool CopyPrivateOwnerPairProof(const Identity&,
      gm_web_job_legacy::RecoveryLoadProof&) const = 0;
  virtual bool RegisterPrivateOwnerPairRead(const gm_web_job_raw::Message&) = 0;
};

// Pure chunk assembler. It binds every domain to the complete current actor,
// immutable old-actor intent, permit, nonce, snapshot hash and exact image.
// It never reads a CUser and never mutates player/database state.
class NativeRawStage {
public:
  NativeRawStage();
  bool Begin(const Identity&, const Intent&, const Digest&, uint16_t skill_domain = gm_reward_owner::kOrdinarySkill);
  bool Register(const gm_web_job_legacy::RecoveryLoadProof&, uint16_t domain, uint64_t nonce);
  bool Accept(const gm_web_job_raw::Message&);
  bool Complete() const;
  bool ReadyFor(const Identity&, const Digest&, const Digest&) const;
  bool Request(uint16_t domain, gm_web_job_raw::Message&) const;
  const std::map<uint16_t, std::vector<gm_reward_owner::Cell> >& Images() const;
  void Clear();

private:
  struct Read {
    gm_web_job_legacy::RecoveryLoadProof proof;
    uint64_t nonce;
    uint32_t size;
    Digest snapshot_hash;
    Bytes bytes;
    std::vector<gm_reward_owner::Cell> cells;
    bool complete;
    Read();
  };
  bool active_;
  Identity current_;
  Intent accepted_;
  Digest hash_;
  std::map<uint16_t, Read> reads_;
  std::map<uint16_t, std::vector<gm_reward_owner::Cell> > images_;
};

// No old reply is retained for replay. After terminal NoPending, Tick queues
// the original typed selection through the normal authoritative DB fan-out.
class NativeLoadPublication : public NativeFrozenIntentSink,
                              public gm_reward_owner::AccountQuestCacheAuthority {
public:
  NativeLoadPublication(Owner&, NativePrivateRawLoadBridge&);
  bool BeginSelection(CUser*, const MSG_CHARAC_SELECT&);
  bool AllowOrdinaryLoad(CUser*, uint8_t section, uint32_t character);
  bool DeferOrdinaryEtc(CUser*, const SIG_LOAD_ETC&);
  bool CompleteOrdinaryLoad(CUser*, uint8_t section);
  bool NormalReady(CUser*, const Identity&) const;
  bool ConsumePureSelection(CUser*);
  bool OnPrivateRawReply(CUser*, const gm_web_job_raw::Message&);
  bool PendingRecipient(CUser*, uint32_t&) const;
  void Tick();
  virtual bool AcceptedFrozen(CUser*, const Identity&, const Intent&, const Digest&);
  virtual bool RecoveryReleased(CUser*, const Identity&);
  virtual void Detached(const Identity&);
  virtual bool Authorize(CUser*, const gm_reward_owner::AccountQuestCacheProjection&) const;

private:
  friend bool NativeLoadPublicationInstalled();
  enum Phase { kRecovering, kResumeReady, kNormalLoading, kPublished, kDetached, kBlocked };
  struct State {
    Identity identity;
    MSG_CHARAC_SELECT selection;
    NativeRawStage raw;
    Phase phase;
    bool materialized;
    bool pure_selection;
    uint32_t started_sections;
    uint32_t completed_sections;
    uint64_t retry_after;
    Bytes fresh_etc;
    bool fresh_etc_queued;
    gm_web_job_legacy::RecoveryLoadProof owner_pair_proof;
    uint64_t owner_pair_nonce;
    uint32_t owner_pair_size;
    Digest owner_pair_hash;
    Bytes owner_pair_bytes;
    gm_web_job_db::OwnerStateFacts owner_pair_facts;
    bool owner_pair_pending;
    bool owner_pair_ready;
    State();
  };
  bool Matched(CUser*, const State&) const;
  bool Materialize(CUser*, State&, const Intent&, const Digest&);
  bool QueueOwnerPair(State&);
  bool AcceptOwnerPair(State&, const gm_web_job_raw::Message&);
  Owner& owner_;
  NativePrivateRawLoadBridge& bridge_;
  std::map<CUser*, State> states_;
  uint64_t sequence_;
};

bool ConfigureNativeLoadPublication(NativeLoadPublication&);
// Startup immutable wiring only; Q6 may inspect this without a live CUser.
bool NativeLoadPublicationInstalled();
bool NativeLoadPublicationNormalReady(CUser*, const Identity&);
bool NativeLoadPublicationPendingRecipient(CUser*, uint32_t&);
bool BeginNativeLoadSelection(CUser*, const MSG_CHARAC_SELECT&);
bool AllowNativeOrdinaryLoad(CUser*, uint8_t section, uint32_t character);
bool DeferNativeOrdinaryEtc(CUser*, const SIG_LOAD_ETC&);
bool CompleteNativeOrdinaryLoad(CUser*, uint8_t section);
bool ConsumeNativePureSelection(CUser*);
void TickNativeLoadPublication();

class InterPrivateRawLoad : public ISigDispatcher {
public:
  virtual int dispatch_sig(CUser*, char*, int);
};

}  // namespace gm_web_job
#endif
