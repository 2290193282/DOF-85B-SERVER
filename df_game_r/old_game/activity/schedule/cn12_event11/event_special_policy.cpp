#include "event_special_policy.h"
#include <algorithm>
#include <cstring>

namespace event11_special {
namespace {
std::uint32_t U32(const std::uint8_t* p) {
    return std::uint32_t(p[0]) | (std::uint32_t(p[1])<<8) |
        (std::uint32_t(p[2])<<16) | (std::uint32_t(p[3])<<24);
}
std::int32_t I32(const std::uint8_t* p) {
    const std::uint32_t n=U32(p); std::int32_t out;
    std::memcpy(&out,&n,sizeof(out)); return out;
}
void Put32(Bytes& out, std::int32_t value) {
    const auto u=static_cast<std::uint32_t>(value);
    for (unsigned i=0;i<4;++i) out.push_back(static_cast<std::uint8_t>(u>>(8*i)));
}
template<std::size_t N> void Append(Bytes& out,const std::array<std::uint8_t,N>& a) {
    out.insert(out.end(),a.begin(),a.end());
}
}
bool ReadSwordRequest(const std::uint8_t* p,std::size_t n,SwordRequest& out) {
    if (!p || n!=32) return false;
    SwordRequest tmp{};
    std::copy(p,p+16,tmp.opaque_prefix.begin());
    tmp.action=I32(p+16); tmp.slot=I32(p+20); tmp.displayed_item=I32(p+24);
    tmp.count=static_cast<std::uint16_t>(p[28]|(std::uint16_t(p[29])<<8));
    std::copy(p+30,p+32,tmp.opaque_tail.begin());
    out=tmp; return true;
}
bool ReadMahjongRequest(const std::uint8_t* p,std::size_t n,MahjongRequest& out) {
    if (!p || n!=14) return false;
    MahjongRequest tmp{};
    std::copy(p,p+13,tmp.opaque_prefix.begin()); tmp.argument=p[13];
    out=tmp; return true;
}
Gate CheckSword(const SwordRules& c,const SwordRequest& r,bool active,
                 bool pending,int level,const TicketSlot& slot) {
    if (r.action!=1 && r.action!=2) return Gate::InvalidRequest;
    if (r.action==1 && (r.slot!=0 || r.displayed_item!=0 || r.count!=0))
        return Gate::InvalidRequest;
    if (r.action==2 && (r.slot<0 || r.count!=1 || r.displayed_item<=0)) return Gate::InvalidRequest;
    if (!active) return Gate::Inactive;
    if (pending) return Gate::Busy;
    if (r.action==1) return Gate::NeedsAuthoritativeSnapshot;
    if (level<c.minimum_level) return Gate::BelowMinimumLevel;
    if (slot.slot!=r.slot || slot.item!=c.ticket.item) return Gate::WrongTicketSlot;
    if (!c.ticket.count || slot.count<c.ticket.count) return Gate::InsufficientTickets;
    // Membership/current revision is checked by the authoritative pool owner.
    return Gate::ReadyForPolicyProcessing;
}
bool ResolveConfiguredSwordReward(const SwordRules& c,bool success,int key,Reward& out) {
    if (!success) {out=c.failure_reward;return out.item && out.count;}
    const auto it=c.success_rewards.find(key);
    if (it==c.success_rewards.end() || !it->second.item || !it->second.count) return false;
    out=it->second;return true;
}
Gate PlanConfiguredSwordPull(const SwordRules& c,const SwordRequest& r,bool active,
    bool pending,int level,const TicketSlot& slot,int hour,UniformSampler* rng,
    SwordPullPlan& out,std::uint32_t authoritative_item) {
    const auto gate=CheckSword(c,r,active,pending,level,slot);
    if(gate!=Gate::ReadyForPolicyProcessing)return gate;
    if(!rng || hour<0 || hour>23 || c.success_rewards.empty())return Gate::InvalidRequest;
    if(static_cast<uint32_t>(r.displayed_item)!=authoritative_item)return Gate::StaleDisplayedItem;
    int target_key=-1;bool found=false;
    for(const auto& entry:c.success_rewards)if(entry.second.item==authoritative_item){if(found)return Gate::InvalidRequest;found=true;target_key=entry.first;}
    if(!found)return Gate::InvalidRequest;
    bool fever=false;
    for(const auto& interval:c.fever_hours) {
        if(interval.first<0 || interval.second>24 || interval.first>=interval.second)
            return Gate::InvalidRequest;
        if(hour>=interval.first && hour<interval.second)fever=true;
    }
    const int rate=fever?c.fever_rate_raw:c.normal_rate_raw;
    if(rate<0 || rate>100)return Gate::InvalidRequest;
    SwordPullPlan plan{};plan.before=slot;plan.consume=c.ticket;
    plan.displayed_item=r.displayed_item;plan.probability_percent=rate;
    std::uint32_t roll=0;
    if(!rng->Next(100,roll) || roll>=100)return Gate::InvalidRandomSample;
    plan.won=roll<static_cast<unsigned>(rate);
    if(plan.won) {
        plan.reward_key=target_key;
    }
    if(!ResolveConfiguredSwordReward(c,plan.won,plan.reward_key,plan.reward))
        return Gate::InvalidRequest;
    out=plan;return Gate::ReadyForAtomicCommit;
}
bool ResolveConfiguredRoundReward(const MahjongRules& c,int round,Reward& out) {
    const auto it=c.rewards.find(round);
    if (it==c.rewards.end() || !it->second.item || !it->second.count) return false;
    out=it->second;return true;
}
bool PlanSwordDailyLogin(const SwordRules& c,const SwordDayState& s,
                          std::uint32_t account,std::uint32_t day,bool active,
                          int level,TicketAccrualProposal& out) {
    if (!account || account!=s.account_id || day!=s.day_key || !active ||
        level<c.minimum_level || !c.ticket.item || !c.ticket.count) return false;
    TicketAccrualProposal p{};p.next=s;
    if (!s.login_ticket_claimed) {
        p.next.login_ticket_claimed=true;p.grant=c.ticket;p.changed=true;
    }
    out=p;return true;
}
bool PlanSwordProperClear(const SwordRules& c,const SwordDayState& s,
                           std::uint32_t account,std::uint32_t day,bool active,
                           int level,bool normal_fatigue_dungeon,
                           bool event_dungeon,bool public_channel,bool duplicate_run,
                           TicketAccrualProposal& out) {
    if (!account || account!=s.account_id || day!=s.day_key || !active ||
        level<c.minimum_level || c.clears_per_ticket<=0 || c.max_clear_tickets<0 ||
        !c.ticket.item || !c.ticket.count) return false;
    TicketAccrualProposal p{};p.next=s;
    if (!normal_fatigue_dungeon || event_dungeon || public_channel || duplicate_run ||
        s.clear_tickets>=static_cast<std::uint32_t>(c.max_clear_tickets)) {
        out=p;return true;
    }
    if (s.proper_clears==UINT32_MAX) return false;
    ++p.next.proper_clears;p.changed=true;
    if (p.next.proper_clears % static_cast<std::uint32_t>(c.clears_per_ticket)==0) {
        ++p.next.clear_tickets;p.grant=c.ticket;
    }
    out=p;return true;
}
bool ValidateTemplateMultiplicity(const MahjongTemplate& t) {
    std::map<std::int32_t,int> counts;
    for (const auto tile:t.npc) if (++counts[tile]>4) return false;
    for (const auto tile:t.user) if (++counts[tile]>4) return false;
    return true;
}
Gate CheckMahjong(const MahjongRules& c,std::uint16_t command,
                   const MahjongRequest& r,const MahjongState& s,bool active,int level) {
    if (command!=941 && command!=942 && command!=943) return Gate::InvalidRequest;
    if (!active) return Gate::Inactive;
    if (s.pending) return Gate::Busy;
    if (level<c.minimum_level) return Gate::BelowMinimumLevel;
    if (command==941) {
        if (s.phase==Phase::Idle) {
            if (r.argument!=1) return Gate::InvalidRequest;
            if (!s.games) return Gate::NoRemainingGames;
            return Gate::ReadyForPolicyProcessing;
        }
        if (s.phase!=Phase::RoundDone || s.result!=1) return Gate::WrongPhase;
        if (r.argument==0) return Gate::ReadyForPolicyProcessing;
        if (r.argument!=int(s.round)+1 || r.argument>c.max_round)
            return Gate::RoundOutOfRange;
        return Gate::ReadyForPolicyProcessing;
    }
    if (command==942) {
        if (r.argument!=0) return Gate::InvalidRequest;
        if (s.phase!=Phase::DrawReady) return Gate::WrongPhase;
        return Gate::ReadyForPolicyProcessing;
    }
    if (s.phase!=Phase::DiscardReady) return Gate::WrongPhase;
    if (r.argument==0 || std::find(s.hand.begin(),s.hand.end(),r.argument)==s.hand.end())
        return Gate::TileNotInHand;
    return Gate::ReadyForPolicyProcessing;
}
Bytes WriteSwordReply(const SwordReply& r) {
    Bytes b;Append(b,r.opaque_00);Put32(b,r.status);Put32(b,r.display_value);
    Append(b,r.opaque_0c);return b;
}
Bytes WriteSwordNotice(const SwordNotice& r) {return Bytes(r.wire.begin(),r.wire.end());}
Bytes WriteMahjongCount(std::uint8_t count,std::uint8_t flag) {return Bytes{count,flag};}
Bytes WriteMahjongStartReply(const MahjongStartReply& r) {
    Bytes b;Append(b,r.opaque_00);Put32(b,r.status);b.push_back(r.round);
    Append(b,r.opaque_09);for (const auto tile:r.opponent) Put32(b,tile);return b;
}
Bytes WriteMahjongShortReply(const MahjongShortReply& r) {
    Bytes b;Append(b,r.opaque_00);Put32(b,r.status);return b;
}
Bytes WriteMahjongPlayNotice(const MahjongPlayNotice& r) {
    Bytes b{r.result,r.value_01};Append(b,r.opaque_02);
    for (const auto tile:r.hand) Put32(b,tile);
    Append(b,r.flags);Append(b,r.opaque_4a);return b;
}
Bytes CommandSuccessBody(const Bytes& specific) {
    Bytes b{1};b.insert(b.end(),specific.begin(),specific.end());return b;
}
Bytes CommandFailureBody(std::uint8_t error) {return Bytes{0,error};}
void ApplyMahjongPlayNotice(MahjongState& s,const MahjongPlayNotice& n) {
    s.result=n.result;s.value_01=n.value_01;s.hand=n.hand;s.flags=n.flags;
}
void ApplyMahjongStartReply(MahjongState& s,const MahjongStartReply& r) {
    s.pending=false;
    if (r.status) return;
    s.round=r.round;
    if (r.round) {s.opponent=r.opponent;s.phase=Phase::Dealing;}
    else {s.opponent.fill(0);s.phase=Phase::Idle;}
}
void ApplyMahjongDrawReply(MahjongState& s) {
    s.pending=false;
    if (s.phase==Phase::DrawReady) s.phase=Phase::Drawing;
}
void ApplyMahjongDiscardReply(MahjongState& s,const MahjongShortReply& r) {
    s.pending=false;
    if (r.status==0 && s.phase==Phase::DiscardReady) s.phase=Phase::DiscardAnimation;
}
} // namespace event11_special
