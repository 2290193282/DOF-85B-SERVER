#ifndef CN12_GM_ACCOUNT_QUEST_CONSUMER_H_
#define CN12_GM_ACCOUNT_QUEST_CONSUMER_H_

#include "old_game/progression/quest/gm_reward_owner/account_quest_projector.h"

class MySQL;

namespace gm_account_quest_db {
using namespace gm_reward_owner;

class Gate {
public:
    virtual ~Gate();
    virtual bool Authorize(const Identity&, const Digest& job, const Digest& plan, bool recovery) const = 0;
    // No inferred aliases: root validates actualGroup→native DB2/schema from
    // its own captured topology. Default rejects even a table-shaped peer.
    virtual bool DatabaseBound(const std::string& actual_schema, int actual_group) const;
    virtual bool NativeMutationAndCacheGatesInstalled() const;
    virtual bool CharacterRewardOwnersReady(const Intent&) const;
};

bool SchemaReady(MySQL* actual_db2);
Result ReadDomain(MySQL* actual_db2, const Identity&, const Gate&, std::vector<Cell>&);
Result Preflight(MySQL* actual_db2, const Intent&, const Gate&);
Result ApplyDomain(MySQL* actual_db2, const Intent&, const Digest& step_hash,
                    uint32_t domain_ordinal, const Gate&);
bool ExactPostimage(MySQL* actual_db2, const Intent&, const Digest&);
Result ConfirmManifest(MySQL* actual_db2, const Identity& current,
                        const EffectIntent&, const Gate&);

struct AccountEntitlementStatus {
    Result result;
    uint32_t original_reward_receiver;
    Digest entitlement_key;
    Digest payload_hash;
    AccountEntitlementStatus();
};

// Same account on another OWNED character can discover a permanent completed
// entitlement without replaying the first recipient's wallet/EXP/mail domains.
Result PriorEntitlement(MySQL* actual_db2, const Identity& current, uint32_t quest,
                         const Gate&, AccountEntitlementStatus&);
// Exact native old account owner ProcessMutation/load-cache hooks, supplied its
// actual group DB2 connection. No fixed GetDBHandleExact alias in this owner.
bool LegacyAccountMutationAllowed(MySQL*, int actual_group, uint32_t member_id);

}  // namespace gm_account_quest_db
#endif
