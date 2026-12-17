#ifndef CN12_GM_WEB_JOB_READER_H_
#define CN12_GM_WEB_JOB_READER_H_

#include "old_game/progression/quest/gm_web_job/job_request.h"
#include "old_data/db/character/gm_reward_owner/reward_owner_dispatch.h"

class MySQL;

namespace gm_web_job_db {
enum { kSignal = 781, kSnapshotFenceKind = 20, kMagic = 0x31525747u, kVersion = 1, kChunkBytes = 1024 };
enum Operation { kReadJob = 1, kReadAcceptedIntent = 2, kReadDomain = 3, kReadOwnerState = 4,
                 kReadEntitlementState = 5, kDiscoverJob = 6 };

#pragma pack(push, 1)
struct Message {
  uint32_t magic;
  uint16_t version;
  uint8_t operation;
  uint8_t result;
  gm_reward_db::IdentityWire identity;
  uint64_t nonce;
  uint8_t job_key[32];
  uint8_t entitlement_key[32];
  uint8_t payload_hash[32];
  uint32_t payload_size;
  uint32_t chunk_offset;
  uint16_t chunk_size;
  uint16_t domain;
  uint8_t chunk[kChunkBytes];
};
#pragma pack(pop)

static_assert(sizeof(Message) == 1188u, "GM read-only job wire drifted");
static_assert(sizeof(Message) + 8u <= 2048u, "GM reader exceeds native queue frame");

class SnapshotReadGate {
public:
  virtual ~SnapshotReadGate();
  virtual bool AuthorizeSnapshotRead(const Message&) const = 0;
  virtual bool RecordLegacyDrained(const Message&) = 0;
  virtual bool BindSnapshotHash(const Message&, const gm_web_job::Digest&, uint32_t size) = 0;
};

struct Configuration {
  bool explicit_authenticated_self_policy;
  bool registry_781_verified;
  bool immutable_request_schema_verified;
  gm_web_job::Digest pvf_hash;
  gm_web_job::Digest rule_hash;
  gm_reward_db::Integration reward_integration;
  SnapshotReadGate* snapshot_gate;
  Configuration();
};

struct OwnerFact {
  bool present;
  uint64_t revision;
  bool pending;
  gm_web_job::Digest pending_key;
  OwnerFact();
};

struct OwnerStateFacts {
  gm_web_job::Identity owner;  // stable UID/member/character/group only in payload
  OwnerFact account;
  OwnerFact character;
  uint32_t pending_character_no;
  bool foreign_account_pending;
  OwnerStateFacts();
  bool CanPrepare() const;
};

enum EntitlementState { kEntitlementAbsent = 0, kEntitlementPrepared = 1,
                        kEntitlementCompletedFenced = 2, kEntitlementReleased = 3 };
struct EntitlementFacts {
  gm_web_job::Identity owner;
  uint16_t node_id;
  uint8_t node_kind;
  uint8_t scope;
  uint32_t accepted_character_no;
  std::string period;
  uint8_t state;
  gm_web_job::Digest entitlement_key;
  gm_web_job::Digest payload_hash;
  gm_web_job::Digest accepted_job_key;
  uint64_t completed_revision;
  EntitlementFacts();
  bool RewardConfirmed() const;
};

bool ValidMessage(const Message&, int routed_user, bool reply);
bool Configure(const Configuration&);
bool Queue(const Message&);
bool ValidateSnapshotFenceEnvelope(const uint8_t* bytes, uint32_t size);
bool RecordSnapshotFenceDrained(const uint8_t* bytes, uint32_t size);
bool QueueSnapshotAfterLegacy(const Message&);
bool EncodeCells(const std::vector<gm_reward_owner::Cell>&, gm_web_job::Bytes&);
bool DecodeCells(const gm_web_job::Bytes&, std::vector<gm_reward_owner::Cell>&);
bool EncodeOwnerState(const OwnerStateFacts&, gm_web_job::Bytes&);
bool DecodeOwnerState(const gm_web_job::Bytes&, OwnerStateFacts&);
gm_web_job::Result ReadOwnerState(MySQL*, const gm_web_job::Identity&, OwnerStateFacts&);
bool EncodeEntitlementState(const EntitlementFacts&, gm_web_job::Bytes&);
bool DecodeEntitlementState(const gm_web_job::Bytes&, EntitlementFacts&);
gm_web_job::Result ReadEntitlementState(MySQL*, const gm_web_job::Identity&, uint16_t node,
    const std::string& period, const gm_web_job::Digest& key, EntitlementFacts&, uint8_t node_kind = 1, uint8_t scope = 1);

// Concrete read-only SQL adapter. No player table writes, job insertion or
// audit mutation are performed by this reader. Portal insertion is separate.
gm_web_job::Result ReadAndAuthorizeJob(MySQL*, const gm_web_job::Identity&,
    const gm_web_job::Digest& key, const gm_web_job::Digest& request_hash,
    const Configuration&, gm_web_job::Request&);
bool VerifyAuthority(MySQL*, const gm_web_job::Identity&);
bool RequestSchemaReady(MySQL*);

class DB_GmWebJobReader : public DBDispatcher {
public:
  DB_GmWebJobReader();
  virtual ~DB_GmWebJobReader();
  virtual bool dispatch(int signal, int user_idx, Stream*);
};

}  // namespace gm_web_job_db
#endif
