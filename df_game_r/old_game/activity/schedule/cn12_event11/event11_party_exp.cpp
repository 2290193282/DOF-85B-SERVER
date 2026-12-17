#include "event11_party_exp.h"
#include "event364_exp_policy.h"
#include "event11_schedule_runtime.h"
#include "old_game/social/party/party.h"
#include "old_game/player/core/cuser.h"
#include "old_game/world/region/game_world.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/system_time.h"

namespace cn12_event364 {
unsigned PartyBonusPercent(CParty* party,CUser* receiver) {
    if(!party || !receiver || receiver->GetParty()!=party ||
       receiver->get_state()!=5 || !G_GameWorld() ||
       G_GameWorld()->IsPVPChannel()) return 0;
    const int64_t now=static_cast<int64_t>(GlobalData::s_systemTime_.getCurSec());
    if(!cn12_event11::runtime::IsScheduled(364,now)) return 0;
    Seat seats[4]={};
    for(int i=0;i<4;++i) {
        if(party->checkValidUser(i)!=1) continue;
        CUser* member=party->get_user(i);
        if(!member || !member->getCurCharacR() || member->GetParty()!=party ||
           member->get_state()!=5) continue;
        seats[i].character=static_cast<uint32_t>(member->getCurCharacNo());
        seats[i].job=static_cast<unsigned>(member->get_charac_job());
        seats[i].present=true;
    }
    return BonusPercent(seats,4,static_cast<uint32_t>(receiver->getCurCharacNo()),true,kMonster);
}
uint32_t MonsterBonus(CParty* party,CUser* receiver,uint32_t base_exp) {
    return AdditiveBonus(base_exp,PartyBonusPercent(party,receiver));
}
float ClearBonusRate(CParty* party,CUser* receiver) {
    return static_cast<float>(PartyBonusPercent(party,receiver))/100.0f;
}
}
