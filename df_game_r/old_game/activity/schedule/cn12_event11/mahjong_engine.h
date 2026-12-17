#pragma once
#include "event_special_policy.h"
namespace event11_special {
struct GroupDecomposition {
    unsigned groups=0, used_tiles=0;
    std::array<std::uint8_t,14> flags{};
};
// Maximum disjoint count of pairs, triples and same-suit length-three runs.
// This is the requested event rule, NOT standard four melds + exactly one pair.
bool BestEventGroups(const std::vector<std::uint8_t>&,GroupDecomposition&);
enum class RoundPhase { Idle, AwaitDraw, AwaitDiscard, RewardPending, Won, Lost, Finished };
enum class EndReason { None, WonAndLeft, ExchangeExhausted, WindowClosed,
                       Disconnected, BusinessDayReset };
struct GameKey {
    std::uint32_t account_id=0;
    std::int64_t day_key=-1;
    unsigned ordinal=0;
    GameKey() = default;
    GameKey(std::uint32_t account,std::int64_t day,unsigned game)
        : account_id(account),day_key(day),ordinal(game) {}
};
struct RoundRewardIntent { GameKey game; unsigned round=0; Reward reward{}; };
struct RoundRewardCommitProof {
    RoundRewardIntent intent;
    bool database_committed=false;
};
struct RoundState {
    RoundPhase phase=RoundPhase::Idle;
    unsigned round=0, available_games=0, exchange_left=0, draw_cursor=0;
    std::array<std::int32_t,14> npc{};
    std::vector<std::uint8_t> hand, discards, draw_order;
    GroupDecomposition decomposition{};
    GameKey game;
    unsigned reward_intent_mask=0;
    unsigned reward_committed_mask=0;
    Reward pending_reward{};
    EndReason end_reason=EndReason::None;
    EndReason deferred_end_reason=EndReason::None;
};
struct MahjongAccountDay {
    std::uint32_t account_id=0;
    std::int64_t day_key=-1;
    unsigned proper_clears=0, earned_games=0, available_games=0, started_games=0;
};
struct VerifiedDeal {
    int template_group=-1, user_variant=-1;
    std::vector<std::uint8_t> draw_order;
    // Set only by a recovered/explicitly approved server dealing policy. The
    // engine does not choose a template, build/shuffle a wall or infer uniformity.
    bool source_policy_verified=false;
};
enum class NpcSelection { Unspecified, DailyGameOrdinal, UniformPerGame };
struct CompatibilityDealPolicy {
    NpcSelection npc_selection=NpcSelection::Unspecified;
    bool uniform_variant_approved=false;
    bool three_suit_108_without_replacement_approved=false;
};
// Low-level explicit policy form; approved production-candidate entry points
// below use ApprovedMahjongDealPolicy(), with all user-approved switches set.
// Persist its complete output; never call it again to replay a started round.
bool PrepareCompatibilityDeal(const MahjongRules&,unsigned daily_game_ordinal,
                              const CompatibilityDealPolicy&,UniformSampler*,
                              VerifiedDeal&);
CompatibilityDealPolicy ApprovedMahjongDealPolicy();
enum class EngineResult { Ok, InvalidRequest, InvalidRules, InvalidPhase, NoGames, InvalidRound,
    MissingVerifiedDeal, InvalidDeal, ExhaustedDrawSource, InvalidTile,
    NeedsAtomicRewardCommit, MissingRewardIntent, RewardAlreadyIssued,
    InvalidIdentity, ClockMovedBackward, CommitNotConfirmed, InvalidCommitProof };
EngineResult StartMahjongRound(const MahjongRules&,unsigned requested_round,
                               const VerifiedDeal&,RoundState&);
EngineResult DrawMahjong(const MahjongRules&,RoundState&,RoundRewardIntent* intent=nullptr);
EngineResult DiscardMahjong(std::uint8_t tile,RoundState&);
// Every round is paid on win. Leaving a won game NEVER issues another reward.
EngineResult FinishWonMahjong(const MahjongRules&,RoundState&,Reward&);
EngineResult EndMahjongGame(RoundState&,EndReason);
// Claim key is exactly (account_id, day_key, ordinal, round). Returns an intent
// once; DB owner atomically persists next state, unique claim and item/mail.
EngineResult PlanWonRoundReward(const MahjongRules&,RoundState&,RoundRewardIntent&);
EngineResult RetryPendingMahjongReward(const RoundState&,RoundRewardIntent&);
EngineResult ConfirmMahjongRoundReward(const RoundRewardCommitProof&,RoundState&);
bool BusinessDayUtc8At06(std::int64_t unix_seconds,std::int64_t& day_key);
EngineResult ResetMahjongBusinessDay(std::int64_t unix_seconds,MahjongAccountDay&,
                                    RoundState* existing_game=nullptr);
EngineResult CreditMahjongProperClear(const MahjongRules&,bool eligible,
                                      bool duplicate_run,MahjongAccountDay&);
EngineResult BeginApprovedMahjongGame(const MahjongRules&,MahjongAccountDay&,
                                      UniformSampler*,RoundState&);
EngineResult ContinueApprovedMahjongRound(const MahjongRules&,const MahjongAccountDay&,
                                          UniformSampler*,RoundState&);
MahjongPlayNotice ProjectMahjongRound(const RoundState&);
} // namespace event11_special
