#ifndef OLDSRV_FALLEN_VILLAGE_RUNTIME_H_
#define OLDSRV_FALLEN_VILLAGE_RUNTIME_H_
#include <stdint.h>
#include "infra/network/dispatcher/packet_dispatcher_msg_base.h"
class CUser;
class PacketBuf;
class PacketGuard;

namespace fallen_village {
struct SummonRequest {
    uint16_t entity_kind;
    int32_t monster_id;
    int32_t sequence;
    int32_t map_id;
    uint16_t grid_x;
    uint16_t grid_y;
    uint8_t count;
};
bool ReadRequest(PacketBuf&, SummonRequest&);
bool BuildReply(PacketGuard&, const SummonRequest&, bool success,
                uint16_t monster_uid, uint8_t rank, uint16_t level);
void SendFailure(CUser*, const SummonRequest&);
}

namespace slot_escape {
// CMD620 carries the active PVF summon-line phase index, not an arbitrary
// monster template. The response binds the PVF summon key to a server UID.
bool ReadRequest(PacketBuf&, int32_t& phase_index);
bool BuildReply(PacketGuard&, bool success, int32_t summon_key,
                int32_t monster_level, int32_t monster_uid);
void SendFailure(CUser*);
}

// Only the authored DGN2010 and DGN2016 conditional BOSS requests are
// supported. Generic skill/APC summons remain explicit rejections, not
// arbitrary client-selected spawns.
class Dispatcher_FallenVillageSummon
    : public IPacketDispatcher<MSG_BASE, ParamBase, static_cast<ch_state>(0)> {
public:
    Dispatcher_FallenVillageSummon();
    virtual ~Dispatcher_FallenVillageSummon();
    virtual int dispatch_sig(CUser*, PacketBuf&);
    virtual int read(PacketBuf&, MSG_BASE&);
    virtual int process(CUser*, MSG_BASE&, ParamBase&);
};

class Dispatcher_SlotEscapeSummonTimeLine
    : public IPacketDispatcher<MSG_BASE, ParamBase, static_cast<ch_state>(0)> {
public:
    Dispatcher_SlotEscapeSummonTimeLine();
    virtual ~Dispatcher_SlotEscapeSummonTimeLine();
    virtual int dispatch_sig(CUser*, PacketBuf&);
    virtual int read(PacketBuf&, MSG_BASE&);
    virtual int process(CUser*, MSG_BASE&, ParamBase&);
};
#endif
