#ifndef OLDSRV_OLD_GAME_APPEARANCE_AVATAR_PACKET_DISPATCHER_GET_AVATAR_SPEC_EVENT_H_
#define OLDSRV_OLD_GAME_APPEARANCE_AVATAR_PACKET_DISPATCHER_GET_AVATAR_SPEC_EVENT_H_

#include <stdint.h>

#include "infra/network/dispatcher/packet_dispatcher_msg_base.h"

class CUser;
class PacketBuf;

// CMD634 has an exact empty body.  A distinct message type keeps the formal
// dispatcher provider unique without inventing fields in the 13-byte base.
struct MSG_GET_AVATAR_SPEC_EVENT : public MSG_BASE {
    MSG_GET_AVATAR_SPEC_EVENT();
};

struct stGetAvatarSpecEvent : public ParamBase {
    stGetAvatarSpecEvent();
    virtual ~stGetAvatarSpecEvent();

    uint8_t is_success;
    uint8_t error_code;
};

#if defined(__i386__)
static_assert(sizeof(MSG_GET_AVATAR_SPEC_EVENT) == 0x0du,
              "CMD634 empty request must retain the MSG_BASE extent");
static_assert(sizeof(stGetAvatarSpecEvent) == 0x08u,
              "CMD634 result must retain ParamBase plus two response bytes");
#endif

namespace avatar_spec_event {

// Business owner boundary.  Install one provider during startup, before the
// network threads begin.  Returning true selects the empty success response;
// returning false selects the common failure envelope and may set error_code.
// The transport remains available with no provider, but fails closed.
typedef bool (*RequestProvider)(CUser* user, uint8_t* error_code);

bool SetRequestProvider(RequestProvider provider);
RequestProvider GetRequestProvider();

}  // namespace avatar_spec_event

// The target client actively registers CMD634.  This owner deliberately uses
// the state-0 transport base because the target binary proves wire shape, not
// an official server-side state gate; the eventual event provider owns that
// policy and remains a separate runtime blocker.
class Dispatcher_GetAvatarSpecEvent
    : public IPacketDispatcher<MSG_GET_AVATAR_SPEC_EVENT,
                               stGetAvatarSpecEvent,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_GetAvatarSpecEvent();
    virtual ~Dispatcher_GetAvatarSpecEvent();

    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
    virtual void send(CUser* user, ParamBase& param);
};

#if defined(__i386__)
static_assert(sizeof(Dispatcher_GetAvatarSpecEvent) == 0x04u,
              "CMD634 dispatcher must remain a vptr-only owner");
#endif

#endif  // OLDSRV_OLD_GAME_APPEARANCE_AVATAR_PACKET_DISPATCHER_GET_AVATAR_SPEC_EVENT_H_
