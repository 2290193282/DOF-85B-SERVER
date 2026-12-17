#ifndef CN12_EVENT11_MAHJONG_RUNTIME_H
#define CN12_EVENT11_MAHJONG_RUNTIME_H
#include "db_event11_mahjong.h"
#include "infra/network/dispatcher/packet_dispatcher_msg_base.h"
#include "infra/network/packet/PacketHeader.h"
class PacketBuf;
namespace event11_mahjong_runtime {
bool Initialize(); // Startup-only PVF lexer read; immutable once initialized.
bool IsReadyForUser(CUser*);
bool HasPendingUser(int user_idx);
void OnCharacterReady(CUser*);
void OnProperDungeonClear(CUser*,uint64_t run_id,bool eligible);
void OnWindowClosed(CUser*);
void OnDisconnect(CUser*);
void Tick();
int OnRequest(CUser*,uint16_t command,PacketBuf&);
class Dispatcher:public IPacketDispatcher<MSG_BASE,ParamBase,static_cast<ch_state>(0)> {
public:
    explicit Dispatcher(uint16_t command):command_(command){}
    virtual int dispatch_sig(CUser*u,PacketBuf&p){return OnRequest(u,command_,p);}
    virtual int read(PacketBuf&,MSG_BASE&){return 0;}
    virtual int process(CUser*,MSG_BASE&,ParamBase&){return 0;}
private:uint16_t command_;
};
}
#endif
