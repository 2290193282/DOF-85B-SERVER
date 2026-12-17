#ifndef CN12_EVENT457_POLICY_H
#define CN12_EVENT457_POLICY_H
#include <stdint.h>
#include <stddef.h>
#include <vector>

namespace cn12_event457 {
enum Action { kReceive=1,kAccumulate=2 };
enum Phase { kEmpty=0,kOpen=1,kSaved=2,kClaimPending=3,kClaimed=4 };
struct Reward { uint32_t item,count,weight; };
struct Rules { std::vector<Reward> rewards; uint32_t multipliers[5]; };
struct State {
    uint32_t account,day,item,base_count,accrued,recipient,group;
    uint64_t revision;
    Phase phase;
    State():account(0),day(0),item(0),base_count(0),accrued(0),recipient(0),group(0),revision(0),phase(kEmpty){}
};
struct Claim {
    uint32_t account,day,recipient,group,item,count;
    uint64_t reserved_revision;
};
struct ClaimProof { Claim claim; bool delivery_persisted; };
enum Result { kOk,kInvalid,kNotOpen,kNeedsSample,kPending,kAlreadyChosen,kMaxAccrual,kNeedsAtomicCommit };
bool ReadRequest(const uint8_t* body,size_t size,Action* output);
bool ValidateRules(const Rules& rules);
// Uniform sample [0,sum(weights)) supplied by authoritative server RNG.
bool SelectReward(const Rules& rules,uint32_t draw,Reward* output);
// UTC+08:00 06:00 day boundary; no localtime/system timezone dependence.
bool BusinessDay(int64_t utc_seconds,uint32_t* day);
Result Visit(State* state,uint32_t account,uint32_t day,const Rules& rules,
             const Reward* newly_sampled,bool scheduled);
Result Choose(State* state,Action action,uint32_t current_day,uint32_t recipient,uint32_t group,
              const Rules& rules,Claim* output,bool scheduled);
bool ConfirmDelivery(State* state,const ClaimProof& proof);
bool BuildNotification(const State& state,const Rules& rules,uint8_t out[16]);
// CMD944 success reads a 12-byte legacy record; result0/action2 shows DSTR73318.
bool BuildSuccessBody(Action action,uint8_t out[13]);
}
#endif
