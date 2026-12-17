#ifndef OLDSRV_OLD_GAME_PLAYER_CORE_PACKET_DISPATCHER_DISGUISE_REQUEST_H_
#define OLDSRV_OLD_GAME_PLAYER_CORE_PACKET_DISPATCHER_DISGUISE_REQUEST_H_

#include <stdint.h>

#include "infra/network/dispatcher/packet_dispatcher_msg_base.h"

namespace disguise_request_state {

// CMD44 arms one short-lived, item-bound continuation only after validating
// the exact registered disguise prototype.  CMD211 consumes it exactly once;
// the three-byte request cannot otherwise prove which stackable was spent.
bool CanArm(uint32_t item_id);
bool Arm(CUser* user, uint32_t item_id);
bool Consume(CUser* user, uint8_t kind, uint16_t disguise_id);
void Clear(CUser* user);

}  // namespace disguise_request_state

// 0627 server owner: 13_database_dispatch/Dispatcher_DisguiseRequest.
// Target DNF12 keeps the original exact u8 kind + u16 model-id body.
class Dispatcher_DisguiseRequest
    : public IPacketDispatcher<MSG_BASE, ParamBase, static_cast<ch_state>(0)> {
public:
    // IDA_EA: 0x85969A0 (0627 server)
    Dispatcher_DisguiseRequest();

    // IDA_EA: 0x824168C / 0x82416BC (0627 server)
    virtual ~Dispatcher_DisguiseRequest();

    // IDA_EA: 0x821B256 (0627 server)
    // CLIENT_EA: sub_BC73E0 @0x00BC73E0 (0828 client sender)
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);

    // IDA_EA: 0x8233D8A (0627 server)
    virtual int read(PacketBuf& packet, MSG_BASE& message);

    // IDA_EA: 0x8233D94 (0627 server)
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

#if defined(__i386__)
static_assert(sizeof(Dispatcher_DisguiseRequest) == 0x04u,
              "CMD211 dispatcher must retain its i386 base-only ABI");
#endif

#endif  // OLDSRV_OLD_GAME_PLAYER_CORE_PACKET_DISPATCHER_DISGUISE_REQUEST_H_
