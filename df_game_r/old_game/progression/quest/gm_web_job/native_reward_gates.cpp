#include "old_game/progression/quest/gm_web_job/native_reward_gates.h"

#include "common/manager/data_manager.h"
#include "old_data/db/character/gm_web_job/legacy_writer_gate.h"
#include "old_game/economy/inventory/item.h"
#include "old_game/economy/mail/gm_native_mail.h"
#include "old_game/progression/quest/gm_reward_owner/exp_projector.h"
#include "old_game/progression/quest/gm_reward_owner/completion_projector.h"
#include "old_game/progression/quest/gm_web_job/native_guid_helper.h"
#include "old_game/progression/quest/gm_web_job/native_hooks.h"
#include "old_game/progression/quest/gm_web_job/native_load_publication.h"

#include <cstring>

namespace gm_web_job {
namespace {
using namespace gm_reward_owner;


bool ValidSchema(const std::string& schema) {
  if (schema.empty() || schema.size() > 64u || schema[0] < 'a' || schema[0] > 'z')
    return false;
  for (size_t i = 0; i < schema.size(); ++i)
    if (!((schema[i] >= 'a' && schema[i] <= 'z') || (schema[i] >= '0' && schema[i] <= '9') ||
          schema[i] == '_'))
      return false;
  return true;
}


bool ValidTopology(const std::map<int, std::string>& topology) {
  if (topology.empty() || topology.size() > 18u)
    return false;
  for (std::map<int, std::string>::const_iterator it = topology.begin(); it != topology.end(); ++it)
    if (it->first < 0 || it->first >= 18 || !ValidSchema(it->second))
      return false;
  return true;
}


bool NonzeroGuid(const Bytes& guid) {
  if (guid.size() != 10u)
    return false;
  for (size_t i = 0; i < guid.size(); ++i)
    if (guid[i])
      return true;
  return false;
}


bool LegalNativeRequest(const Identity& owner, const Bytes& bytes) {
  if (!ValidIdentity(owner) || bytes.size() != sizeof(SIG_MAILBOX_SEND_NEW_MAIL::Request))
    return false;
  SIG_MAILBOX_SEND_NEW_MAIL::Request request;
  std::memcpy(&request, &bytes[0], sizeof(request));
  if (!gm_native_mail::Canonical(request) ||
      request.receiver_charac_no != static_cast<int32_t>(owner.character_no) ||
      request.server_group != owner.server_group || request.avatar_flag || request.creature_flag)
    return false;
  if (!request.item_id)
    return request.gold > 0;
  CItem* prototype = G_CDataManager() ? G_CDataManager()->find_item(request.item_id) : 0;
  if (!prototype || static_cast<uint32_t>(prototype->get_index()) != request.item_id ||
      !prototype->vtable_ || !prototype->vtable_->is_avatar_item ||
      !prototype->vtable_->is_creature_item || prototype->vtable_->is_avatar_item(prototype) ||
      prototype->vtable_->is_creature_item(prototype) || prototype->isCerashopPackageItem())
    return false;
  if (prototype->is_stackable()) {
    const int maximum = static_cast<const CStackableItem*>(prototype)->getStackableLimit();
    return maximum > 0 && request.add_info > 0u &&
           request.add_info <= static_cast<uint32_t>(maximum);
  }
  const Bytes guid(request.item_guid, request.item_guid + sizeof(request.item_guid));
  return prototype->vtable_->get_item_type && prototype->vtable_->get_item_type(prototype) == 22 &&
         NonzeroGuid(guid);
}


} // namespace


NativeRewardGates::NativeRewardGates(const std::map<int, std::string>& topology)
    : verified_db2_schemas_(topology), topology_valid_(ValidTopology(topology)), hooks_(0),
      guid_(0) {
}


bool NativeRewardGates::Bind(NativeHooks& hooks,
                             const gm_web_job_guid::GuidReservationAuthority& guid) {
  // Startup-only immutable binding. No post-start capability toggle, fallback
  // authority or partially replaced pointer pair is permitted.
  if (!topology_valid_ || hooks_ || guid_)
    return false;
  hooks_ = &hooks;
  guid_ = &guid;
  return true;
}


bool NativeRewardGates::Authorize(const Identity& owner,
                                  const Digest& job,
                                  const Digest& plan,
                                  bool recovery) const {
  return topology_valid_ && hooks_ && guid_ &&
         verified_db2_schemas_.count(owner.server_group) == 1u &&
         hooks_->Authorize(owner, job, plan, recovery);
}


bool NativeRewardGates::PreflightNativeMail(const Identity& owner, const Bytes& request) const {
  return topology_valid_ && hooks_ && guid_ &&
         verified_db2_schemas_.count(owner.server_group) == 1u && gm_native_mail::Enabled() &&
         LegalNativeRequest(owner, request);
}


bool NativeRewardGates::AuthorizeGuid(const Identity& owner,
                                      const Digest& key,
                                      const Digest& rule,
                                      const Bytes& raw10) const {
  return topology_valid_ && hooks_ && guid_ && ValidIdentity(owner) &&
         verified_db2_schemas_.count(owner.server_group) == 1u && NonzeroGuid(raw10) &&
         guid_->AuthorizeCapturedGuid(owner, key, rule, raw10);
}


bool NativeRewardGates::DatabaseBound(const std::string& schema, int group) const {
  if (!topology_valid_ || !hooks_ || !guid_)
    return false;
  const std::map<int, std::string>::const_iterator it = verified_db2_schemas_.find(group);
  return it != verified_db2_schemas_.end() && it->second == schema;
}


bool NativeRewardGates::NativeMutationAndCacheGatesInstalled() const {
  return hooks_ && guid_ && gm_web_job_legacy::Enabled() && NativeLoadPublicationInstalled();
}


bool NativeRewardGates::CharacterRewardOwnersReady(const Intent& intent) const {
  if (intent.encoding_version == 3u)
    return NativeMutationAndCacheGatesInstalled() && ValidateCompletionOnlyIntent(intent);
  if (!NativeMutationAndCacheGatesInstalled() || !ValidateAccountQuestIntent(intent) ||
      (intent.required_effects & (kSkillAndGrowth | kCreature)))
    return false;
  if (!intent.mails.empty() && !gm_native_mail::Enabled())
    return false;
  for (size_t i = 0; i < intent.mails.size(); ++i)
    if (!LegalNativeRequest(intent.accepted_identity, intent.mails[i].request))
      return false;
  // Only consumers actually installed by the native runtime may be claimed.
  // Normal EXP/level-up tails remain rejected until their own consumers are
  // connected; an account manifest is not evidence for those side effects.
  for (size_t i = 0; i < intent.effects.size(); ++i) {
    const EffectIntent& effect = intent.effects[i];
    if (effect.kind == kAccountQuestManifest)
      continue;
    GmExpGageCompanion companion;
    if (effect.kind != kExpGageCredit || !ValidExpEffectOwner(intent, effect) ||
        !DecodeGageCompanion(effect, companion))
      return false;
  }
  return true;
}


} // namespace gm_web_job
