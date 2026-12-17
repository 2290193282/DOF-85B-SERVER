#ifndef OLDSRV_DREAM_AVATAR_BIND_DISPATCHER_H_
#define OLDSRV_DREAM_AVATAR_BIND_DISPATCHER_H_

#include "infra/network/dispatcher/packet_dispatcher_msg_base.h"

class CUser;
class PacketBuf;


class Dispatcher_DreamAvatarBind
    : public IPacketDispatcher<MSG_BASE, ParamBase, static_cast<ch_state>(0)> {
public:
    Dispatcher_DreamAvatarBind();
    virtual ~Dispatcher_DreamAvatarBind();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf&, MSG_BASE&) { return 0; }
    virtual int process(CUser*, MSG_BASE&, ParamBase&) { return 0; }
};

#if defined(__i386__)
static_assert(sizeof(Dispatcher_DreamAvatarBind) == 4u,
              "Dream bind dispatcher must keep its base-only i386 layout");
#endif

#endif
