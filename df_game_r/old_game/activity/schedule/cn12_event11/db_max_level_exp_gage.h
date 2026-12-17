#ifndef CN12_DB_MAX_LEVEL_EXP_GAGE_H
#define CN12_DB_MAX_LEVEL_EXP_GAGE_H

#include "event11_remaining_mail.h"
#include "old_data/db/core/db_dispatcher.h"
#include "old_data/db/legacy_dispatch/sig_dispatcher.h"
#include <stdint.h>
#include <string>

class PacketBuf;
namespace gm_reward_owner { struct GmExpGageCompanion; }

namespace max_level_exp_gage {

enum {
  kFeature = 603,
  kMaximumLevel = 85
};

static const uint64_t kCampaign = 202609300603ULL;

struct Rule {
  uint32_t maximum, rate, item, count;
  std::string sender, message;
  bool valid;


  Rule() : maximum(0), rate(0), item(0), count(0), valid(false) {
  }


};

const Rule& Config();
bool Initialize(bool mail_ready);
void OnCharacterReady(CUser*);
void OnDisconnect(CUser*);
void OnGain(CUser*, int gained_exp);
uint32_t Progress(const CUser*);
void Tick();
int OnRequest(CUser*, PacketBuf&);
void OnMailResult(const SIG_MAILBOX_PERSISTENCE_CONTEXT&, bool);

} // namespace max_level_exp_gage

namespace max_level_exp_gage_db {

// 819 is unused by FeatureDBTask and the game reply registry.  Legacy DB_Q
// separately owns a fire-and-forget stage logger at that number; this owner
// must exclusively enqueue FEATURE_DB_Q and never its legacy queue.
enum {
  kSignal = 819,
  kMagic = 0x4758504d,
  kVersion = 1
};

enum Operation {
  kLoad = 1,
  kGain = 2,
  kClaim = 3,
  kReceipt = 4
};

enum Code {
  kOk = 0,
  kNotEnough = 1,
  kPending = 2,
  kConflict = 3,
  kDatabaseError = 4,
  kSchemaUnavailable = 5,
  kUnavailable = 6
};

#pragma pack(push, 1)

struct Message {
  uint32_t magic, version, operation, code;
  int32_t user_idx, server_group;
  uint32_t unique_id, account_id, character_id;
  uint64_t session_token, request_token;
  uint8_t source_token[16];
  uint32_t delta, progress, pending;
  uint64_t revision, claim_sequence;
  event11_remaining_mail::Envelope envelope;
};

#pragma pack(pop)

static_assert(sizeof(Message) + 8 < 2048, "max-level gage queue message is bounded");
bool Queue(const Message&);
bool HeaderValid(const Message&);
bool EnvelopeValid(const Message&, const event11_remaining_mail::Envelope&);
bool ProcessCore(MySQL*, Message&);
// GM kGain only; uses the immutable accepted rule, never current Config.
bool ProcessPinnedGain(MySQL*, Message&,
                       const gm_reward_owner::GmExpGageCompanion&);
Code PreflightPinnedGain(MySQL*, const Message&,
                         const gm_reward_owner::GmExpGageCompanion&,
                         uint32_t expected_current_level);
bool ExactPinnedGainReceipt(MySQL*, const Message&,
                            const gm_reward_owner::GmExpGageCompanion&);

class Database : public DBDispatcher {
public:
  virtual bool dispatch(int, int, Stream*);
};

class Reply : public ISigDispatcher {
public:
  virtual int dispatch_sig(CUser*, char*, int);
};

} // namespace max_level_exp_gage_db

namespace max_level_exp_gage {
void OnDatabaseResult(CUser*, const max_level_exp_gage_db::Message&);
}

#endif
