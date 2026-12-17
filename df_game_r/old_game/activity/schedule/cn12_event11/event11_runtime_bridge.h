#ifndef CN12_EVENT11_RUNTIME_BRIDGE_H
#define CN12_EVENT11_RUNTIME_BRIDGE_H
#include <stdint.h>
#include <vector>
#include "infra/network/dispatcher/packet_dispatcher_msg_base.h"
class CUser;class PacketBuf;
namespace cn12_event11_bridge {
void Initialize();
void OnLogin(CUser*);void OnCharacterReady(CUser*);void OnDisconnect(CUser*);
void Tick();bool HasPending(int user_idx);
void ProperClear(CUser*,int dungeon,uint64_t run);
void LevelChanged(CUser*);
void ReadyIds(CUser*,std::vector<int>&);
class Dispatcher:public IPacketDispatcher<MSG_BASE,ParamBase,static_cast<ch_state>(0)> {
 unsigned command_;
public:
 explicit Dispatcher(unsigned command):command_(command){}
 int dispatch_sig(CUser*,PacketBuf&);
 int read(PacketBuf&,MSG_BASE&){return 0;}
 int process(CUser*,MSG_BASE&,ParamBase&){return 0;}
};
}
#endif
