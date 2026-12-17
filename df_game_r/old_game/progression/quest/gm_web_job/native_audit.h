#ifndef CN12_GM_WEB_NATIVE_AUDIT_H_
#define CN12_GM_WEB_NATIVE_AUDIT_H_

#include "old_game/progression/quest/gm_web_job/job_runtime.h"
#include "old_data/db/core/db_dispatcher.h"

class MySQL;

namespace gm_web_job {

enum {
  kNativeAuditSignal = 783,
  kNativeAuditMagic = 0x31415547u,
  kNativeAuditVersion = 1
};

enum NativeAuditEvent {
  kAuditCompletedStep = 1,
  kAuditFinished = 100,
  kAuditRejected = 101,
  kAuditHistorical = 8
};

#pragma pack(push, 1)

struct NativeAuditMessage {
  uint32_t magic;
  uint16_t version;
  uint8_t result;
  uint8_t reserved;
  gm_reward_db::IdentityWire current;
  uint64_t nonce;
  uint8_t job_key[32];
  uint8_t request_hash[32];
  uint8_t audit_key[32];
  uint8_t entitlement_key[32];
  uint8_t payload_hash[32];
  uint16_t event_kind;
  uint16_t node;
  uint64_t completed_revision;
};

#pragma pack(pop)

static_assert(sizeof(NativeAuditMessage) + 8u <= 2048u,
              "GM audit exceeds native private queue frame");

bool ValidateNativeAudit(const NativeAuditMessage&, bool reply);
bool MakeNativeAudit(const Identity&,
                     const Digest& job,
                     const Digest& request_hash,
                     const Digest& key,
                     const Digest& hash,
                     uint16_t event,
                     uint16_t node,
                     uint64_t revision,
                     uint64_t nonce,
                     NativeAuditMessage&);
bool QueueNativeAudit(const NativeAuditMessage&);
bool AppendNativeAudit(MySQL* exact_feature_db2, const NativeAuditMessage&);
// Read-only full immutable journal/receipt verification on an already proven
// native DB2 connection. Supports scope1 and scope2 without changing 781.
Result ReadNativeJournalState(MySQL*,
                              const Identity& current,
                              const Intent& accepted,
                              const Digest& hash,
                              uint8_t& state,
                              uint64_t& completed_revision);
bool HasLegacyAchievementCompletion(const std::vector<gm_reward_owner::Cell>&, uint16_t node);

class NativeAuditGate {
public:
  virtual ~NativeAuditGate();
  virtual bool AuthorizeAudit(const NativeAuditMessage&) const = 0;
  virtual bool AcceptAuditReply(CUser*, const NativeAuditMessage&) = 0;
};

// Startup-only private transport configuration. No client packet owns 783.
bool ConfigureNativeAudit(const gm_web_job_db::Configuration&,
                          bool registry_783_verified,
                          NativeAuditGate&);

class DBNativeAudit : public DBDispatcher {
public:
  virtual bool dispatch(int signal, int user_idx, Stream*);
};

class InterNativeAudit : public ISigDispatcher {
public:
  virtual int dispatch_sig(CUser*, char*, int);
};

} // namespace gm_web_job
#endif
