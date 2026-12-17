#include "event457_policy.h"
#include <cstring>
#include <limits.h>

namespace cn12_event457 {
namespace {
void Put32(uint8_t* dst,uint32_t value){for(unsigned i=0;i<4;++i)dst[i]=static_cast<uint8_t>(value>>(i*8));}
bool SampleBelongs(const Rules&r,const Reward&v){
    for(size_t i=0;i<r.rewards.size();++i)
        if(r.rewards[i].item==v.item&&r.rewards[i].count==v.count&&r.rewards[i].weight==v.weight)return true;
    return false;
}
bool StateValid(const State&s,const Rules&r){
    if(!s.account||s.accrued>4||s.revision==UINT64_MAX||s.phase<kEmpty||s.phase>kClaimed)return false;
    if(s.phase==kEmpty)return s.item==0&&s.base_count==0&&s.accrued==0;
    bool known=false;for(size_t i=0;i<r.rewards.size();++i)
        if(r.rewards[i].item==s.item&&r.rewards[i].count==s.base_count)known=true;
    return known;
}
}
bool ReadRequest(const uint8_t*b,size_t n,Action*out){
    if(!b||!out||n!=20)return false;
    uint32_t a=0;for(unsigned i=0;i<4;++i)a|=static_cast<uint32_t>(b[16+i])<<(8*i);
    if(a!=kReceive&&a!=kAccumulate)return false;
    *out=static_cast<Action>(a);return true;
}
bool ValidateRules(const Rules&r){
    if(r.rewards.empty()||r.rewards.size()>255||r.multipliers[0]!=1)return false;
    uint64_t sum=0;
    for(unsigned i=1;i<5;++i)if(r.multipliers[i]!=(1u<<i))return false;
    for(size_t i=0;i<r.rewards.size();++i){
        const Reward&v=r.rewards[i];
        if(!v.item||!v.count||!v.weight||v.weight>100000||v.count>static_cast<uint32_t>(INT_MAX)/16)return false;
        for(size_t j=0;j<i;++j)if(r.rewards[j].item==v.item)return false;
        sum+=v.weight;
    }
    return sum==100000;
}
bool SelectReward(const Rules&r,uint32_t draw,Reward*out){
    if(!out||!ValidateRules(r)||draw>=100000)return false;
    uint32_t end=0;for(size_t i=0;i<r.rewards.size();++i){end+=r.rewards[i].weight;if(draw<end){*out=r.rewards[i];return true;}}
    return false;
}
bool BusinessDay(int64_t utc,uint32_t*out){
    if(!out||utc<0||utc>2147483647LL)return false;
    *out=static_cast<uint32_t>((utc+7200)/86400);return true;
}
Result Visit(State*state,uint32_t account,uint32_t day,const Rules&r,const Reward*sample,bool scheduled){
    if(!state||!account||!ValidateRules(r))return kInvalid;
    State s=*state;
    if(s.phase==kEmpty&&s.account==0)s.account=account;
    if(s.account!=account||!StateValid(s,r)||day<s.day)return kInvalid;
    // In-flight delivery survives closure/midnight, without reroll or loss.
    if(s.phase==kClaimPending)return kPending;
    if(!scheduled)return kNotOpen;
    if(s.phase!=kEmpty&&day==s.day)return kOk;
    if(s.phase==kSaved&&day==s.day+1&&s.accrued<4){++s.accrued;}
    else {
        if(!sample)return kNeedsSample;
        if(!SampleBelongs(r,*sample))return kInvalid;
        s.item=sample->item;s.base_count=sample->count;s.accrued=0;
    }
    s.day=day;s.recipient=0;s.group=0;s.phase=kOpen;++s.revision;*state=s;return kOk;
}
Result Choose(State*state,Action action,uint32_t current_day,uint32_t recipient,uint32_t group,const Rules&r,Claim*out,bool scheduled){
    if(!state||!ValidateRules(r)||!StateValid(*state,r)||current_day!=state->day||!recipient||group>=18)return kInvalid;
    if(!scheduled)return kNotOpen;
    if(state->phase==kClaimPending)return kPending;
    if(state->phase!=kOpen)return kAlreadyChosen;
    State s=*state;
    if(action==kAccumulate){
        if(s.accrued==4)return kMaxAccrual;
        s.phase=kSaved;++s.revision;*state=s;return kNeedsAtomicCommit;
    }
    if(action!=kReceive||!out)return kInvalid;
    Claim claim={s.account,s.day,recipient,group,s.item,s.base_count*r.multipliers[s.accrued],s.revision+1};
    s.recipient=recipient;s.group=group;s.phase=kClaimPending;++s.revision;
    *out=claim;*state=s;return kNeedsAtomicCommit;
}
bool ConfirmDelivery(State*state,const ClaimProof&p){
    if(!state||state->phase!=kClaimPending||!p.delivery_persisted||state->revision==UINT64_MAX||
       !state->account||!state->recipient||state->group>=18||!state->item||!state->base_count||
       state->base_count>static_cast<uint32_t>(INT_MAX)/16||state->accrued>4)return false;
    const Claim&c=p.claim;
    if(c.account!=state->account||c.day!=state->day||c.recipient!=state->recipient||c.group!=state->group||
       c.item!=state->item||c.count!=state->base_count*(1u<<state->accrued)||c.reserved_revision!=state->revision)return false;
    state->phase=kClaimed;++state->revision;return true;
}
bool BuildNotification(const State&s,const Rules&r,uint8_t out[16]){
    if(!out||!ValidateRules(r)||!StateValid(s,r)||s.phase==kEmpty)return false;
    uint32_t ui=0;
    if(s.phase==kSaved||s.phase==kClaimPending)ui=2;
    else if(s.phase==kClaimed)ui=3;
    else if(s.accrued==4)ui=4;
    else ui=s.accrued?1:0;
    uint8_t body[16]={};Put32(body,ui);body[4]=static_cast<uint8_t>(s.accrued);
    Put32(body+8,s.item);Put32(body+12,s.base_count*r.multipliers[s.accrued]);
    std::memcpy(out,body,16);return true;
}
bool BuildSuccessBody(Action action,uint8_t out[13]){
    if(!out||(action!=kReceive&&action!=kAccumulate))return false;
    uint8_t body[13]={1};Put32(body+9,static_cast<uint32_t>(action));std::memcpy(out,body,13);return true;
}
}
