#include "old_game/progression/quest/gm_reward_owner/achievement_mail_consumer.h"
#include "old_data/db/character/gm_reward_owner/achievement_consumer.h"
#include "common/manager/data_manager.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/inventory/item.h"
#include "old_game/economy/mail/gm_native_mail.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"

#include <cstring>

namespace gm_reward_owner {

AchievementMailAuthority::~AchievementMailAuthority() {}


bool PreflightNativeAchievementMail(const Identity& id, const EffectIntent& effect) {
    SIG_MAILBOX_SEND_NEW_MAIL_TRACKED tracked;
    if (!gm_achievement_db::BuildMail(id, effect, tracked) ||
        !gm_native_mail::Context(tracked.context, tracked.mail.request)) return false;
    const SIG_MAILBOX_SEND_NEW_MAIL::Request& request = tracked.mail.request;
    CItem* prototype = G_CDataManager() ? G_CDataManager()->find_item(request.item_id) : 0;
    if (!prototype || static_cast<uint32_t>(prototype->get_index()) != request.item_id || !prototype->vtable_ ||
        !prototype->vtable_->is_avatar_item || !prototype->vtable_->is_creature_item ||
        prototype->vtable_->is_avatar_item(prototype) || prototype->vtable_->is_creature_item(prototype) ||
        prototype->isCerashopPackageItem()) return false;
    if (prototype->is_stackable()) {
        const int maximum = static_cast<const CStackableItem*>(prototype)->getStackableLimit();
        return maximum > 0 && request.add_info > 0u && request.add_info <= static_cast<uint32_t>(maximum);
    }
    return prototype->vtable_->get_item_type && prototype->vtable_->get_item_type(prototype) == 22 && request.add_info > 0u;
}


int SubmitAchievementMail(CUser* user, const Identity& current, const Intent& intent, const Digest& hash,
                           uint32_t ordinal, const AchievementMailAuthority& authority) {
    if (!gm_native_mail::Enabled() || !user || !ValidIdentity(current) || !SameOwner(current, intent.accepted_identity) ||
        user->GetUID() != current.routing_user || static_cast<uint32_t>(user->get_acc_id()) != current.member_id ||
        static_cast<uint32_t>(user->getCurCharacNo()) != current.character_no || user->GetServerGroup() != current.server_group ||
        user->GetIncreID() != current.session_increment || user->get_unique_id() != current.character_unique ||
        !ValidateAchievementIntent(intent) || !ordinal || ordinal >= intent.effects.size()) return -1;
    Bytes bytes; Digest actual;
    if (!Encode(intent, bytes) || !Hash(bytes, actual) || actual != hash ||
        !PreflightNativeAchievementMail(intent.accepted_identity, intent.effects[ordinal]) ||
        !authority.Authorize(user, current, intent, hash, ordinal)) return -1;
    SIG_MAILBOX_SEND_NEW_MAIL_TRACKED tracked;
    if (!gm_achievement_db::BuildMail(intent.accepted_identity, intent.effects[ordinal], tracked)) return -1;
    StreamPool* pool = GlobalData::stream_pool(); MsgQueueMgr* queues = GlobalData::msgq_mgr();
    if (!pool || !queues) return -1;
    Stream* stream = pool->Acquire(__FILE__, __LINE__); if (!stream) return -1;
    CStreamGuard guard(stream, true); guard << 128; guard << -1;
    void* target = guard.GetInBufferUntyped(sizeof(tracked)); if (!target) return -1;
    // Exact sealed mail; no make_item, GUID generation, option reset, count
    // recomputation, truncation or current-PVF reward substitution here.
    std::memcpy(target, &tracked, sizeof(tracked));
    return queues->put(MsgQueueMgr::DB_Q, guard) == 1 ? 0 : -1;
}

}  // namespace gm_reward_owner
