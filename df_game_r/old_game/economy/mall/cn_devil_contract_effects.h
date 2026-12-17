#ifndef OLDSRV_CN_DEVIL_CONTRACT_EFFECTS_H_
#define OLDSRV_CN_DEVIL_CONTRACT_EFFECTS_H_

#include <stdint.h>

#include "infra/network/dispatcher/packet_dispatcher_msg_base.h"

class CUser;
class CParty;

namespace cn_devil_contract_effects {
// Dispatcher send() must suppress its synchronous reply for this result.
enum { kDeferredReply = -7001 };
void RequestAutoRepair(CUser* user, uint8_t space, uint16_t slot,
                       uint16_t ticket, uint16_t mode);
// True means handled (including a pending request or explicit failure).
bool TryStaminaRecovery(CUser* user);
// Exit-origin, quota-counted recovery; never falls back to spending gold.
bool TryAutomaticStaminaRecovery(CUser* user);
void RecheckAutomaticStaminaRecovery(CUser* user);
void ClearAutomaticStaminaRecovery(CUser* user);
void TickAutomaticStaminaRecovery(uint32_t current_time);
bool HasPendingAutomaticStaminaPenalty(CUser* user);
int QuoteGoldCard(CUser* user, int ordinary_price);
bool TryGoldCard(CUser* user, CParty* party, int card_type, int card);

// svc1 (双倍袖珍罐) counted takeover of CMD27.  Returns true when the
// contract flow owns the open (its completion performs the transaction and
// the post-open handling); false lets the dispatcher run the ordinary path.
bool TryDoubleLottery(CUser* user, unsigned short phase,
                      unsigned short source_slot);
// Read-only view of the doubling grant published around the running open.
bool DoubleLotteryGrant(const CUser* user);
}

// CMD709 (ENUM_CMDPACKET_PREMIUM_SERVICE) C2S usage reports for the
// dungeon-entry services (svc3 buff, svc4 HP/MP recovery).
class DisPatcher_PremiumService
    : public IPacketDispatcher<MSG_BASE, ParamBase, static_cast<ch_state>(0)> {
public:
    DisPatcher_PremiumService() {}
    virtual ~DisPatcher_PremiumService() {}
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf&, MSG_BASE&) { return 0; }
    virtual int process(CUser*, MSG_BASE&, ParamBase&) { return 0; }
};

#endif
