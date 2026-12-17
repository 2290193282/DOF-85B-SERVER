#ifndef OLDSRV_OLD_GAME_DUNGEON_ESCORT_GOLDEN_COMMERCE_H_
#define OLDSRV_OLD_GAME_DUNGEON_ESCORT_GOLDEN_COMMERCE_H_

#include <stdint.h>

#include "common/manager/taiwan_interface_inter_dispatcher.h"
#include "infra/concurrent/timer/timer_sig.h"
#include "old_game/dungeon/escort/golden_commerce_types.h"

class CParty;
class CUser;
class PacketBuf;

namespace golden_commerce {

enum {
    kOrdinaryPartySeatCount = 4,
    // The original 175-entry TimerDispatcher leaves message 159 empty
    // (158 is QuickParty matching and 160 is AssaultGhost).  This sidecar
    // owns that exact vacant slot for the Golden-Commerce selection deadline;
    // expiry fills missing free choices and commits the shared CMD547 start.
    kSelectionDeadlineTimerMessage = 159,
};

class TimerSelectionDeadline : public TimerSig {
public:
    TimerSelectionDeadline();
    virtual ~TimerSelectionDeadline();
    virtual int dispatch_sig(int party_index,
                             int run_token_hi,
                             unsigned int run_token_lo);
};

// Read-only diagnostic snapshot.  The four seats are the ordinary CParty
// seats; member_unique_ids are the u16 identities consumed by NOTI479.
struct PartySnapshot {
    PartySnapshot();

    int party_index;
    int dungeon_index;
    bool opened;
    bool started;
    bool completed;
    uint16_t cart_unique_id;
    uint32_t cart_monster_id;
    uint32_t cart_max_hp;
    uint32_t cart_remaining_hp;
    uint8_t authoritative_percent;
    uint16_t member_unique_ids[kOrdinaryPartySeatCount];
    int selected_item_ids[kOrdinaryPartySeatCount];
};

// Called after the current map has instantiated its official [map move
// monster].  The first call captures the immutable roster/cart identity and
// emits the exact empty NOTI480.  Repeated map-load calls rebind only the new
// cart object and preserve the server-owned remaining-HP ratio.
bool BeginSelection(CParty* party);
bool OnMapLoaded(CParty* party);

// NOTI476 is a deferred client record: its handler only queues the cart, and
// NOTI30 consumes that queue while completing the scene transition.  Call
// this after the client has handled NOTI28/29 but immediately before the
// server sends NOTI30 for every room.
bool SendCartBeforeFinishLoading(CParty* party);

// CMD541 integration: call AuthorizeCartMovement after the ordinary move
// request has resolved its current-map entity but before commit/broadcast.
// It returns true for every non-Golden entity, so an unconditional shared
// call cannot disturb ordinary dungeon movement.  The committed hook is
// idempotent and records no client-supplied position as reward authority.
bool AuthorizeCartMovement(CParty* party, uint16_t entity_unique_id);
void OnCartMovementCommitted(CParty* party, uint16_t entity_unique_id);

// The SDC owner calls this only after it has independently validated and
// recomputed the damage from server combat state.  request_fingerprint is a
// stable nonzero digest of the exact validated request and prevents replay.
bool ObserveValidatedCartDamage(CParty* party,
                                uint16_t entity_unique_id,
                                uint32_t authoritative_damage,
                                uint64_t request_fingerprint);

// Returns true for all three official Golden-Commerce dungeons so the shared
// result owner cannot fall back to an ordinary reward path.  A successful
// settlement is frozen only for a started session, a clear result, and the
// authoritative boss-room state.
bool OnPartyDungeonResult(CParty* party,
                          int dungeon_index,
                          bool cleared);

// Official GoldenCommerce.info [exp rate] applies only to current members of
// a started, unsettled Golden-Commerce session.
unsigned int ScaleMonsterExperience(CParty* party,
                                    CUser* user,
                                    unsigned int experience);

// Lifecycle/DB retry boundaries.  `now_epoch` is seconds.  ResetParty is for
// abandon/destruction, not the successful result transition itself: pending
// durable claims must remain correlated until their inner-27 response.
void OnPeriodicTick(uint32_t now_epoch);
void OnUserDisconnect(CUser* user);
// Ordinary battle reset must retain a completed run until its CMD548 claims
// have either completed or reached the bounded timeout.  Pool reuse uses the
// explicit force-release boundary instead.
void ResetParty(CParty* party);
void ReleaseParty(CParty* party);

bool CopySnapshot(CParty* party, PartySnapshot& snapshot);

// Exact 140828 command bodies.
int HandleLoadingCart(CUser* user, PacketBuf& packet);  // CMD546: u32 item id
int HandleStart(CUser* user, PacketBuf& packet);        // CMD554: empty
int HandleReward(CUser* user, PacketBuf& packet);       // CMD548: u8 percent

// Typed DB -> game response boundary for Taiwan inner 27.
void OnRewardClaimResult(CUser* user,
                         const RewardClaimMessage& response);

}  // namespace golden_commerce_0828

class InterGoldenCommerceReward
    : public TaiwanInterfaceInterDispatcher {
public:
    InterGoldenCommerceReward();
    virtual ~InterGoldenCommerceReward();
    virtual int dispatch_sig(CUser* user, char* payload, int payload_size);
};

#if defined(__i386__)
static_assert(sizeof(InterGoldenCommerceReward) == 0x08u,
              "Golden Commerce Taiwan Inter owner must preserve base ABI");
#endif

#endif  // OLDSRV_OLD_GAME_DUNGEON_ESCORT_GOLDEN_COMMERCE_0828_H_
