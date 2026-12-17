#ifndef CN12_GM_WEB_PRIVATE_RAW_LOAD_H_
#define CN12_GM_WEB_PRIVATE_RAW_LOAD_H_

#include "old_data/db/character/gm_reward_owner/reward_owner_dispatch.h"
#include "old_data/db/character/gm_reward_owner/mysql_reward_store.h"
#include "old_data/db/core/db_dispatcher.h"

class MySQL;
class Stream;

namespace gm_web_job_raw {

enum {
  kSignal = 784,
  kFenceKind = 21,
  kMagic = 0x31524c47u,
  kVersion = 1,
  kChunkBytes = 1024,
  kMaximumBytes = 1048576
};

enum Operation {
  kReadDomain = 1,
  kReadRecoveryOwnerPair = 2
};

#pragma pack(push, 1)

struct Message {
  uint32_t magic;
  uint16_t version;
  uint8_t operation;
  uint8_t result;
  gm_reward_db::IdentityWire identity;
  uint64_t permit_token;
  uint8_t section;
  uint8_t reserved;
  uint16_t domain;
  uint64_t nonce;
  uint8_t entitlement_key[32];
  uint8_t accepted_hash[32];
  uint8_t snapshot_hash[32];
  uint32_t payload_size;
  uint32_t chunk_offset;
  uint16_t chunk_size;
  uint8_t chunk[kChunkBytes];
};

#pragma pack(pop)
static_assert(sizeof(gm_reward_db::IdentityWire) == 40, "raw identity ABI");
static_assert(sizeof(Message) == 1198, "independent raw784 ABI; not781/786");

class ReadGate {
public:
  virtual ~ReadGate();
  // Feature thread: immutable current-session registry and exact sealed
  // journal only. Never dereference CUser or use an ordinary-load permit.
  virtual bool
  AuthorizeRead(const Message&, MySQL* actual_db2, gm_reward_owner::Intent& accepted) const = 0;
  virtual bool AuthorizeOwnerPairRead(const Message&, MySQL* actual_db2) const;
  // Called ONLY after the legacy prefix drained, not during ValidateTarget.
  virtual bool RecordLegacyDrained(const Message&) = 0;
  virtual bool BindSnapshotHash(const Message&, const gm_reward_owner::Digest&, uint32_t size) = 0;
  // Closed by default. Root may explicitly authorize required canonical
  // baseline domains that are not mutated by this accepted intent. This
  // still does not mean full inventory or permit normal-load side effects.
  virtual bool AllowUnaffectedBaseline(const Message&, const gm_reward_owner::Intent&) const;
};

struct Configuration {
  ReadGate* gate;
  gm_reward_db::Integration reward;
  bool feature_registry_784_verified;
  bool private_main_publication_barrier_verified;
  Configuration();
};

bool Configure(const Configuration&);
bool ValidMessage(const Message&, int routed_user, bool reply);
bool Queue(const Message&);
bool ValidateRawFenceEnvelope(const uint8_t* bytes, uint32_t size);
bool RecordRawFenceDrained(const uint8_t* bytes, uint32_t size);

class Database : public DBDispatcher {
public:
  Database();
  virtual ~Database();
  virtual bool dispatch(int signal, int routed_user, Stream*);
};

} // namespace gm_web_job_raw
#endif
