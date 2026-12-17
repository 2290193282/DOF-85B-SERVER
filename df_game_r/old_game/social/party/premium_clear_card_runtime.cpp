#include "old_game/social/party/premium_clear_card_runtime.h"

#include <map>
#include <ctime>
#include <cstring>
#include "old_game/economy/inventory/item.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/core/premium_runtime.h"

namespace premium_clear_card {
namespace {
struct MemberCard {
    bool ready;
    int uid;
    int character;
    Inven_Item pair[2];
    MemberCard() : ready(false), uid(0), character(0) {
        // reset/setCopy deliberately omit the legacy GUID bytes. These are
        // newly owned value records, so initialize the full representation.
        std::memset(pair, 0, sizeof(pair));
        pair[0].reset(); pair[1].reset();
    }
};
struct PartyCards { MemberCard members[4]; };
typedef std::map<const CParty*, PartyCards> Cards;
Cards& All() { static Cards value; return value; }
bool Matches(const MemberCard& card, CUser* user) {
    return user && card.ready && card.uid == user->GetUID() &&
           card.character == user->get_charac_no(-1);
}
}
bool Eligible(const CUser* user) {
    // Uses the same hydrated account entitlement and expiry gate as EXP.
    if (!user || user->isAffectedPremium(
            static_cast<ENUM_PREMIUM_TYPE>(56)) != 1) return false;
    const WongWork::SUserPremiumInfo* const info =
        user->GetPremiumInfo()->GetPremiumInfo(56);
    const time_t now = std::time(0);
    return info && info->start_time > 0 && info->start_time <= now &&
           now < info->end_time;
}
void Reset(const CParty* party) { All().erase(party); }
Inven_Item* Prepare(const CParty* party, CUser* user, int seat) {
    if (!party || seat < 0 || seat >= 4 || !Eligible(user)) return 0;
    MemberCard& card = All()[party].members[seat];
    if (card.ready) return 0;
    card.uid = user->GetUID();
    card.character = user->get_charac_no(-1);
    card.ready = true;
    return card.pair;
}
Inven_Item* Find(const CParty* party, CUser* user, int seat) {
    if (!party || seat < 0 || seat >= 4) return 0;
    Cards::iterator it = All().find(party);
    if (it == All().end() || !Matches(it->second.members[seat], user)) return 0;
    return it->second.members[seat].pair;
}
bool Take(const CParty* party, CUser* user, int seat,
          Inven_Item* destination_pair) {
    Inven_Item* pair = destination_pair ? Find(party, user, seat) : 0;
    if (!pair) return false;
    // Frozen reward identity must reach the existing inventory owner intact.
    std::memcpy(destination_pair, pair, sizeof(Inven_Item) * 2);
    All().find(party)->second.members[seat].ready = false;
    return true;
}
}
