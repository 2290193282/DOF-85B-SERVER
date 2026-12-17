#ifndef CN12_EVENT364_EXP_POLICY_H
#define CN12_EVENT364_EXP_POLICY_H
#include <stdint.h>
#include <stddef.h>

// Official 2015 female-gunner event: 1/2/3..4 female gunners = +20/50/100%.
// https://dnf.qq.com/cp/a20150325nqsecjx/index.htm
// Separate from legacy event162: that event also changes reward cards.
namespace cn12_event364 {
struct Seat {
    uint32_t character;
    unsigned job;
    bool present;
};
enum ExpKind { kMonster, kDungeonClear, kQuest, kOther };
unsigned BonusPercent(const Seat* seats,size_t count,uint32_t receiver,
                      bool scheduled,ExpKind kind);
uint32_t AdditiveBonus(uint32_t base,unsigned percent);
}
#endif
