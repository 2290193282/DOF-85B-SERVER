#ifndef OLDSRV_OLD_DATA_PVF_EVENT_EXCHANGE_RANDOM_ITEM_REWARD_DEFINITION_H_
#define OLDSRV_OLD_DATA_PVF_EVENT_EXCHANGE_RANDOM_ITEM_REWARD_DEFINITION_H_

#include <map>
#include <utility>
#include <vector>

#include "old_data/PVF/event/action_send_mail.h"
#include "old_game/activity/schedule/in_game_event_script.h"

// DNF12 Event/ExchangeRandomItemReward.evt stores one independent material
// rule for every random-reward item.  The reward-keyed map mirrors the target
// script object and prevents rule data from being flattened across rewards.
struct ExchangeRandomItemRewardRule {
    ExchangeRandomItemRewardRule();

    int exchange_rule;
    std::vector<std::pair<int, int> > material_items;
};

struct ExchangeRandomItemRewardScript : public InGameEventScript {
    ExchangeRandomItemRewardScript();

    void reset();
    bool validate() const;
    void swap(ExchangeRandomItemRewardScript& other);

    std::map<int, ExchangeRandomItemRewardRule> reward_rules;
    Action_SendMail send_mail;
};

#endif  // OLDSRV_OLD_DATA_PVF_EVENT_EXCHANGE_RANDOM_ITEM_REWARD_DEFINITION_H_
