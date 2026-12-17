#ifndef OLDSRV_CARRY_GOLD_EXPANSION_POLICY_H_
#define OLDSRV_CARRY_GOLD_EXPANSION_POLICY_H_

#include <stdint.h>

namespace carry_gold {
enum {
  kMinimumLevel = 60,
  kMaximumStage = 4,
  kUpgradeFee = 5000000,
  kBaseLimit = 400000000,
  kStageLimitStep = 100000000
};


inline uint32_t LimitForStage(uint8_t stage) {
  return stage <= kMaximumStage ? kBaseLimit + stage * kStageLimitStep : 0u;
}


inline bool PlanPurchase(uint8_t before_stage,
                         uint8_t requested_stage,
                         uint32_t before_money,
                         uint32_t* after_money) {
  if (!after_money || before_stage >= kMaximumStage || requested_stage != before_stage + 1u ||
      before_money < kUpgradeFee || before_money > 0x7fffffffu)
    return false;
  *after_money = before_money - kUpgradeFee;
  return true;
}


} // namespace carry_gold
#endif
