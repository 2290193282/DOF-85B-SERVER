#ifndef OLDSRV_GM_QUEST_REWARD_QUOTE_H_
#define OLDSRV_GM_QUEST_REWARD_QUOTE_H_

#include <stdint.h>

class CUser;

namespace gm_quest_reward {

struct BasicQuote {
    int32_t experience;
    int32_t gold;
    int32_t quest_points;
    int32_t quest_pieces;
    int32_t premium_bonus_experience;
    int32_t seria_bonus_experience;
};


// A game-thread quote only. It does not finish a quest or persist rewards.
// The owning execution step must validate identity, eligibility and revision.
bool QuoteBasic(CUser* user, uint16_t quest_id, BasicQuote* output);

}  // namespace gm_quest_reward

#endif
