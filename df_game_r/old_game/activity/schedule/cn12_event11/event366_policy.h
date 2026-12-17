#ifndef CN12_EVENT366_POLICY_H
#define CN12_EVENT366_POLICY_H
#include <stdint.h>
namespace event366_policy {
enum{kJob=5,kTierCount=7,kMaximumLevel=85,kMailConsumer=9};
inline int Level(unsigned tier){static const int levels[7]={31,41,51,61,71,81,85};return tier<7?levels[tier]:0;}
inline uint32_t Item(unsigned tier){return tier<7?10004923u+tier:0;}
inline bool ValidLevel(int level){return level>=1&&level<=200;}
inline uint8_t Through(int level){uint8_t mask=0;if(!ValidLevel(level))return 0;for(unsigned i=0;i<7;++i)if(level>=Level(i))mask|=static_cast<uint8_t>(1u<<i);return mask;}
inline uint8_t Crossing(int persisted_old,int proposed_new,int high_water){
    if(!ValidLevel(persisted_old)||!ValidLevel(proposed_new)||!ValidLevel(high_water)||proposed_new<=persisted_old)return 0;
    const int lower=persisted_old>high_water?persisted_old:high_water;
    return static_cast<uint8_t>(Through(proposed_new)&~Through(lower));
}
// Historical Lv85 login exception is exactly one top-tier bit. Lower levels
// establish a baseline and never gain already-passed milestones on login.
inline uint8_t LoginGift(int job,int persisted_level,bool campaign_open){return campaign_open&&job==kJob&&persisted_level==85?64u:0u;}
struct State{uint32_t account;uint8_t high_water,scheduled,confirmed,delivered;};
inline bool ValidState(const State&s,uint32_t account){return account&&s.account==account&&ValidLevel(s.high_water)&&
    ((s.scheduled|s.confirmed|s.delivered)&~127u)==0&&(s.confirmed&~s.scheduled)==0&&(s.delivered&~s.confirmed)==0&&
    (s.confirmed&~Through(s.high_water))==0;}
}
#endif
