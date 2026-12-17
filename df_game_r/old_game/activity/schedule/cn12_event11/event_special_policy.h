#ifndef EVENT11_SPECIAL_CANDIDATE_POLICY_H
#define EVENT11_SPECIAL_CANDIDATE_POLICY_H
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <vector>

// Candidate only. No DB, inventory mutations, dispatcher binding, RNG or success
// fabrication. Numbers/layouts cite client380_458_ida_evidence.json by VA.
namespace event11_special {
using Bytes = std::vector<std::uint8_t>;
struct Reward { std::uint32_t item, count; };
struct SwordRules {
    int minimum_level, clears_per_ticket, max_clear_tickets;
    Reward ticket, failure_reward;
    std::map<int, Reward> success_rewards;
    int normal_rate_raw, fever_rate_raw; // The denominator is NOT established.
    std::map<int, int> fever_hours;
};
struct MahjongTemplate {
    int group, variant;
    std::array<std::int32_t, 14> npc;
    std::array<std::int32_t, 13> user;
};
struct MahjongRules {
    int minimum_level, max_join, max_round, clears_per_join;
    std::map<int, int> complete_set_raw, exchange_raw;
    std::map<int, Reward> rewards;
    std::vector<MahjongTemplate> templates;
};
struct SwordRequest {
    std::array<std::uint8_t,16> opaque_prefix;
    std::int32_t action, slot, displayed_item;
    std::uint16_t count;
    std::array<std::uint8_t,2> opaque_tail;
};
struct MahjongRequest {
    std::array<std::uint8_t,13> opaque_prefix;
    std::uint8_t argument;
};
bool ReadSwordRequest(const std::uint8_t*, std::size_t, SwordRequest&);
bool ReadMahjongRequest(const std::uint8_t*, std::size_t, MahjongRequest&);

enum class Gate {
    InvalidRequest, Inactive, Busy, WrongPhase, BelowMinimumLevel,
    WrongTicketSlot, InsufficientTickets, TileNotInHand, RoundOutOfRange,
    NoRemainingGames, NeedsAuthoritativeSnapshot, ReadyForPolicyProcessing,
    ReadyForAtomicCommit, InvalidRandomSample, StaleDisplayedItem
};
struct TicketSlot { std::int32_t slot; std::uint32_t item, count; };
// Returns a prerequisite/gap; never authorizes or materializes a reward.
Gate CheckSword(const SwordRules&, const SwordRequest&, bool active,
                bool pending, int level, const TicketSlot& server_slot);
bool ResolveConfiguredSwordReward(const SwordRules&, bool success, int key,
                                  Reward& out);
struct UniformSampler {
    virtual ~UniformSampler() = default;
    // Integration contract: return an unbiased integer in [0, exclusive_bound).
    virtual bool Next(std::uint32_t exclusive_bound,std::uint32_t& out)=0;
};
struct SwordPullPlan {
    TicketSlot before{};
    Reward consume{}, reward{};
    std::int32_t displayed_item=0;
    int probability_percent=0, reward_key=-1;
    bool won=false;
};
// User-approved chance denominator is100. The native field at+24 is the
// bestItemCtrl item id, not a gauge. A win awards the authoritative displayed
// sword; selection of the next shared target is a separate durable transition.
// Plan creation NEVER changes inventory; persist RNG outcome and debit+reward
// together under the real inventory/DB owner before emitting a success packet.
Gate PlanConfiguredSwordPull(const SwordRules&,const SwordRequest&,bool active,
    bool pending,int level,const TicketSlot&,int server_local_hour,
    UniformSampler*,SwordPullPlan&,std::uint32_t authoritative_item);
bool ResolveConfiguredRoundReward(const MahjongRules&, int round, Reward& out);
struct SwordDayState {
    std::uint32_t account_id=0, day_key=0, proper_clears=0, clear_tickets=0;
    bool login_ticket_claimed=false;
};
struct TicketAccrualProposal {
    SwordDayState next;
    Reward grant{};
    bool changed=false;
};
// Account/day key and run-id replay detection must be supplied by a locked DB
// owner. The returned proposal is not a delivered item and has no side effect.
bool PlanSwordDailyLogin(const SwordRules&,const SwordDayState&,
                        std::uint32_t account,std::uint32_t day,bool active,
                        int level,TicketAccrualProposal&);
bool PlanSwordProperClear(const SwordRules&,const SwordDayState&,
                         std::uint32_t account,std::uint32_t day,bool active,
                         int level,bool normal_fatigue_dungeon,
                         bool event_dungeon,bool public_channel,bool duplicate_run,
                         TicketAccrualProposal&);
// Source parser 0x1FCA530: combined NPC+user template has at most four copies.
bool ValidateTemplateMultiplicity(const MahjongTemplate&);

// These are observed native UI phases (0x4FA590), not an invented server game.
enum class Phase : int { Dormant=0, Idle=1, Dealing=2, DrawReady=3,
    DiscardReady=4, Drawing=5, PostDrawAnimation=6, DiscardAnimation=7,
    ResultAnimation=8, RoundDone=9 };
struct MahjongState {
    Phase phase = Phase::Dormant;
    bool pending = false;
    std::uint8_t round = 0, games = 0, result = 0, value_01 = 0;
    std::array<std::int32_t,14> hand{}, opponent{};
    std::array<std::uint8_t,14> flags{};
};
Gate CheckMahjong(const MahjongRules&, std::uint16_t command,
                  const MahjongRequest&, const MahjongState&, bool active,
                  int level);

struct SwordReply { // CMD921, 16-byte specific body after envelope
    std::array<std::uint8_t,4> opaque_00{};
    std::int32_t status=0, display_value=0;
    std::array<std::uint8_t,4> opaque_0c{};
};
struct SwordNotice { // NOTI903, unknown bytes are caller-owned, never guessed.
    std::array<std::uint8_t,48> wire{};
};
struct MahjongStartReply {
    std::array<std::uint8_t,4> opaque_00{};
    std::int32_t status=0;
    std::uint8_t round=0;
    std::array<std::uint8_t,3> opaque_09{};
    std::array<std::int32_t,14> opponent{};
};
struct MahjongShortReply {
    std::array<std::uint8_t,4> opaque_00{};
    std::int32_t status=0;
};
struct MahjongPlayNotice {
    std::uint8_t result=0, value_01=0;
    std::array<std::uint8_t,2> opaque_02{};
    std::array<std::int32_t,14> hand{};
    std::array<std::uint8_t,14> flags{};
    std::array<std::uint8_t,2> opaque_4a{};
};
Bytes WriteSwordReply(const SwordReply&);
Bytes WriteSwordNotice(const SwordNotice&);
Bytes WriteMahjongCount(std::uint8_t count, std::uint8_t open_flag);
Bytes WriteMahjongStartReply(const MahjongStartReply&);
Bytes WriteMahjongShortReply(const MahjongShortReply&);
Bytes WriteMahjongPlayNotice(const MahjongPlayNotice&);
Bytes CommandSuccessBody(const Bytes& specific);
Bytes CommandFailureBody(std::uint8_t error);

// Pure projection of the exact native consumers. This does NOT award, draw,
// select templates or determine wins. The caller must supply committed state.
void ApplyMahjongPlayNotice(MahjongState&, const MahjongPlayNotice&);
void ApplyMahjongStartReply(MahjongState&, const MahjongStartReply&);
void ApplyMahjongDrawReply(MahjongState&);
void ApplyMahjongDiscardReply(MahjongState&, const MahjongShortReply&);
} // namespace event11_special
#endif
