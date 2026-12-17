#ifndef OLDSRV_ACCOUNT_CARGO_EXTRA_SLOTS_H_
#define OLDSRV_ACCOUNT_CARGO_EXTRA_SLOTS_H_
class CAccountCargo;
struct Inven_Item;
namespace account_cargo_extra {
enum { kEmbeddedSlots=56, kTotalSlots=64 };
void Reset(const CAccountCargo* owner);
Inven_Item* Slot(const CAccountCargo* owner,Inven_Item* embedded,int slot);
const Inven_Item* SlotConst(const CAccountCargo* owner,const Inven_Item* embedded,int slot);
void Load(const CAccountCargo* owner,Inven_Item* embedded,const Inven_Item* source);
void Save(const CAccountCargo* owner,const Inven_Item* embedded,Inven_Item* destination);
}
#endif
