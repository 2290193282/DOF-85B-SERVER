#ifndef OLDSRV_CN_BLACKDIAMOND_POLICY_H_
#define OLDSRV_CN_BLACKDIAMOND_POLICY_H_
#include <stdint.h>

namespace cn_blackdiamond {
enum { kPremiumType = 56, kFirstGoods = 510465, kLastGoods = 510467 };
struct Plan { uint32_t goods, days, cera; };
inline bool ResolvePlan(uint32_t goods, Plan* out) {
    const Plan plans[] = {{510465u,7u,5000u},{510466u,30u,20000u},{510467u,365u,100000u}};
    if (!out) return false;
    for (unsigned i=0;i<3;++i) if (plans[i].goods==goods) {*out=plans[i];return true;}
    return false;
}
inline bool Extend(uint32_t now,uint32_t current_start,uint32_t current_end,
                   uint32_t days,uint32_t* start,uint32_t* end) {
    if (!start||!end||!now||now>0x7fffffffu||!days||days>365u||
        ((current_start||current_end)&&(!current_start||current_start>=current_end||current_end>0x7fffffffu))) return false;
    const uint64_t base=current_end>now?current_end:now;
    const uint64_t candidate=base+uint64_t(days)*86400u;
    if (candidate>0x7fffffffu) return false;
    *start=current_end>now?current_start:now;*end=static_cast<uint32_t>(candidate);
    return true;
}
}
#endif
