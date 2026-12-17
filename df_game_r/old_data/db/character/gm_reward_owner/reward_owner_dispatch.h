#ifndef CN12_GM_REWARD_OWNER_DISPATCH_H_
#define CN12_GM_REWARD_OWNER_DISPATCH_H_

#include "old_data/db/character/gm_reward_owner/mysql_reward_store.h"
#include "old_data/db/core/db_dispatcher.h"

namespace gm_reward_db {
enum { kSignal = 786, kFenceKind = 19, kMessageMagic = 0x31444d47u,
       kMessageVersion = 1, kChunkBytes = 1024, kMaximumPlanBytes = 1048576 };
enum Operation { kStagePreparedIntent = 1, kMarkLegacyDrained = 2, kRollForward = 3,
                 kQueryPending = 4, kReleaseLegacyAfterProjection = 5 };

#pragma pack(push, 1)
struct IdentityWire {
    uint64_t authenticated_uid;
    uint32_t member_id;
    uint32_t character_no;
    int32_t server_group;
    int32_t routing_user;
    uint32_t session_increment;
    uint32_t character_unique;
    uint64_t character_epoch;
};

// This is a new private server contract, not a legacy struct enlargement.
// Chunk transfer is bounded, replayable and harmless until ALL bytes are
// decoded/validated and an immutable Prepare has committed. The legacy fence
// carries only kMarkLegacyDrained, with a completely zero chunk tail.
struct Message {
    uint32_t magic;
    uint16_t version;
    uint8_t operation;
    uint8_t result;            // requests: zero; replies: Result + 1
    IdentityWire identity;
    uint8_t entitlement_key[32];
    uint8_t payload_hash[32];
    uint32_t payload_size;
    uint32_t chunk_offset;
    uint16_t chunk_size;
    uint16_t reserved;
    uint64_t completed_revision;
    uint8_t chunk[kChunkBytes];
};
#pragma pack(pop)

static_assert(sizeof(IdentityWire) == 40u, "GM identity wire changed");
static_assert(sizeof(Message) == 1156u, "GM message wire changed");
static_assert(sizeof(Message) + 8u <= 2048u, "GM legacy fence cannot hold this request");

Identity DecodeIdentity(const IdentityWire&);
IdentityWire EncodeIdentity(const Identity&);
bool ValidMessage(const Message&, int routed_user, bool reply);
bool ValidateFenceEnvelope(const uint8_t* bytes, uint32_t size);
// Startup-only; configuration must outlive the owner. Unconfigured default
// replies Unsupported and never executes DML in the canonical game tables.
bool Configure(const Integration&);
bool Queue(const Message&);
bool QueueLegacyFence(const Message&);

class DB_GmRewardOwner : public DBDispatcher {
public:
    DB_GmRewardOwner();
    virtual ~DB_GmRewardOwner();
    virtual bool dispatch(int signal, int user_idx, Stream*);
};
}  // namespace gm_reward_db
#endif
