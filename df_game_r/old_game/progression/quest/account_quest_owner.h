#ifndef OLDSRV_OLD_GAME_PROGRESSION_QUEST_ACCOUNT_QUEST_OWNER_H_
#define OLDSRV_OLD_GAME_PROGRESSION_QUEST_ACCOUNT_QUEST_OWNER_H_

#include "common/manager/taiwan_interface_inter_dispatcher.h"
#include "old_data/db/quest/account_quest_contract.h"

#include <map>
#include <stdint.h>
#include <vector>

class CUser;
class Quest;
struct SIG_UPDATE_QUEST;
struct UserQuest;
namespace gm_reward_owner { struct AccountQuestCacheProjection; struct AccountQuestCacheRecord; class AccountQuestCacheAuthority; }

namespace account_quest {

struct State {
    State() : persisted_state(0u), trigger_value(0u), revision(0u) {}
    uint8_t persisted_state;
    uint32_t trigger_value;
    uint64_t revision;
};

struct SessionState {
    SessionState()
        : owner_revision(0u), load_pending(false), loaded(false),
          mutation_pending(false), pending_projection_slot(-1), states() {}
    account_quest_db::MessageHeader pending_header;
    account_quest_db::MutationRequest pending_mutation;
    uint64_t owner_revision;
    bool load_pending;
    bool loaded;
    bool mutation_pending;
    int pending_projection_slot;
    std::map<uint32_t, State> states;
};

// Formal game-thread owner.  It is deliberately external to CUser/UserQuest:
// those fixed old ABIs remain untouched and UserQuest is only the selected
// character's projection of this account authority.
class AccountQuestOwner {
public:
    static AccountQuestOwner& Instance();

    bool BeginLoad(CUser* user);
    bool ApplyLoadResult(CUser* user,
                         const account_quest_db::LoadResult& result);
    bool BeginMutation(CUser* user,
                       const Quest& quest,
                       int command,
                       int trigger_state,
                       int trigger_value,
                       uint8_t& error_code);
    bool ApplyMutationResult(
        CUser* user,
        const account_quest_db::MutationResult& result);
    void Detach(CUser* user);

    bool IsLoaded(const CUser* user) const;
    bool HasPendingMutation(const CUser* user) const;
    bool CanAccept(const CUser* user, const Quest& quest) const;

    void RemoveAccountProjection(UserQuest& quest) const;
    void FilterCharacterSavePayload(SIG_UPDATE_QUEST& payload) const;

    // New nonvirtual rebase: no layout/vtable growth, no ordinary Load/ACK,
    // no reward producer, no clear-history reset and no normal save enqueue.
    bool PureRebaseAccount(CUser*, const gm_reward_owner::AccountQuestCacheProjection&,
                           const gm_reward_owner::AccountQuestCacheAuthority&);
    bool PreflightPureRebaseAccount(CUser*, const gm_reward_owner::AccountQuestCacheProjection&,
                                    const gm_reward_owner::AccountQuestCacheAuthority&) const;
    bool PreflightPureRebaseAccountWithQuest(CUser*, const gm_reward_owner::AccountQuestCacheProjection&,
                                             const gm_reward_owner::AccountQuestCacheAuthority&, const UserQuest&) const;
    bool PureRebaseAccountWithQuest(CUser*, const gm_reward_owner::AccountQuestCacheProjection&,
                                    const gm_reward_owner::AccountQuestCacheAuthority&, const UserQuest&);
    bool ReadPureAccountCache(CUser*, uint64_t& account_revision,
                              std::vector<gm_reward_owner::AccountQuestCacheRecord>&,
                              bool& loaded, bool& pending_load, bool& pending_mutation) const;

    // The state-only mutation producer is enabled.  Finish remains separately
    // gated because the formal reward producer spans Inventory/Pet/Growth DB
    // domains without one durable operation boundary.
    static bool MutationsEnabled();
    static bool FinishRewardsEnabled();

private:
    AccountQuestOwner();
    AccountQuestOwner(const AccountQuestOwner&);
    AccountQuestOwner& operator=(const AccountQuestOwner&);

    typedef std::map<CUser*, SessionState> SessionMap;
    bool _stagePureRebaseAccount(CUser*, const gm_reward_owner::AccountQuestCacheProjection&,
                                 const gm_reward_owner::AccountQuestCacheAuthority&, SessionState&, UserQuest&,
                                 const UserQuest* raw_seed = 0) const;
    SessionMap sessions_;
};

class InterAccountQuestState : public TaiwanInterfaceInterDispatcher {
public:
    InterAccountQuestState();
    virtual ~InterAccountQuestState();
    virtual int dispatch_sig(CUser* user, char* payload, int payload_size);
};

}  // namespace account_quest

#endif  // OLDSRV_OLD_GAME_PROGRESSION_QUEST_ACCOUNT_QUEST_OWNER_H_
