#include "event364_exp_policy.h"
#include <limits.h>

namespace cn12_event364 {
unsigned BonusPercent(const Seat* seats,size_t count,uint32_t receiver,
                      bool scheduled,ExpKind kind) {
    if (!scheduled || !seats || count>4 || receiver==0 ||
        (kind!=kMonster && kind!=kDungeonClear)) return 0;
    unsigned members=0,female_gunners=0;
    bool receiver_present=false;
    for(size_t i=0;i<count;++i) {
        if(!seats[i].present) continue;
        if(!seats[i].character) return 0;
        for(size_t j=0;j<i;++j)
            if(seats[j].present && seats[j].character==seats[i].character) return 0;
        ++members;
        if(seats[i].character==receiver) receiver_present=true;
        if(seats[i].job==5) ++female_gunners;
    }
    // This is a party benefit, not a new solo-job EXP bonus.
    if(!receiver_present || members<2 || female_gunners==0) return 0;
    if(female_gunners==1) return 20;
    if(female_gunners==2) return 50;
    return 100;
}
uint32_t AdditiveBonus(uint32_t base,unsigned percent) {
    if(percent!=20 && percent!=50 && percent!=100) return 0;
    const uint64_t extra=static_cast<uint64_t>(base)*percent/100;
    return extra>INT_MAX?static_cast<uint32_t>(INT_MAX):static_cast<uint32_t>(extra);
}
}
