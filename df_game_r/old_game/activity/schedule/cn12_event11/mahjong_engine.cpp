#include "mahjong_engine.h"
#include <algorithm>
#include <functional>
#include <map>
#include <limits>

namespace event11_special {
namespace {
bool Tile(std::uint8_t t) {return (t>=11&&t<=19)||(t>=21&&t<=29)||(t>=31&&t<=39);}
struct Partition {std::vector<unsigned> masks;unsigned used=0;};
bool Better(const Partition& a,const Partition& b) {
    if(a.masks.size()!=b.masks.size())return a.masks.size()>b.masks.size();
    if(a.used!=b.used)return a.used>b.used;
    return a.masks<b.masks;
}
bool IsGroup(const std::vector<std::uint8_t>& t,unsigned i,unsigned j,unsigned k) {
    auto a=t[i],b=t[j],c=t[k];
    if(a==b&&b==c)return true;
    std::array<std::uint8_t,3> x{a,b,c};std::sort(x.begin(),x.end());
    return x[0]/10==x[2]/10&&x[1]==x[0]+1&&x[2]==x[0]+2;
}
}
bool BestEventGroups(const std::vector<std::uint8_t>& tiles,GroupDecomposition& out) {
    if(tiles.size()>14)return false;
    std::map<std::uint8_t,unsigned> counts;
    for(auto t:tiles)if(!Tile(t)||++counts[t]>4)return false;
    std::map<unsigned,Partition> memo;
    std::function<Partition(unsigned)> solve=[&](unsigned mask)->Partition {
        if(!mask)return {};
        const auto found=memo.find(mask);if(found!=memo.end())return found->second;
        unsigned i=0;while(!(mask&(1U<<i)))++i;
        const unsigned without=mask&~(1U<<i);
        Partition best=solve(without); // Leaving a tile unused is legal.
        const auto consider=[&](unsigned group,unsigned n) {
            auto candidate=solve(mask&~group);
            candidate.masks.push_back(group);std::sort(candidate.masks.begin(),candidate.masks.end());
            candidate.used+=n;if(Better(candidate,best))best=candidate;
        };
        for(unsigned j=i+1;j<tiles.size();++j)if(mask&(1U<<j)) {
            if(tiles[i]==tiles[j])consider((1U<<i)|(1U<<j),2);
            for(unsigned k=j+1;k<tiles.size();++k)
                if((mask&(1U<<k))&&IsGroup(tiles,i,j,k))
                    consider((1U<<i)|(1U<<j)|(1U<<k),3);
        }
        memo[mask]=best;return best;
    };
    const auto best=solve((1U<<tiles.size())-1U);
    GroupDecomposition result{};result.groups=static_cast<unsigned>(best.masks.size());result.used_tiles=best.used;
    for(unsigned g=0;g<best.masks.size();++g)
        for(unsigned i=0;i<tiles.size();++i)if(best.masks[g]&(1U<<i))
            result.flags[i]=static_cast<std::uint8_t>(g+1);
    out=result;return true;
}
bool PrepareCompatibilityDeal(const MahjongRules& rules,unsigned ordinal,
                              const CompatibilityDealPolicy& policy,
                              UniformSampler* rng,VerifiedDeal& out) {
    if(!rng || policy.npc_selection==NpcSelection::Unspecified ||
       !policy.uniform_variant_approved ||
       !policy.three_suit_108_without_replacement_approved ||
       !ordinal || rules.max_join<=0 || ordinal>static_cast<unsigned>(rules.max_join))return false;
    std::map<int,std::map<int,const MahjongTemplate*>> groups;
    for(const auto& t:rules.templates) {
        if(groups[t.group].count(t.variant))return false;
        groups[t.group][t.variant]=&t;
    }
    if(groups.empty()||groups.size()>UINT32_MAX)return false;
    int group=-1;
    if(policy.npc_selection==NpcSelection::DailyGameOrdinal)group=static_cast<int>(ordinal)-1;
    else if(policy.npc_selection==NpcSelection::UniformPerGame) {
        std::uint32_t choice=0;const auto size=static_cast<std::uint32_t>(groups.size());
        if(!rng->Next(size,choice)||choice>=size)return false;
        auto selected=groups.begin();std::advance(selected,choice);group=selected->first;
    } else return false;
    const auto found=groups.find(group);
    if(found==groups.end()||found->second.empty()||found->second.size()>UINT32_MAX)return false;
    std::uint32_t variant=0;const auto count=static_cast<std::uint32_t>(found->second.size());
    if(!rng->Next(count,variant)||variant>=count)return false;
    auto chosen=found->second.begin();std::advance(chosen,variant);
    const auto& t=*chosen->second;
    std::map<unsigned,unsigned> copies;
    for(unsigned suit=1;suit<=3;++suit)for(unsigned rank=1;rank<=9;++rank)copies[suit*10+rank]=4;
    for(auto tile:t.npc) {
        const auto it=copies.find(static_cast<unsigned>(tile));
        if(it==copies.end()||!it->second)return false;--it->second;
    }
    for(auto tile:t.user) {
        const auto it=copies.find(static_cast<unsigned>(tile));
        if(it==copies.end()||!it->second)return false;--it->second;
    }
    VerifiedDeal result;result.template_group=group;result.user_variant=chosen->first;
    for(const auto& row:copies)for(unsigned i=0;i<row.second;++i)
        result.draw_order.push_back(static_cast<std::uint8_t>(row.first));
    if(result.draw_order.size()!=81)return false;
    for(std::uint32_t n=81;n>1;--n) {
        std::uint32_t at=0;if(!rng->Next(n,at)||at>=n)return false;
        std::swap(result.draw_order[n-1],result.draw_order[at]);
    }
    result.source_policy_verified=true;out=result;return true;
}
CompatibilityDealPolicy ApprovedMahjongDealPolicy() {
    CompatibilityDealPolicy p;
    p.npc_selection=NpcSelection::DailyGameOrdinal;
    p.uniform_variant_approved=true;
    p.three_suit_108_without_replacement_approved=true;
    return p;
}
EngineResult StartMahjongRound(const MahjongRules& rules,unsigned round,
                                const VerifiedDeal& deal,RoundState& state) {
    if(rules.max_round<=0)return EngineResult::InvalidRules;
    if(round<1||round>static_cast<unsigned>(rules.max_round))return EngineResult::InvalidRound;
    if(state.phase==RoundPhase::Idle) {
        if(round!=1)return EngineResult::InvalidRound;
        if(!state.available_games)return EngineResult::NoGames;
    } else if(state.phase==RoundPhase::Won) {
        if(round!=state.round+1)return EngineResult::InvalidRound;
        if(!state.round || !(state.reward_committed_mask&(1U<<(state.round-1))))
            return EngineResult::CommitNotConfirmed;
    } else return EngineResult::InvalidPhase;
    if(!deal.source_policy_verified)return EngineResult::MissingVerifiedDeal;
    const auto exchange=rules.exchange_raw.find(static_cast<int>(round));
    const auto goal=rules.complete_set_raw.find(static_cast<int>(round));
    if(exchange==rules.exchange_raw.end()||goal==rules.complete_set_raw.end()||
       exchange->second<=0||exchange->second>255||goal->second<=0||goal->second>7)
        return EngineResult::InvalidRules;
    const MahjongTemplate* selected=nullptr;
    for(const auto& t:rules.templates)if(t.group==deal.template_group&&t.variant==deal.user_variant) {
        if(selected)return EngineResult::InvalidRules;
        selected=&t;
    }
    if(!selected||!ValidateTemplateMultiplicity(*selected)||deal.draw_order.empty())return EngineResult::InvalidDeal;
    RoundState next;next.phase=RoundPhase::AwaitDraw;next.round=round;
    next.game=state.game;
    next.reward_intent_mask=state.phase==RoundPhase::Won?state.reward_intent_mask:0;
    next.reward_committed_mask=state.phase==RoundPhase::Won?state.reward_committed_mask:0;
    next.available_games=state.available_games-(state.phase==RoundPhase::Idle?1U:0U);
    next.exchange_left=static_cast<unsigned>(exchange->second);next.npc=selected->npc;
    std::map<unsigned,unsigned> all;
    for(auto t:selected->npc) {
        if(t<0||t>255||!Tile(static_cast<std::uint8_t>(t))||++all[static_cast<unsigned>(t)]>4)return EngineResult::InvalidDeal;
    }
    for(auto t:selected->user) {
        if(t<0||t>255||!Tile(static_cast<std::uint8_t>(t))||++all[static_cast<unsigned>(t)]>4)return EngineResult::InvalidDeal;
        next.hand.push_back(static_cast<std::uint8_t>(t));
    }
    for(auto t:deal.draw_order)if(!Tile(t)||++all[t]>4)return EngineResult::InvalidDeal;
    next.draw_order=deal.draw_order;
    if(!BestEventGroups(next.hand,next.decomposition))return EngineResult::InvalidDeal;
    state=next;return EngineResult::Ok;
}
EngineResult DrawMahjong(const MahjongRules& rules,RoundState& state,RoundRewardIntent* intent) {
    if(state.phase!=RoundPhase::AwaitDraw||state.hand.size()!=13)return EngineResult::InvalidPhase;
    if(!state.exchange_left)return EngineResult::InvalidPhase;
    const auto goal=rules.complete_set_raw.find(static_cast<int>(state.round));
    if(goal==rules.complete_set_raw.end()||goal->second<1)return EngineResult::InvalidRules;
    if(state.draw_cursor>=state.draw_order.size())return EngineResult::ExhaustedDrawSource;
    RoundState next=state;const auto tile=next.draw_order[next.draw_cursor++];
    if(!Tile(tile))return EngineResult::InvalidTile;
    next.hand.push_back(tile);--next.exchange_left;
    if(!BestEventGroups(next.hand,next.decomposition))return EngineResult::InvalidDeal;
    if(next.decomposition.groups>=static_cast<unsigned>(goal->second)) {
        if(!intent)return EngineResult::MissingRewardIntent;
        next.phase=RoundPhase::Won;
        RoundRewardIntent proposed{};
        const auto result=PlanWonRoundReward(rules,next,proposed);
        if(result!=EngineResult::NeedsAtomicRewardCommit)return result;
        *intent=proposed;state=next;return result;
    }
    else if(!next.exchange_left) {
        next.phase=RoundPhase::Lost;next.end_reason=EndReason::ExchangeExhausted;
    }
    else next.phase=RoundPhase::AwaitDiscard;
    state=next;return EngineResult::Ok;
}
EngineResult DiscardMahjong(std::uint8_t tile,RoundState& state) {
    if(state.phase!=RoundPhase::AwaitDiscard||state.hand.size()!=14)return EngineResult::InvalidPhase;
    const auto at=std::find(state.hand.begin(),state.hand.end(),tile);
    if(!Tile(tile)||at==state.hand.end())return EngineResult::InvalidTile;
    RoundState next=state;
    next.hand.erase(next.hand.begin()+std::distance(state.hand.begin(),at));
    next.discards.push_back(tile);next.phase=RoundPhase::AwaitDraw;
    if(!BestEventGroups(next.hand,next.decomposition))return EngineResult::InvalidDeal;
    state=next;return EngineResult::Ok;
}
EngineResult FinishWonMahjong(const MahjongRules& rules,RoundState& state,Reward& reward) {
    (void)rules;
    if(state.phase!=RoundPhase::Won)return EngineResult::InvalidPhase;
    if(!state.round || state.round>31 || !(state.reward_committed_mask&(1U<<(state.round-1))))
        return EngineResult::CommitNotConfirmed;
    state.phase=RoundPhase::Finished;state.end_reason=EndReason::WonAndLeft;
    reward={0,0};return EngineResult::Ok;
}
EngineResult PlanWonRoundReward(const MahjongRules& rules,RoundState& state,RoundRewardIntent& out) {
    if(state.phase==RoundPhase::RewardPending)return EngineResult::RewardAlreadyIssued;
    if(state.phase!=RoundPhase::Won)return EngineResult::InvalidPhase;
    if(!state.game.account_id || state.game.day_key<0 || !state.game.ordinal ||
       rules.max_join<=0 || state.game.ordinal>static_cast<unsigned>(rules.max_join))
        return EngineResult::InvalidIdentity;
    if(!state.round || state.round>31 || rules.max_round<=0 ||
       state.round>static_cast<unsigned>(rules.max_round))return EngineResult::InvalidRound;
    const unsigned bit=1U<<(state.round-1);
    if(state.reward_intent_mask&bit)return EngineResult::RewardAlreadyIssued;
    RoundRewardIntent proposed;proposed.game=state.game;proposed.round=state.round;
    if(!ResolveConfiguredRoundReward(rules,static_cast<int>(state.round),proposed.reward))
        return EngineResult::InvalidRules;
    state.reward_intent_mask|=bit;state.pending_reward=proposed.reward;
    state.phase=RoundPhase::RewardPending;out=proposed;return EngineResult::NeedsAtomicRewardCommit;
}
EngineResult RetryPendingMahjongReward(const RoundState& state,RoundRewardIntent& out) {
    if(state.phase!=RoundPhase::RewardPending)return EngineResult::InvalidPhase;
    if(!state.pending_reward.item || !state.pending_reward.count)return EngineResult::InvalidRules;
    RoundRewardIntent intent;intent.game=state.game;intent.round=state.round;intent.reward=state.pending_reward;
    out=intent;return EngineResult::NeedsAtomicRewardCommit;
}
EngineResult ConfirmMahjongRoundReward(const RoundRewardCommitProof& proof,RoundState& state) {
    const auto& intent=proof.intent;
    if(intent.game.account_id!=state.game.account_id || intent.game.day_key!=state.game.day_key ||
       intent.game.ordinal!=state.game.ordinal || intent.round!=state.round ||
       !state.round || state.round>31 || intent.reward.item!=state.pending_reward.item ||
       intent.reward.count!=state.pending_reward.count)return EngineResult::InvalidCommitProof;
    const unsigned bit=1U<<(state.round-1);
    if(state.reward_committed_mask&bit)return EngineResult::RewardAlreadyIssued;
    if(state.phase!=RoundPhase::RewardPending || !(state.reward_intent_mask&bit))
        return EngineResult::InvalidPhase;
    if(!proof.database_committed)return EngineResult::CommitNotConfirmed;
    state.reward_committed_mask|=bit;
    if(state.deferred_end_reason!=EndReason::None) {
        state.phase=RoundPhase::Finished;state.end_reason=state.deferred_end_reason;
    } else state.phase=RoundPhase::Won;
    return EngineResult::Ok;
}
EngineResult EndMahjongGame(RoundState& state,EndReason reason) {
    if(reason!=EndReason::WindowClosed && reason!=EndReason::Disconnected &&
       reason!=EndReason::BusinessDayReset)return EngineResult::InvalidRequest;
    if(state.phase==RoundPhase::Idle)return EngineResult::InvalidPhase;
    if(state.phase==RoundPhase::Finished)return EngineResult::Ok;
    if(state.phase==RoundPhase::RewardPending) {
        if(state.deferred_end_reason==EndReason::None)state.deferred_end_reason=reason;
        return EngineResult::NeedsAtomicRewardCommit;
    }
    state.phase=RoundPhase::Finished;state.end_reason=reason;
    // Preserve game key, used game count and all prior round reward intents.
    return EngineResult::Ok;
}
bool BusinessDayUtc8At06(std::int64_t unix_seconds,std::int64_t& out) {
    if(unix_seconds<0 || unix_seconds>std::numeric_limits<std::int64_t>::max()-7200)return false;
    // UTC+8 minus 06:00 reset shifts the UTC epoch by +02:00.
    out=(unix_seconds+7200)/86400;return true;
}
EngineResult ResetMahjongBusinessDay(std::int64_t now,MahjongAccountDay& account,RoundState* game) {
    std::int64_t day=0;
    if(!account.account_id || !BusinessDayUtc8At06(now,day))return EngineResult::InvalidIdentity;
    if(account.day_key>day)return EngineResult::ClockMovedBackward;
    if(game && game->game.account_id && game->game.account_id!=account.account_id)
        return EngineResult::InvalidIdentity;
    if(account.day_key==day)return EngineResult::Ok;
    if(game && game->phase!=RoundPhase::Idle && game->phase!=RoundPhase::Finished)
        EndMahjongGame(*game,EndReason::BusinessDayReset);
    account.day_key=day;account.proper_clears=0;account.earned_games=0;
    account.available_games=0;account.started_games=0;
    return EngineResult::Ok;
}
EngineResult CreditMahjongProperClear(const MahjongRules& rules,bool eligible,
                                      bool duplicate,MahjongAccountDay& account) {
    if(!account.account_id || account.day_key<0)return EngineResult::InvalidIdentity;
    if(rules.clears_per_join<=0 || rules.max_join<=0)return EngineResult::InvalidRules;
    if(!eligible || duplicate || account.earned_games>=static_cast<unsigned>(rules.max_join))return EngineResult::Ok;
    if(account.proper_clears==UINT32_MAX || account.available_games==UINT32_MAX)return EngineResult::InvalidRules;
    ++account.proper_clears;
    if(account.proper_clears%static_cast<unsigned>(rules.clears_per_join)==0) {
        ++account.earned_games;++account.available_games;
    }
    return EngineResult::Ok;
}
EngineResult BeginApprovedMahjongGame(const MahjongRules& rules,MahjongAccountDay& account,
                                      UniformSampler* rng,RoundState& state) {
    if(!account.account_id || account.day_key<0)return EngineResult::InvalidIdentity;
    // Native client 0x4FAC40 moves the final won round directly to Idle and
    // emits no explicit finish request. Its next round=1 starts a new game.
    const bool terminal_win=state.phase==RoundPhase::Won&&rules.max_round>0&&
        state.round==static_cast<unsigned>(rules.max_round)&&state.round<=31&&
        (state.reward_committed_mask&(1U<<(state.round-1)));
    if(state.phase!=RoundPhase::Idle && state.phase!=RoundPhase::Finished &&
       state.phase!=RoundPhase::Lost&&!terminal_win)return EngineResult::InvalidPhase;
    if(!account.available_games)return EngineResult::NoGames;
    if(rules.max_join<=0 || account.started_games>=static_cast<unsigned>(rules.max_join))return EngineResult::NoGames;
    const unsigned ordinal=account.started_games+1;
    VerifiedDeal deal;
    if(!PrepareCompatibilityDeal(rules,ordinal,ApprovedMahjongDealPolicy(),rng,deal))
        return EngineResult::InvalidDeal;
    RoundState next;next.available_games=account.available_games;
    next.game={account.account_id,account.day_key,ordinal};
    const auto result=StartMahjongRound(rules,1,deal,next);
    if(result!=EngineResult::Ok)return result;
    ++account.started_games;--account.available_games;state=next;return EngineResult::Ok;
}
EngineResult ContinueApprovedMahjongRound(const MahjongRules& rules,const MahjongAccountDay& account,
                                         UniformSampler* rng,RoundState& state) {
    if(rules.max_round<=0)return EngineResult::InvalidRules;
    if(state.game.account_id!=account.account_id || state.game.day_key!=account.day_key)
        return EngineResult::InvalidIdentity;
    if(state.phase!=RoundPhase::Won)return EngineResult::InvalidPhase;
    if(state.round>=static_cast<unsigned>(rules.max_round))return EngineResult::InvalidRound;
    VerifiedDeal deal;
    if(!PrepareCompatibilityDeal(rules,state.game.ordinal,ApprovedMahjongDealPolicy(),rng,deal))
        return EngineResult::InvalidDeal;
    return StartMahjongRound(rules,state.round+1,deal,state);
}
MahjongPlayNotice ProjectMahjongRound(const RoundState& state) {
    MahjongPlayNotice n{};
    n.result=state.phase==RoundPhase::Won?1:state.phase==RoundPhase::Lost?2:0;
    n.value_01=static_cast<std::uint8_t>(state.exchange_left);
    for(std::size_t i=0;i<state.hand.size()&&i<14;++i)n.hand[i]=state.hand[i];
    n.flags=state.decomposition.flags;return n;
}
} // namespace event11_special
