#ifndef OLDSRV_OLD_GAME_ECONOMY_EQUIPMENT_PACKET_DISPATCHER_ADD_EQUIPMENT_SOCKET_H_
#define OLDSRV_OLD_GAME_ECONOMY_EQUIPMENT_PACKET_DISPATCHER_ADD_EQUIPMENT_SOCKET_H_

#include "old_data/db/core/i_dispatcher.h"

class CUser;
class PacketBuf;

// DNF12 CMD720 is the ordinary-equipment socket-opening entry transaction.
// It is deliberately independent from CMD206 ADD_AVATAR_SOCKET: the latter
// owns user_items.jewel_socket for avatar equipment, while CMD720 persists the
// ordinary equipment's compact-list socket state and opens client event 517.
class Dispatcher_AddEquipmentSocket : public IDispatcher {
public:
    Dispatcher_AddEquipmentSocket();
    virtual ~Dispatcher_AddEquipmentSocket();
    virtual int dispatch_template(CUser* user, PacketBuf& packet);
};

// CMD719 applies one or two ordinary [avatar emblem] stackables to the opened
// equipment sockets.  Despite the legacy enum name, this is not CMD371 Third
// Chronicle enchanting and does not mutate ChronicleRandomOptionInfo.
class Dispatcher_UseEmblemForEquipment : public IDispatcher {
public:
    Dispatcher_UseEmblemForEquipment();
    virtual ~Dispatcher_UseEmblemForEquipment();
    virtual int dispatch_template(CUser* user, PacketBuf& packet);
};

#if defined(__i386__)
static_assert(sizeof(Dispatcher_AddEquipmentSocket) == 0x04u,
              "CMD720 dispatcher must remain vptr-only");
static_assert(sizeof(Dispatcher_UseEmblemForEquipment) == 0x04u,
              "CMD719 dispatcher must remain vptr-only");
#endif

#endif  // OLDSRV_OLD_GAME_ECONOMY_EQUIPMENT_PACKET_DISPATCHER_ADD_EQUIPMENT_SOCKET_H_
