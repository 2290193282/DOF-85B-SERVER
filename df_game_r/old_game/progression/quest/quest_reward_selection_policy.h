#ifndef OLDSRV_OLD_GAME_PROGRESSION_QUEST_QUEST_REWARD_SELECTION_POLICY_H_
#define OLDSRV_OLD_GAME_PROGRESSION_QUEST_QUEST_REWARD_SELECTION_POLICY_H_

#include "common/config.h"

namespace quest_reward_selection {

// DNF12 CN uses the first non-playable job discriminator (13) for rewards
// visible to every job.  Value 11 is a real playable job (At Swordman) and
// must never be retained as an old-client fallback.
inline bool MatchesCharacter(int reward_item_type,
                             int reward_period,
                             int character_job,
                             int first_grow_type) {
    return reward_item_type == oldsrv::config::kCharacterJobCommon ||
           (reward_item_type == character_job &&
            (reward_period == -1 || reward_period == first_grow_type));
}

template <typename RewardContainer>
int ConvertVisibleIndexToRaw(const RewardContainer& rewards,
                             int visible_index,
                             int character_job,
                             int first_grow_type) {
    if (visible_index == -1 || visible_index == 0xffff) {
        return -1;
    }

    int matched_index = 0;
    for (typename RewardContainer::size_type raw_index = 0;
         raw_index < rewards.size();
         ++raw_index) {
        const typename RewardContainer::value_type& reward =
            rewards[raw_index];
        if (!MatchesCharacter(reward.item_type,
                              reward.period,
                              character_job,
                              first_grow_type)) {
            continue;
        }
        if (visible_index == matched_index) {
            return static_cast<int>(raw_index);
        }
        ++matched_index;
    }
    return static_cast<int>(rewards.size());
}

}  // namespace quest_reward_selection

#endif  // OLDSRV_OLD_GAME_PROGRESSION_QUEST_QUEST_REWARD_SELECTION_POLICY_H_
