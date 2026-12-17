#include "common/manager/global_tools.h"
#include "common/manager/user.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/core/dungeon_stamina_recovery.h"
#include "old_game/player/session/client_basic_notification_protocol.h"
#include "old_game/economy/mall/cn_devil_contract_effects.h"
#include "common/manager/global_data.h"
#include "common/manager/system_time.h"
#include "infra/network/packet/packet_guard.h"


namespace dungeon_stamina_recovery {


bool HasActivePotion(CUser* user) {
    if (!user || !user->getCurCharacR()) return false;
    const CSystemTime* const clock = GlobalData::system_time();
    if (!clock || clock->getCurSec() <= 0) return false;
    const unsigned int now = static_cast<unsigned int>(clock->getCurSec());
    const std::vector<ContinuousItemInfo>* const effects =
        user->GetCurCharacEffectItemListR();
    if (!effects) return false;
    for (std::vector<ContinuousItemInfo>::const_iterator it = effects->begin();
         it != effects->end(); ++it) {
        if (it->item_index == kRecoveryPotionItem && it->expire_tick > 0 &&
            static_cast<unsigned int>(it->expire_tick) <= 0x77359400u &&
            static_cast<unsigned int>(it->expire_tick) > now) return true;
    }
    return false;
}


bool RecoverFromPotion(CUser* user) {
    if (!HasActivePotion(user) || user->IsCurCharacGhost()) return false;
    if (user->getCurCharacStamina() >= 100) return true;
    PacketGuard notification;
    const bool prepared = notification.get() &&
        client_basic_notification_protocol::BuildStaminaNotification(
            *notification.get(), 100u);
    user->setCurCharacStamina(100u);
    if (prepared) (void)user->Send(notification);
    return true;
}


}  // namespace dungeon_stamina_recovery


// IDA_EA: 0x86786BE
// IDA_NAME: _ZN5CUser14giveup_panaltyEv
// DEMANGLED: CUser::giveup_panalty(void)
void CUser::giveup_panalty() {
    if (dungeon_stamina_recovery::HasActivePotion(this)) {
        (void)dungeon_stamina_recovery::RecoverFromPotion(this);
        return;
    }
    if (!IsLightServer() && !game_master_mode_ &&
        !isAffectedPremium(static_cast<ENUM_PREMIUM_TYPE>(12)) &&
        get_charac_level() > 17 &&
        !isAffectedPremium(static_cast<ENUM_PREMIUM_TYPE>(12)) &&
        getMoveSpace() != 1) {
        if (cn_devil_contract_effects::TryAutomaticStaminaRecovery(this)) return;
    }
    ApplyDeferredGiveupPenalty();
}


void CUser::ApplyDeferredGiveupPenalty() {
    if (!getCurCharacR()) return;
    if (dungeon_stamina_recovery::HasActivePotion(this)) {
        (void)dungeon_stamina_recovery::RecoverFromPotion(this);
        return;
    }
    if (!IsLightServer() && !game_master_mode_ &&
        !isAffectedPremium(static_cast<ENUM_PREMIUM_TYPE>(12)) &&
        get_charac_level() > 17 && getMoveSpace() != 1) {
        PacketGuard packet;
        packet.put_header(0, ENUM_NOTIPACKET_FAIL_CLEAR_DUNGEON);
        setCurCharacStamina(10u);
        packet.put_byte(10u);
        packet.finalize(true);
        (void)Send(packet);
    }
}
