#ifndef OLDSRV_INCREASE_CHANCE_LOTTERY_RUNTIME_H_
#define OLDSRV_INCREASE_CHANCE_LOTTERY_RUNTIME_H_
#include "infra/network/dispatcher/packet_dispatcher_msg_base.h"
#include "infra/network/packet/PacketHeader.h"
class CUser;
class PacketBuf;
namespace increase_chance_lottery {
bool HasPendingUser(int user_idx);
// Trusted ResetCurCharac boundary, after old-character saves/cache attempts.
// Removes only a live continuation; database intents are never deleted here.
void ClearLiveSidecar(CUser* user);
void InvalidateCharacterCache(CUser* user);
// Called by the existing once-per-second DispatchThread tick, never a save
// gate which may hold CUser's non-recursive mutex.
void TickPendingFailures();
// Returns the original CMD27 business error, or zero when async ownership was
// accepted. The native lottery dispatcher already sends nonzero errors.
int Draw(CUser* user, unsigned short phase, int source_slot);
void LoadState(CUser* user);
class ResetDispatcher
    : public IPacketDispatcher<MSG_BASE, ParamBase, static_cast<ch_state>(0)> {
public:
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};
}  // namespace increase_chance_lottery
#endif
