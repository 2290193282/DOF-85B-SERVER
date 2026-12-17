#include "old_game/progression/quest/gm_reward_owner/normal_level_effect.h"
#include "old_game/progression/quest/gm_reward_owner/normal_exp_effect.h"

#ifndef GM_NORMAL_LEVEL_EFFECT_TEST
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/gm_accounts_abi.h"
#include "common/manager/system_time.h"
#include "core/config/env/environment.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_game/activity/reward/event_manager_abi.h"
#include "old_game/activity/schedule/event_runtime.h"
#include "old_game/activity/schedule/event_value_types.h"
#include "old_game/activity/schedule/hero_mission_runtime.h"
#include "old_game/activity/schedule/levelup_support_3rd.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/core/premium_runtime.h"
#include "old_game/world/region/game_world.h"
#endif

#include <cstring>

namespace gm_normal_level_effect {
namespace {


bool ZeroExtra(const Companion& value) {
  return !value.observations[2] && !value.observations[3];
}


uint32_t EventFor(uint16_t kind) {
  switch (kind) {
  case kLevelAchievementEvent21:
    return 21u;
  case kLevelRewardEvent93:
    return 93u;
  case kLevelNewAccountEvent104:
    return 104u;
  case kLevelSupportEvent158:
    return 158u;
  case kLevelSupportEvent163:
    return 163u;
  default:
    return 0u;
  }
}


bool Condition(const Companion& value, const ExpEffectPayload& payload) {
  if (!value.level || value.level > 85u || value.level != payload.level ||
      value.kind != payload.kind || !ZeroExtra(value))
    return false;
  const uint32_t first = value.observations[0], second = value.observations[1];
  switch (value.policy) {
  case kExpiredCampaign:
    return value.kind == kLevelLegacyCampaignMail && first == 0x478e7050u && second < 18u &&
           (value.observed_native_second > first || second != 10u ||
            (value.level != 30u && value.level != 40u));
  case kExpiredPremiumCampaign:
    return value.kind == kLevelLegacyPremiumTitleMail && first == 0x46e1bbd0u && !second &&
           (value.observed_native_second > first || (value.level != 30u && value.level != 40u));
  case kNativeEmptyNpcGift:
    return value.kind == kLevelNpcGift && !first && !second;
  case kInactiveRepeatEvent:
    return EventFor(value.kind) && first == EventFor(value.kind) && !second;
  case kUnrelatedAchievementLevel:
    return value.kind == kLevelAchievementEvent21 && value.level != 18u && value.level != 48u &&
           !first && !second;
  case kFatigueBeforeCap:
    return value.kind == kLevelFatigueBattery && value.level != 85u && !first && !second;
  case kProjectedFatigueConsumption:
    return value.kind == kLevelFatigueBattery && value.level == 85u && first <= 32767u && !second;
  case kTwentyItemOtherLevel:
    return value.kind == kLevelTwentyItem4183 && value.level != 20u && !first && !second;
  case kTutorialAlreadyPermitted:
    return value.kind == kLevelTutorialSso && !second && (value.level <= 9u || first == 1u);
  case kDimensionBelowThreshold:
    return value.kind == kLevelDimensionPermissions && value.level <= 59u && !first && !second;
  case kGuildNonMilestone:
    return value.kind == kLevelGuildMessage && value.level % 10u && !first && !second;
  case kMonitorNotEligible:
    return value.kind == kLevelMonitorMaximum && !second && (value.level != 85u || first == 1u);
  case kDungeonNonMilestone:
    return value.kind == kLevelDungeonPermission && first <= 255u && value.level != first &&
           !second;
  case kNoPremiumGold:
    return value.kind == kLevelPremiumGold && !first && !second;
  case kInactiveChallenge:
    return value.kind == kLevelProcessReward && !first && !second;
  case kInactiveHeroMission:
    return value.kind == kLevelHeroMission && !first && !second;
  case kInactiveDynamicScript:
    return value.kind == kLevelDynamicScriptReward && first != 1u && second == 404u;
  case kSupportStateNotification:
    return value.kind == kLevelSupportThird && !first && !second;
  case kPremiumDerivedState:
    return value.kind == kLevelPremiumRecalculate && !first && !second;
  case kNoEquipmentLimitChange:
    return value.kind == kLevelFinalEquipmentLimit && first != payload.after_level && !second;
  case kNativeEmptyMaximumAction:
    return value.kind == kLevelFinalMaximumAction && !first && !second;
  default:
    return false;
  }
}


bool Owner(const Identity& current, const EffectIntent& effect, Companion& value) {
  ExpEffectPayload payload;
  return ValidIdentity(current) && DecodeCompanion(effect, value) &&
         DecodeExpEffect(effect, payload) &&
         payload.authenticated_uid == current.authenticated_uid &&
         payload.member_id == current.member_id && payload.character_no == current.character_no &&
         payload.server_group == current.server_group;
}


} // namespace


bool Bind(Intent& intent,
          EffectIntent& effect,
          uint32_t policy,
          uint64_t native_second,
          uint32_t first,
          uint32_t second) {
  ExpEffectPayload payload;
  if (!ValidExpEffectOwner(intent, effect) || !DecodeExpEffect(effect, payload))
    return false;
  Companion value;
  std::memset(&value, 0, sizeof(value));
  value.magic = 0x314c4e47u;
  value.version = 1u;
  value.kind = effect.kind;
  value.policy = policy;
  value.level = payload.level;
  value.observed_native_second = native_second;
  std::memcpy(value.pvf_hash, intent.pvf_hash.bytes, sizeof(value.pvf_hash));
  value.observations[0] = first;
  value.observations[1] = second;
  if (!Condition(value, payload))
    return false;
  Bytes bytes(sizeof(value));
  std::memcpy(&bytes[0], &value, sizeof(value));
  return BindEffectProjection(effect, bytes);
}


bool DecodeCompanion(const EffectIntent& effect, Companion& output) {
  Digest hash;
  ExpEffectPayload payload;
  if (!DecodeExpEffect(effect, payload) || effect.owner_projection.size() != sizeof(output) ||
      !Hash(effect.owner_projection, hash) || hash != effect.owner_projection_hash)
    return false;
  std::memcpy(&output, &effect.owner_projection[0], sizeof(output));
  return output.magic == 0x314c4e47u && output.version == 1u && Condition(output, payload);
}


bool Supports(const Intent& intent, const EffectIntent& effect) {
  Companion value;
  if (!Owner(intent.accepted_identity, effect, value) || !ValidExpEffectOwner(intent, effect) ||
      std::memcmp(value.pvf_hash, intent.pvf_hash.bytes, 32u))
    return false;
  bool contained = false;
  for (size_t i = 0u; i < intent.effects.size(); ++i) {
    const EffectIntent& candidate = intent.effects[i];
    if (candidate.kind == effect.kind && candidate.business_key == effect.business_key &&
        candidate.payload == effect.payload && candidate.payload_hash == effect.payload_hash &&
        candidate.owner_projection == effect.owner_projection &&
        candidate.owner_projection_hash == effect.owner_projection_hash)
      contained = true;
  }
  if (!contained)
    return false;
  if (value.policy == kProjectedFatigueConsumption) {
    for (size_t i = 0u; i < intent.domains.size(); ++i) {
      const DomainIntent& domain = intent.domains[i];
      if (domain.domain == kCharacterStat && ValidateExpDomain(domain) == kReady &&
          static_cast<int64_t>(domain.expected[25].number) == value.observations[0] &&
          domain.desired[25] == Cell::Signed(0))
        return true;
    }
    return false;
  }
  return true;
}


Result Capture(CUser* user, Intent& intent) {
#ifdef GM_NORMAL_LEVEL_EFFECT_TEST
  (void)user;
  (void)intent;
  return kUnsupported;
#else
  if (!user || !ValidIdentity(intent.accepted_identity) ||
      user->get_acc_id() != static_cast<int>(intent.accepted_identity.member_id) ||
      user->getCurCharacNo() != static_cast<int>(intent.accepted_identity.character_no) ||
      user->GetUID() != intent.accepted_identity.routing_user)
    return kIdentityMismatch;
  const uint64_t now = static_cast<uint32_t>(GlobalData::s_systemTime_.getCurSec());
  for (size_t i = 0u; i < intent.effects.size(); ++i) {
    EffectIntent& effect = intent.effects[i];
    if (effect.kind < 100u || effect.kind > 141u)
      continue;
    if (!effect.owner_projection.empty()) {
      if (!Supports(intent, effect))
        return kConflict;
      continue;
    }
    ExpEffectPayload payload;
    if (!DecodeExpEffect(effect, payload) || !ValidExpEffectOwner(intent, effect))
      return kInvalid;
    uint32_t policy = 0u, first = 0u, second = 0u;
    const uint32_t event_id = EventFor(effect.kind);
    if (effect.kind == kLevelLegacyCampaignMail) {
      first = 0x478e7050u;
      if (!G_CEnvironment())
        return kRetry;
      second = G_CEnvironment()->get_server_group();
      if (now > first || second != 10u || (payload.level != 30u && payload.level != 40u))
        policy = kExpiredCampaign;
    } else if (effect.kind == kLevelLegacyPremiumTitleMail) {
      first = 0x46e1bbd0u;
      if (now > first || (payload.level != 30u && payload.level != 40u))
        policy = kExpiredPremiumCampaign;
    } else if (effect.kind == kLevelNpcGift)
      policy = kNativeEmptyNpcGift;
    else if (effect.kind == kLevelAchievementEvent21 && payload.level != 18u &&
             payload.level != 48u)
      policy = kUnrelatedAchievementLevel;
    else if (event_id && GlobalData::s_event_manager) {
      CEventBase* event = GlobalData::s_event_manager->GetRepeatEvent(event_id);
      if (event && !event->IsEventing(0)) {
        policy = kInactiveRepeatEvent;
        first = event_id;
      }
    } else if (effect.kind == kLevelFatigueBattery) {
      if (payload.level != 85u)
        policy = kFatigueBeforeCap;
      else {
        for (size_t d = 0u; d < intent.domains.size(); ++d) {
          const DomainIntent& domain = intent.domains[d];
          if (domain.domain == kCharacterStat && ValidateExpDomain(domain) == kReady &&
              static_cast<int64_t>(domain.expected[25].number) >= 0 &&
              domain.expected[25].number <= 32767u && domain.desired[25] == Cell::Signed(0)) {
            policy = kProjectedFatigueConsumption;
            first = domain.expected[25].number;
          }
        }
      }
    } else if (effect.kind == kLevelTwentyItem4183 && payload.level != 20u)
      policy = kTwentyItemOtherLevel;
    else if (effect.kind == kLevelTutorialSso) {
      first = user->GetTutorialSkipable();
      if (payload.level <= 9u || first == 1u)
        policy = kTutorialAlreadyPermitted;
    } else if (effect.kind == kLevelDimensionPermissions && payload.level <= 59u)
      policy = kDimensionBelowThreshold;
    else if (effect.kind == kLevelGuildMessage && payload.level % 10u)
      policy = kGuildNonMilestone;
    else if (effect.kind == kLevelMonitorMaximum) {
      if (payload.level != 85u)
        policy = kMonitorNotEligible;
      else if (GlobalData::s_pGMAccounts_ &&
               GlobalData::s_pGMAccounts_->isGM(intent.accepted_identity.member_id)) {
        policy = kMonitorNotEligible;
        first = 1u;
      }
    } else if (effect.kind == kLevelDungeonPermission && G_GameWorld()) {
      first = G_GameWorld()->getDungeonMinimumRequiredLevel(0x2aff);
      if (first <= 255u && payload.level != first)
        policy = kDungeonNonMilestone;
    } else if (effect.kind == kLevelPremiumGold && user->GetPremiumInfo()) {
      if (!user->GetPremiumInfo()->GetGoldBonus(payload.level))
        policy = kNoPremiumGold;
    } else if (effect.kind == kLevelProcessReward) {
      CLevelRewardTableMgr* manager = CLevelRewardTableMgr::GetInstance();
      if (manager && !manager->IsOn())
        policy = kInactiveChallenge;
    } else if (effect.kind == kLevelHeroMission) {
      HeroMissionEvent* event = ARAD::Singleton<HeroMissionEvent>::Get();
      if (event && !event->IsEventing(0))
        policy = kInactiveHeroMission;
    } else if (effect.kind == kLevelDynamicScriptReward && G_CDataManager() &&
               G_CDataManager()->get_event_script_mng()) {
      first = G_CDataManager()->get_event_script_mng()->is_eventing(404);
      second = 404u;
      if (first != 1u)
        policy = kInactiveDynamicScript;
    } else if (effect.kind == kLevelSupportThird)
      policy = kSupportStateNotification;
    else if (effect.kind == kLevelPremiumRecalculate && user->GetPremiumInfo())
      policy = kPremiumDerivedState;
    else if (effect.kind == kLevelFinalEquipmentLimit) {
      first = user->GetCurCharacMaxEquipLevel();
      if (first != payload.after_level)
        policy = kNoEquipmentLimitChange;
    } else if (effect.kind == kLevelFinalMaximumAction)
      policy = kNativeEmptyMaximumAction;
    if (policy && !Bind(intent, effect, policy, now, first, second))
      return kInvalid;
  }
  return kReady;
#endif
}


Result PreflightLive(CUser* user, const Identity& current, const EffectIntent& effect) {
  Companion value;
  if (!user || !Owner(current, effect, value))
    return kIdentityMismatch;
#ifdef GM_NORMAL_LEVEL_EFFECT_TEST
  return kUnsupported;
#else
  if (user->get_acc_id() != static_cast<int>(current.member_id) ||
      user->getCurCharacNo() != static_cast<int>(current.character_no) ||
      user->GetUID() != current.routing_user)
    return kIdentityMismatch;
  if (value.policy == kPremiumDerivedState && !user->GetPremiumInfo())
    return kRetry;
  if (value.policy == kNoEquipmentLimitChange &&
      user->GetCurCharacMaxEquipLevel() != static_cast<int>(value.observations[0]))
    return kConflict;
  return kReady;
#endif
}


Result ApplyLive(CUser* user, const Identity& current, const EffectIntent& effect) {
  const Result ready = PreflightLive(user, current, effect);
  if (ready != kReady)
    return ready;
#ifdef GM_NORMAL_LEVEL_EFFECT_TEST
  return kUnsupported;
#else
  Companion value;
  if (!DecodeCompanion(effect, value))
    return kInvalid;
  if (value.policy == kPremiumDerivedState)
    user->GetPremiumInfo()->RecalcAdditionalInfo(user);
  else if (value.policy == kSupportStateNotification)
    levelup_support_3rd::OnLevelUp(user);
  else if (value.policy == kNoEquipmentLimitChange)
    user->CalcurateUserMaxLevel();
  return kReady;
#endif
}


Result Preflight(const Intent& intent, const EffectIntent& effect) {
  return Supports(intent, effect) ? gm_normal_exp_effect::PreflightLevelPolicy(intent, effect)
                                  : kUnsupported;
}


Result Confirmed(const Identity& current, const EffectIntent& effect) {
  Companion value;
  return Owner(current, effect, value) ? gm_normal_exp_effect::ConfirmedLevelPolicy(current, effect)
                                       : kUnsupported;
}


} // namespace gm_normal_level_effect
