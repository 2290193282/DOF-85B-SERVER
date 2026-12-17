#ifndef CN12_GM_WEB_NATIVE_GUID_HELPER_H_
#define CN12_GM_WEB_NATIVE_GUID_HELPER_H_

#include "old_game/progression/quest/gm_web_job/job_runtime.h"
#include "old_game/progression/quest/gm_reward_owner/achievement_projector.h"
#include "old_data/db/character/gm_reward_owner/achievement_consumer.h"

class MySQL;

namespace gm_web_job_guid {
using namespace gm_reward_owner;

enum {
  kSignal = 779,
  kMagic = 0x31444947u,
  kVersion = 1,
  kItemBytes = 61
};

enum Operation {
  kLookup = 1,
  kReserve = 2
};

enum Purpose {
  kOrdinaryEquipment = 1,
  kPersonalEquipment = 220,
  kChapterEquipment = 221
};

#pragma pack(push, 1)

struct ItemRuleWire {
  uint32_t item_id;
  int32_t add_info;
  uint8_t flags;
  uint8_t reserved[3];
  int32_t native_type;
  int32_t attach_type;
  int32_t period_after_unsealing;
  int32_t usable_days;
  int32_t expiration_time;
  int32_t maximum_endurance;
  int32_t trade_limit_count;
};

struct Message {
  uint32_t magic;
  uint16_t version;
  uint8_t operation;
  uint8_t result;
  gm_reward_db::IdentityWire current;
  uint64_t nonce;
  uint8_t job_key[32];
  uint8_t request_hash[32];
  uint8_t business_key[32];
  uint8_t item_rule_hash[32];
  uint16_t purpose;
  uint16_t reserved;
  ItemRuleWire item;
  uint32_t captured_seconds;
  uint8_t full_item[kItemBytes];
  uint8_t snapshot_hash[32];
  uint8_t durable_proof[32];
  uint8_t achievement_guid_proof[32];
};

#pragma pack(pop)
static_assert(sizeof(Message) + 8u <= 2048u, "native GUID private frame overflow");

struct Snapshot {
  Digest business_key;
  Digest item_rule_hash;
  Bytes item;
  uint32_t captured_seconds;
  Digest hash;
  Digest proof;
  Digest achievement_guid_proof;
  Snapshot();
};

class Gate {
public:
  virtual ~Gate();
  virtual bool AuthorizeGuidRequest(const Message&) const = 0;
  virtual bool AcceptGuidReply(CUser*, const Message&) = 0;
};

class GuidReservationAuthority {
public:
  virtual ~GuidReservationAuthority();
  virtual bool AuthorizeCapturedGuid(const Identity&,
                                     const Digest& business_key,
                                     const Digest& item_rule_hash,
                                     const Bytes& raw10) const = 0;
};

bool EncodeItemRule(const AchievementItemRule&, ItemRuleWire&);
bool DecodeItemRule(const ItemRuleWire&, AchievementItemRule&);
bool ValidMessage(const Message&, bool reply);
bool SnapshotHash(const Identity&,
                  const Digest& business,
                  const Digest& item_rule,
                  uint16_t purpose,
                  uint32_t captured_seconds,
                  const Bytes& item,
                  Digest&);
bool OrdinaryBusinessKey(
    const Digest& entitlement, uint32_t source, uint32_t instance, uint32_t item, Digest&);
// DispatchThread capture. Actual normal make_item performs rand(0) and the
// original native GUID generator. No inventory write, mail or reward occurs.
Result CaptureNativeItem(const AchievementItemRule&, uint16_t purpose, Snapshot&);
bool Configure(const gm_web_job_db::Configuration&, bool registry_779_verified, Gate&);
bool Queue(const Message&);
Result Execute(MySQL* exact_feature_db2, const Message&, Snapshot&);

class Database : public DBDispatcher {
public:
  virtual bool dispatch(int signal, int user_idx, Stream*);
};

class Inter : public ISigDispatcher {
public:
  virtual int dispatch_sig(CUser*, char*, int);
};

} // namespace gm_web_job_guid
#endif
