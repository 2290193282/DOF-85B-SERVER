#ifndef CN12_EVENT116_POLICY_H
#define CN12_EVENT116_POLICY_H
#include <stdint.h>
#include <stddef.h>
#include <string>
#include <vector>
namespace event116 {
enum { kEvent=116,kCommand=568,kStateNoti=495,kMainNoti=496,kDbSignal=811,kFence=13,kMailConsumer=8 };
static const uint64_t kCampaign=202609270116ULL;
struct Token { enum Kind { Tag,Number,String }; Kind kind; int number; std::string text;
    explicit Token(int n):kind(Number),number(n){} Token(Kind k,const std::string&s):kind(k),number(0),text(s){} };
struct Reward { uint32_t level,item,count,flag; };
struct Rule {
    uint32_t minimum,maximum,request_item,request_count; int64_t created_after;
    std::vector<Reward> main,sub,main_ui; bool valid;
    Rule():minimum(0),maximum(0),request_item(0),request_count(0),created_after(0),valid(false){}
};
bool ParseRule(const std::vector<Token>&,Rule&);
const Reward* FindReward(const std::vector<Reward>&,uint32_t level);
bool TargetAllowed(const Rule&,uint32_t);
bool RosterEligible(const Rule&,bool scheduled,uint32_t job,int64_t created,bool normal_mode);
bool RewardEligible(const Rule&,bool scheduled,uint32_t job,uint32_t first_grow,int64_t created,bool normal_mode);
enum ClaimKind { Main=1,Sub=2 };
#pragma pack(push,1)
struct ClaimKey {uint64_t campaign;uint32_t account,kind,scope_group,scope_character,level;};
#pragma pack(pop)
static_assert(sizeof(ClaimKey)==28,"116 durable scope key fixed ABI");
bool MakeKey(uint32_t account,int group,uint32_t character,ClaimKind kind,uint32_t milestone,ClaimKey&);
bool SameKey(const ClaimKey&,const ClaimKey&);
// Explicit byte writers prevent enum-remapping and the old CMD561/error178
// schema from silently entering the native 568/495/496 mode1 contract.
template<class P> bool ReadTarget(P&p,uint32_t&target){unsigned int n=0;if(p.getLastError()!=0||p.get_int(n)!=1||!p.is_business_read_complete()||p.getLastError()!=0)return false;target=n;return true;}
template<class P> bool State(P&p,uint32_t target,bool claimed){return p.put_header(0,kStateNoti)==1&&p.put_int(target)==1&&p.put_byte(claimed?1:0)==1&&p.finalize(true)!=0;}
template<class P> bool Decided(P&p,uint32_t target){return p.put_header(1,kCommand)==1&&p.put_byte(1)==1&&p.put_int(target)==1&&p.finalize(true)!=0;}
template<class P> bool Failure(P&p,uint8_t error){if(error!=1&&error!=18&&error!=19&&error!=179)return false;return p.put_header(1,kCommand)==1&&p.put_byte(0)==1&&p.put_byte(error)==1&&p.finalize(true)!=0;}
template<class P> bool MainDelivered(P&p){return p.put_header(0,kMainNoti)==1&&p.finalize(true)!=0;}
}
#endif
