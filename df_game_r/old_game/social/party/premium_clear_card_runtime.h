#ifndef OLDSRV_PREMIUM_CLEAR_CARD_RUNTIME_H_
#define OLDSRV_PREMIUM_CLEAR_CARD_RUNTIME_H_

class CParty;
class CUser;
struct Inven_Item;
namespace premium_clear_card {
// A separate CN black-diamond row; do not alias the native PC-room pair.
bool Eligible(const CUser* user);
void Reset(const CParty* party);
Inven_Item* Prepare(const CParty* party, CUser* user, int seat);
Inven_Item* Find(const CParty* party, CUser* user, int seat);
bool Take(const CParty* party, CUser* user, int seat,
          Inven_Item* destination_pair);
}
#endif
