#include "old_game/progression/quest/gm_web_job/native_save_bridge.h"

#include "old_game/player/core/cuser.h"
#include "old_game/player/core/charac_expand_cdata.h"
#include "old_game/progression/quest/gm_web_job/native_load_publication.h"
#include "old_game/progression/quest/quest_state_runtime.h"

#include <cstring>

namespace gm_web_job {
namespace {
NativeSaveLiveGate* bridge = 0;
}


NativeSaveLiveGate::NativeSaveLiveGate(Owner& owner, NativeHooks& hooks)
    : owner_(owner), hooks_(hooks) {
}


bool NativeSaveLiveGate::Current(CUser* user, Identity& output) const {
  output = Identity();
  uint64_t uid = 0u;
  if (!user || Instance() != &owner_ || !owner_.Enabled() || !owner_.IsOwnerThread() ||
      !hooks_.ResolveAuthenticatedUid(user, uid) || !uid)
    return false;
  const uint64_t epoch = owner_.Epoch(user);
  return epoch && hooks_.Capture(user, uid, epoch, output);
}


bool NativeSaveLiveGate::RegisterNormalLoad(CUser* user, const Identity& expected) {
  Identity current;
  if (!Current(user, current) || !gm_reward_owner::SameSession(current, expected) ||
      !NativeLoadPublicationNormalReady(user, current))
    return false;
  UserQuest* quest = user->getCurCharacQuestR();
  if (!quest || !gm_legacy_save_ack::RegisterLiveOwner(
                    user, current, static_cast<CUserCharacInfo*>(user), &quest->clear_quest))
    return false;
  const int slots[] = {11, 14, 15};
  const uint32_t kinds[] = {gm_legacy_save_ack::kQuestShop,
                            gm_legacy_save_ack::kTitleBook,
                            gm_legacy_save_ack::kAchievement};
  for (unsigned i = 0; i < 3u; ++i) {
    charac_expand::CData* data =
        user->GetCharacExpandDataR(static_cast<ENUM_CHARAC_EXPAND_TYPE>(slots[i]));
    if (!data || !gm_legacy_save_ack::RegisterExpandedOwner(user, current, data, kinds[i])) {
      gm_legacy_save_ack::ResetLiveSidecar(user);
      return false;
    }
  }
  deferred_epochs_.erase(user);
  return gm_legacy_save_ack::ResumeAfterReload(user, current);
}


void NativeSaveLiveGate::Confirmed(CUser* user,
                                   uint32_t mask,
                                   const gm_legacy_save_ack::Ticket& ticket) {
  Identity current;
  if (!Current(user, current) ||
      !gm_reward_owner::SameSession(current, gm_reward_db::DecodeIdentity(ticket.ack.identity)) ||
      (mask & ~ticket.ack.kind_mask))
    return;
  user->ConfirmGmLegacySave(mask);
}


void NativeSaveLiveGate::Deferred(CUser* user, uint32_t mask, bool uncertain) {
  Identity current;
  if (!mask || (mask & ~gm_legacy_save_ack::kAllKinds) || !Current(user, current))
    return;
  std::map<CUser*, uint64_t>::const_iterator previous = deferred_epochs_.find(user);
  if (previous != deferred_epochs_.end() && previous->second == current.character_epoch)
    return;
  deferred_epochs_[user] = current.character_epoch;
  // Never resend a possibly committed additive statement. Normal character
  // selection is allowed by the frozen-packet whitelist and obtains a fresh
  // authoritative load before this actor may resume mutations.
  const char* text =
      uncertain
          ? "Character save could not be confirmed. Return to character selection and re-enter."
          : "Character save is deferred. Return to character selection and re-enter after recovery.";
  user->SendNotiPacketMessage(text, static_cast<ENUM_MESSAGE_TYPE>(0));
}


bool ConfigureNativeSaveBridge(NativeSaveLiveGate& value) {
  if (bridge)
    return false;
  bridge = &value;
  return true;
}


bool RegisterNativeLegacySaveOwner(CUser* user, const Identity& current) {
  return !gm_legacy_save_ack::Enabled() || (bridge && bridge->RegisterNormalLoad(user, current));
}


} // namespace gm_web_job


void CUser::ConfirmGmLegacySave(uint32_t mask) {
  using namespace gm_legacy_save_ack;
  if (mask & kCharInfo)
    disableSaveCharacInfo();
  if (mask & kCharStat)
    disableSaveCharacStat();
  if (mask & kCharEtc)
    disableSaveCharacEtc();
  if (mask & kCharManage)
    disableSaveCharacManageInfo();
  if (mask & kCubePremium)
    disableSavedPremiumCubeInfo();
  if (mask & kInventory)
    disableSaveInven();
  if (mask & kCargo)
    disableSaveCargo();
  if (mask & kSkills) {
    std::memset(skill_commands_, 0, sizeof(skill_commands_));
    disableSaveSkill();
  }
  if (mask & kCharacterQuest) {
    UserQuest* quest = getCurCharacQuestR();
    if (quest)
      quest->clear_quest.resetSaveFlags();
    disableSaveQuest();
  }
  const int slots[] = {11, 14, 15};
  const uint32_t kinds[] = {kQuestShop, kTitleBook, kAchievement};
  for (unsigned i = 0; i < 3u; ++i)
    if (mask & kinds[i]) {
      charac_expand::CData* data =
          GetCharacExpandDataR(static_cast<ENUM_CHARAC_EXPAND_TYPE>(slots[i]));
      if (data)
        data->ClearGmSaveFlag();
    }
  // trade_gold_total_billion is an absolute native value. Do not subtract a
  // ticket field from it or reset it merely because an old save ACK arrived.
}


