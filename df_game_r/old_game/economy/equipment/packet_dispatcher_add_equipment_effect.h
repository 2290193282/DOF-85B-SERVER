#ifndef OLDSRV_OLD_GAME_ECONOMY_EQUIPMENT_PACKET_DISPATCHER_ADD_EQUIPMENT_EFFECT_H_
#define OLDSRV_OLD_GAME_ECONOMY_EQUIPMENT_PACKET_DISPATCHER_ADD_EQUIPMENT_EFFECT_H_

#include "old_data/db/core/i_dispatcher.h"

class CUser;
class PacketBuf;

class Dispatcher_AddEquipmentEffect : public IDispatcher {
public:
    Dispatcher_AddEquipmentEffect();
    virtual ~Dispatcher_AddEquipmentEffect();
    virtual int dispatch_template(CUser* user, PacketBuf& packet);
};

#if defined(__i386__)
static_assert(sizeof(Dispatcher_AddEquipmentEffect) == 0x04u,
              "CMD757 dispatcher must remain vptr-only");
#endif

#endif  // OLDSRV_OLD_GAME_ECONOMY_EQUIPMENT_PACKET_DISPATCHER_ADD_EQUIPMENT_EFFECT_H_
