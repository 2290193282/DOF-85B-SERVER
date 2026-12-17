#ifndef OLDSRV_PACKET_DISPATCHER_BREAK_GUILD_H_
#define OLDSRV_PACKET_DISPATCHER_BREAK_GUILD_H_

#include "infra/network/dispatcher/packet_dispatcher_msg_base.h"

struct Packet_Guild_Reply_Secede;

namespace break_guild_request {

bool IsPending(CUser* user);
bool TrackOrdinary(CUser* user);
void Detach(CUser* user);
// Returns true only for a reply owned by CMD303; ordinary CMD143 is untouched.
bool HandleReply(CUser* user, const Packet_Guild_Reply_Secede& reply);

}  // namespace break_guild_request

class Dispatcher_BreakGuild
    : public IPacketDispatcher<MSG_BASE, ParamBase, static_cast<ch_state>(0)> {
public:
  Dispatcher_BreakGuild();
  virtual ~Dispatcher_BreakGuild();
  virtual int dispatch_sig(CUser* user, PacketBuf& packet);
  virtual int read(PacketBuf& packet, MSG_BASE& message);
  virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

#endif
