#ifndef CN12_GM_NORMAL_LEVEL_EFFECT_H_
#define CN12_GM_NORMAL_LEVEL_EFFECT_H_

#include "old_game/progression/quest/gm_reward_owner/exp_projector.h"

class CUser;

namespace gm_normal_level_effect {
using namespace gm_reward_owner;

enum Policy {
  kExpiredCampaign = 1,
  kExpiredPremiumCampaign = 2,
  kNativeEmptyNpcGift = 3,
  kInactiveRepeatEvent = 4,
  kUnrelatedAchievementLevel = 5,
  kFatigueBeforeCap = 6,
  kProjectedFatigueConsumption = 7,
  kTwentyItemOtherLevel = 8,
  kTutorialAlreadyPermitted = 9,
  kDimensionBelowThreshold = 10,
  kGuildNonMilestone = 11,
  kMonitorNotEligible = 12,
  kDungeonNonMilestone = 13,
  kNoPremiumGold = 14,
  kInactiveChallenge = 15,
  kInactiveHeroMission = 16,
  kInactiveDynamicScript = 17,
  kSupportStateNotification = 18,
  kPremiumDerivedState = 19,
  kNoEquipmentLimitChange = 20,
  kNativeEmptyMaximumAction = 21,
};

#pragma pack(push, 1)

struct Companion {
  uint32_t magic;
  uint16_t version;
  uint16_t kind;
  uint32_t policy;
  uint32_t level;
  uint64_t observed_native_second;
  uint8_t pvf_hash[32];
  uint32_t observations[4];
};

#pragma pack(pop)
static_assert(sizeof(Companion) == 72u, "normal level policy ABI changed");

// Captures only implemented native conditions. Owed unsupported branches
// remain unbound. The runtime must require Supports for EVERY effect before
// accepting any step, so partial source evidence cannot enable level rewards.
Result Capture(CUser*, Intent&);
bool Bind(Intent&,
          EffectIntent&,
          uint32_t policy,
          uint64_t native_second,
          uint32_t observation0 = 0u,
          uint32_t observation1 = 0u);
bool DecodeCompanion(const EffectIntent&, Companion&);
bool Supports(const Intent&, const EffectIntent&);
Result PreflightLive(CUser*, const Identity&, const EffectIntent&);
Result ApplyLive(CUser*, const Identity&, const EffectIntent&);
Result Preflight(const Intent&, const EffectIntent&);
Result Confirmed(const Identity&, const EffectIntent&);

} // namespace gm_normal_level_effect
#endif
