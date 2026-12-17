#ifndef OLDSRV_OLD_GAME_WORLD_REGION_VILLAGE_OBJECT_SCALE_DISPATCHERS_H_
#define OLDSRV_OLD_GAME_WORLD_REGION_VILLAGE_OBJECT_SCALE_DISPATCHERS_H_

#include <stdint.h>

#include "infra/network/dispatcher/packet_dispatcher_msg_base.h"

namespace village_object_scale {

bool CanArmScaleEffect(uint32_t item_id);
bool ArmScaleEffect(CUser* user, uint32_t item_id);
bool ConsumeScaleEffect(CUser* user, int32_t scale_percent);
void ClearScaleEffect(CUser* user);

}  // namespace village_object_scale

class Dispatcher_UseObjectScaleEffectInVillage
    : public IPacketDispatcher<MSG_BASE, ParamBase, static_cast<ch_state>(0)> {
public:
    Dispatcher_UseObjectScaleEffectInVillage();
    virtual ~Dispatcher_UseObjectScaleEffectInVillage();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

class Dispatcher_CancelObjectScaleEffectInVillage
    : public IPacketDispatcher<MSG_BASE, ParamBase, static_cast<ch_state>(0)> {
public:
    Dispatcher_CancelObjectScaleEffectInVillage();
    virtual ~Dispatcher_CancelObjectScaleEffectInVillage();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

#if defined(__i386__)
static_assert(sizeof(Dispatcher_UseObjectScaleEffectInVillage) == 0x04u,
              "CMD606 dispatcher must remain vptr-only");
static_assert(sizeof(Dispatcher_CancelObjectScaleEffectInVillage) == 0x04u,
              "CMD607 dispatcher must remain vptr-only");
#endif

#endif  // OLDSRV_OLD_GAME_WORLD_REGION_VILLAGE_OBJECT_SCALE_DISPATCHERS_H_
