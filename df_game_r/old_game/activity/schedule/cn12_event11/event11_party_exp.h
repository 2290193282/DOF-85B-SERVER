#ifndef CN12_EVENT11_PARTY_EXP_H
#define CN12_EVENT11_PARTY_EXP_H
#include <stdint.h>
class CParty;
class CUser;
namespace cn12_event364 {
// No database I/O here. The startup snapshot is the sole schedule authority.
unsigned PartyBonusPercent(CParty* party,CUser* receiver);
uint32_t MonsterBonus(CParty* party,CUser* receiver,uint32_t base_exp);
float ClearBonusRate(CParty* party,CUser* receiver);
}
#endif
