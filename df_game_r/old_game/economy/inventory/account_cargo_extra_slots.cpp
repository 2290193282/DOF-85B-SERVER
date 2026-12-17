#include "old_game/economy/inventory/account_cargo_extra_slots.h"
#include "old_game/economy/inventory/inventory.h"
#include "infra/concurrent/thread/mutex.h"
#include <map>
#include <string.h>
namespace {
struct Tail { Inven_Item items[8]; Tail(){memset(items,0,sizeof(items));} };
Mutex g_mutex;
std::map<const CAccountCargo*,Tail> g_tails;
}
namespace account_cargo_extra {
void Reset(const CAccountCargo* owner){MutexGuard lock(&g_mutex);memset(g_tails[owner].items,0,sizeof(g_tails[owner].items));}
Inven_Item* Slot(const CAccountCargo* owner,Inven_Item* embedded,int slot){if(slot<0||slot>=kTotalSlots)return 0;if(slot<kEmbeddedSlots)return embedded+slot;MutexGuard lock(&g_mutex);return &g_tails[owner].items[slot-kEmbeddedSlots];}
const Inven_Item* SlotConst(const CAccountCargo* owner,const Inven_Item* embedded,int slot){return Slot(owner,const_cast<Inven_Item*>(embedded),slot);}
void Load(const CAccountCargo* owner,Inven_Item* embedded,const Inven_Item* source){memcpy(embedded,source,sizeof(Inven_Item)*kEmbeddedSlots);MutexGuard lock(&g_mutex);memcpy(g_tails[owner].items,source+kEmbeddedSlots,sizeof(g_tails[owner].items));}
void Save(const CAccountCargo* owner,const Inven_Item* embedded,Inven_Item* destination){memcpy(destination,embedded,sizeof(Inven_Item)*kEmbeddedSlots);MutexGuard lock(&g_mutex);memcpy(destination+kEmbeddedSlots,g_tails[owner].items,sizeof(g_tails[owner].items));}
}
