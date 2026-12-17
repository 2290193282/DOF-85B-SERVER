#ifndef OLDSRV_CN_RENTAL_RUNTIME_H_
#define OLDSRV_CN_RENTAL_RUNTIME_H_
#include <stdint.h>
#include "infra/network/dispatcher/packet_dispatcher_msg_base.h"
#include "infra/network/packet/PacketHeader.h"
class CUser;
class PacketBuf;
namespace cn_rental_db { struct Result; }
namespace cn_rental {
struct Catalog;
// Startup only: the global PVF lexer is not re-entered from packet/DB workers.
bool Initialize();
const Catalog* GetCatalog();
bool GetStarAmount(uint32_t item_id, uint32_t* amount);
bool IsRentalItem(int item_id);
bool ForbidsEquipmentEffect(int item_id);
bool HasRegisteredLease(CUser*, uint32_t item_id);
bool HasPendingUser(int user_idx);
void ClearLiveSidecar(CUser*);
void LoadState(CUser*);
void Tick();
int UseStar(CUser*, int source_slot, uint8_t item_space);
uint64_t NewClearRunKey();
void OnProperDungeonClear(CUser*, int dungeon_id, uint64_t clear_run_key);
void OnDatabaseResult(CUser*, const cn_rental_db::Result&);
class RentDispatcher : public IPacketDispatcher<MSG_BASE,ParamBase,static_cast<ch_state>(0)> {
public:
    virtual int dispatch_sig(CUser*,PacketBuf&);
    virtual int read(PacketBuf&,MSG_BASE&);
    virtual int process(CUser*,MSG_BASE&,ParamBase&);
};
class ChargeDispatcher : public IPacketDispatcher<MSG_BASE,ParamBase,static_cast<ch_state>(0)> {
public:
    virtual int dispatch_sig(CUser*,PacketBuf&);
    virtual int read(PacketBuf&,MSG_BASE&);
    virtual int process(CUser*,MSG_BASE&,ParamBase&);
};
}
#endif
