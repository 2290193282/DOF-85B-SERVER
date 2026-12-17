#ifndef CN12_GM_WEB_LEGACY_SAVE_ACK_H_
#define CN12_GM_WEB_LEGACY_SAVE_ACK_H_

#include "old_data/db/character/gm_reward_owner/reward_owner_dispatch.h"
#include "old_data/db/legacy_dispatch/sig_dispatcher.h"

class CUser;
class CUserCharacInfo;
class Stream;

namespace gm_legacy_save_ack {

enum {
  kSignal = 775,
  kMagic = 0x31415347u,
  kVersion = 1,
  kKindCount = 12
};

enum Kind {
  kCharInfo = 1u << 0,
  kCharStat = 1u << 1,
  kCharEtc = 1u << 2,
  kCharManage = 1u << 3,
  kCubePremium = 1u << 4,
  kInventory = 1u << 5,
  kCargo = 1u << 6,
  kSkills = 1u << 7,
  kCharacterQuest = 1u << 8,
  kQuestShop = 1u << 9,
  kTitleBook = 1u << 10,
  kAchievement = 1u << 11,
  kAllKinds = (1u << kKindCount) - 1u
};

enum Outcome {
  kSucceeded = 1,
  kNotWritten = 2,
  kUncertain = 3
};

#pragma pack(push, 1)

struct Message {
  uint32_t magic;
  uint16_t version;
  uint8_t outcome;
  uint8_t reserved;
  gm_reward_db::IdentityWire identity;
  uint64_t nonce;
  uint32_t kind_mask;
  uint8_t payload_hash[32];
};

#pragma pack(pop)
static_assert(sizeof(Message) == 92, "small independent ACK775; no legacy request expansion");

struct Ticket {
  Message ack;
  uint64_t generations[kKindCount];
  int32_t trade_billion_delta;
  Ticket();
};

class LiveGate {
public:
  virtual ~LiveGate();
  virtual bool Current(CUser*, gm_reward_owner::Identity&) const = 0;
  // Only matching generations may clear their dirty flags. The local delta
  // is never sent on wire; Root applies its normal counter bookkeeping.
  virtual void Confirmed(CUser*, uint32_t matching_kind_mask, const Ticket&) = 0;
  // Uncertain DML must request a trusted fresh reload, not blindly resend a
  // captured old snapshot or a non-idempotent statistic increment.
  virtual void Deferred(CUser*, uint32_t kind_mask, bool uncertain) = 0;
};

bool Configure(LiveGate*, bool producers, bool database_ack, bool inter775, bool dirty_generations);
bool Enabled();
bool BindOwnerThread();
bool RegisterLiveOwner(CUser*,
                       const gm_reward_owner::Identity&,
                       const CUserCharacInfo* base,
                       const void* quest_clear);
void ResetLiveSidecar(CUser*);
void MarkDirty(const CUserCharacInfo*, uint32_t kind_mask);
void MarkQuestDirty(const void* quest_clear);
bool RegisterExpandedOwner(CUser*,
                           const gm_reward_owner::Identity&,
                           const void* object,
                           uint32_t kind_mask);
void MarkExpandedDirty(const void* object);
uint32_t ExpandedKind(const void* object);
bool Prepare(CUser*,
             Stream*,
             int legacy_signal,
             uint32_t kind_mask,
             const void* payload,
             uint32_t payload_size,
             int32_t trade_billion_delta = 0);
void QueueFailed(Stream*);
bool TakeDatabaseTicket(Stream*,
                        int legacy_signal,
                        int routed_user,
                        const void* payload,
                        uint32_t payload_size,
                        Ticket&);
bool CompleteDatabaseTicket(const Ticket&, Outcome);
// Dedicated native binding. Tests supply only this queue transport, not the
// registry/generation/receiver or durable DB outcome logic.
bool QueueAck(const Message&);

class DatabaseReceipt {
public:
  DatabaseReceipt(Stream*, int legacy_signal, int routed_user, const void* payload, uint32_t size);
  ~DatabaseReceipt();
  bool Allowed() const;
  void BeforeWrite();
  bool Finish(bool successful);

private:
  Ticket ticket_;
  bool allowed_;
  bool started_;
  bool finished_;
};

bool OnReply(CUser*, const Message&);
bool CanSaveSnapshot(CUser*);
bool CanMutate(CUser*);
bool BlocksGmIngress(CUser*);
// Trusted fresh NORMAL load completion only; never an ACK or browser flag.
bool ResumeAfterReload(CUser*, const gm_reward_owner::Identity&);
void Tick();

class Inter : public ISigDispatcher {
public:
  virtual int dispatch_sig(CUser*, char*, int);
};

} // namespace gm_legacy_save_ack
#endif
