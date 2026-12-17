#include "old_game/world/region/village_object_scale_dispatchers.h"

#include <map>
#include <pthread.h>

#include "common/manager/global_data.h"
#include "common/manager/system_time.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"
#include "old_data/PVF/stackable/scale_effect_stackable_registry.h"
#include "old_game/player/core/cuser.h"
#include "old_game/world/region/village_object_scale_protocol.h"

namespace {

enum {
    kMalformedRequestError = 1,
    kScaleContinuationLifetimeSeconds = 10,
};

struct PendingScaleEffect {
    uint32_t item_id;
    int32_t scale_percent;
    int32_t expires_at;
};

typedef std::map<int, PendingScaleEffect> PendingScaleEffectMap;

PendingScaleEffectMap& PendingScaleEffects() {
    static PendingScaleEffectMap effects;
    return effects;
}

pthread_mutex_t& PendingScaleEffectsMutex() {
    static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
    return mutex;
}

class PendingScaleEffectsLock {
public:
    PendingScaleEffectsLock() {
        pthread_mutex_lock(&PendingScaleEffectsMutex());
    }
    ~PendingScaleEffectsLock() {
        pthread_mutex_unlock(&PendingScaleEffectsMutex());
    }
};

bool IsReadyVillageCharacter(CUser* user) {
    // Village-only item commands are legal only in the exact ready state.
    // States above 3 include other session/gameplay phases and must not be
    // treated as a broader form of readiness.
    return user && user->get_state() == 3 && user->getCurCharacR();
}

void SendSuccess(CUser* user, int command) {
    PacketGuard response;
    if (village_object_scale::BuildCommandSuccess(*response.get(), command)) {
        user->Send(response);
    }
}

}  // namespace

namespace village_object_scale {

bool CanArmScaleEffect(uint32_t item_id) {
    scale_effect_pvf::ScaleEffectStackableRule rule;
    return scale_effect_pvf::FindScaleEffectStackable(item_id, rule);
}

bool ArmScaleEffect(CUser* user, uint32_t item_id) {
    scale_effect_pvf::ScaleEffectStackableRule rule;
    if (!user || !scale_effect_pvf::FindScaleEffectStackable(item_id, rule)) {
        return false;
    }
    const int32_t now = GlobalData::s_systemTime_.getCurSec();
    PendingScaleEffectsLock lock;
    PendingScaleEffectMap::iterator existing =
        PendingScaleEffects().find(user->GetUID());
    if (existing != PendingScaleEffects().end()) {
        if (now <= existing->second.expires_at) return false;
        PendingScaleEffects().erase(existing);
    }
    PendingScaleEffect pending;
    pending.item_id = item_id;
    pending.scale_percent = rule.scale_percent;
    pending.expires_at = now + kScaleContinuationLifetimeSeconds;
    PendingScaleEffects().insert(std::make_pair(user->GetUID(), pending));
    return true;
}

bool ConsumeScaleEffect(CUser* user, int32_t scale_percent) {
    if (!user) return false;
    PendingScaleEffectsLock lock;
    PendingScaleEffectMap::iterator found =
        PendingScaleEffects().find(user->GetUID());
    if (found == PendingScaleEffects().end()) return false;
    const int32_t now = GlobalData::s_systemTime_.getCurSec();
    const bool valid = now <= found->second.expires_at &&
                       scale_percent == found->second.scale_percent;
    PendingScaleEffects().erase(found);
    return valid;
}

void ClearScaleEffect(CUser* user) {
    if (!user) return;
    PendingScaleEffectsLock lock;
    PendingScaleEffects().erase(user->GetUID());
}

}  // namespace village_object_scale

Dispatcher_UseObjectScaleEffectInVillage::
    Dispatcher_UseObjectScaleEffectInVillage() {}

Dispatcher_UseObjectScaleEffectInVillage::
    ~Dispatcher_UseObjectScaleEffectInVillage() {}

int Dispatcher_UseObjectScaleEffectInVillage::dispatch_sig(
    CUser* user,
    PacketBuf& packet) {
    village_object_scale::UseRequest request = {0};
    if (!village_object_scale::ReadUseRequest(packet, &request)) {
        if (user) {
            user->SendCmdErrorPacket(
                ENUM_CMDPACKET_USE_OBJECT_SCALE_EFFECT_IN_VILLAGE,
                kMalformedRequestError);
        }
        return 0;
    }
    if (!IsReadyVillageCharacter(user)) {
        return 0;
    }

    if (!village_object_scale::ConsumeScaleEffect(
            user, request.scale_percent)) {
        user->SendCmdErrorPacket(
            ENUM_CMDPACKET_USE_OBJECT_SCALE_EFFECT_IN_VILLAGE, 17);
        return 0;
    }

    // The target applies scale_percent * 0.01 and its PVF duration locally
    // before sending CMD606.  No matching target notification, persistence,
    // or server broadcast has been proven, so the authoritative server action
    // is intentionally limited to validating and acknowledging the command.
    (void)request.scale_percent;
    SendSuccess(user, ENUM_CMDPACKET_USE_OBJECT_SCALE_EFFECT_IN_VILLAGE);
    return 0;
}

int Dispatcher_UseObjectScaleEffectInVillage::read(PacketBuf& packet,
                                                    MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

int Dispatcher_UseObjectScaleEffectInVillage::process(CUser* user,
                                                       MSG_BASE& message,
                                                       ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}

Dispatcher_CancelObjectScaleEffectInVillage::
    Dispatcher_CancelObjectScaleEffectInVillage() {}

Dispatcher_CancelObjectScaleEffectInVillage::
    ~Dispatcher_CancelObjectScaleEffectInVillage() {}

int Dispatcher_CancelObjectScaleEffectInVillage::dispatch_sig(
    CUser* user,
    PacketBuf& packet) {
    if (!village_object_scale::ReadCancelRequest(packet)) {
        if (user) {
            user->SendCmdErrorPacket(
                ENUM_CMDPACKET_CANCLE_OBJECT_SCALE_EFFECT_IN_VILLAGE,
                kMalformedRequestError);
        }
        return 0;
    }
    if (!IsReadyVillageCharacter(user)) {
        return 0;
    }

    village_object_scale::ClearScaleEffect(user);

    SendSuccess(user, ENUM_CMDPACKET_CANCLE_OBJECT_SCALE_EFFECT_IN_VILLAGE);
    return 0;
}

int Dispatcher_CancelObjectScaleEffectInVillage::read(PacketBuf& packet,
                                                       MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

int Dispatcher_CancelObjectScaleEffectInVillage::process(CUser* user,
                                                          MSG_BASE& message,
                                                          ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}
