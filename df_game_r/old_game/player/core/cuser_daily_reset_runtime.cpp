#include "old_game/player/core/cuser.h"
#include "common/config.h"
#include "common/manager/global_data.h"
#include "common/manager/system_time.h"

#include "old_game/player/core/action_point_packet_dispatchers.h"
#include "old_game/economy/inventory/inventory_public_abi.h"
#include "old_game/economy/trade/item_trade_notification_protocol.h"
#include "old_game/player/session/client_basic_notification_protocol.h"
#include "old_game/player/core/town_stamina_recovery.h"
#include "old_game/world/region/game_world.h"
#include "old_data/db/auth_security/db_passpad_update_cancel_cnt.h"
#include "old_data/db/auth_security/db_security_card_update_cancel_cnt.h"
#include "old_data/db/legacy_dispatch/db_action_point_update.h"
#include "infra/network/packet/packet_guard.h"

#include <stdint.h>
#include <utility>
#include <vector>

// IDA_EA: 0x8657450
// IDA_NAME: _ZN5CUser14resetDailyDataEv
// DEMANGLED: CUser::resetDailyData(void)
void CUser::resetDailyData() {
    static_cast<CDungeonGainedGold*>(getDungeonGainedGold())->reset();

    WongWork::CSecurityCard* const security_card = getSecurityCard();
    if (security_card->getCancelCnt()) {
        security_card->resetCancelCnt();
        DB_SecurityCardUpdateCancelCnt::makeRequest(
            static_cast<uint32_t>(get_acc_id()), 0u);
    }

    Sanicova::CPad* const pad = getPad();
    if (pad->getCancelCnt() > 0) {
        pad->setCancelCnt(0);
        DB_PassPadUpdateCancelCnt::makeRequest(
            static_cast<uint32_t>(get_acc_id()), 0u, getWebAddress());
    }

    resetNPCRelationShipDailyData();
    sendNPCRelationShipFavor();

    const APSystem::_SIG_LOAD_ACTION_POINT* const action_point =
        action_point_manager_.GetActionPoint();
    APSystem::DB_UpdateActionPoint::makeRequest(
        GetUID(), *action_point, true);
    APSystem::CUserProc::SetTodayActionAndCheckMedalReward(this);
}

// IDA_EA: 0x865784E
// IDA_NAME: _ZN5CUser15recover_staminaEv
// DEMANGLED: CUser::recover_stamina(void)
int CUser::recover_stamina() {
    // States 3/4 are town/its fishing area. The old negative filter also
    // admitted PvP, towers and other instances once a caller was installed.
    if ((get_state() != 3 && get_state() != 4) || !getCurCharacR() ||
        getMoveSpace() == 1 || IsCurCharacGhost()) {
        return 0;
    }

    const int before = getCurCharacStamina();
    if (before < 100) {
        const int recovered = before <= 90 ? before + 10 : 100;
        PacketGuard packet;
        if (!packet.get() || !client_basic_notification_protocol::BuildStaminaNotification(
                *packet.get(), static_cast<uint8_t>(recovered))) return before;
        setCurCharacStamina(static_cast<uint8_t>(recovered));
        Send(packet);
    }

    return getCurCharacStamina();
}

namespace town_stamina_recovery {
namespace {
int64_t last_tick_second = 0;

struct RecoverCurrentTownUser {
    void operator()(CUser* user) const {
        if (user) (void)user->recover_stamina();
    }
};
}  // namespace

void OnMinuteTick() {
    GameWorld* const world = G_GameWorld();
    CSystemTime* const clock = GlobalData::system_time();
    if (!world || !clock) return;
    const int64_t now = clock->getCurSec();
    if (now <= 0) return;
    // Duplicate/replayed timer events must not accelerate recovery. A clock
    // rollback rebases the cadence; delayed ticks never award a burst of
    // missed minutes (some of that interval may have been spent in a dungeon).
    if (last_tick_second && now < last_tick_second) {
        last_tick_second = now;
        return;
    }
    if (last_tick_second && now - last_tick_second < 60) return;
    last_tick_second = now;
    world->ProcessAllUsers(RecoverCurrentTownUser());
}
}  // namespace town_stamina_recovery

// IDA_EA: 0x867E092
// IDA_NAME: _ZN5CUser19processDelDailyItemEv
// DEMANGLED: CUser::processDelDailyItem(void)
void CUser::processDelDailyItem() {
    std::vector<std::pair<int, int> > changed_slots;
    deleteDailyStackableItem(changed_slots,
                             oldsrv::config::kMainInventoryQuickSlotFirst,
                             oldsrv::config::kMainInventoryQuickSlotLast);
    deleteDailyStackableItem(changed_slots,
                             oldsrv::config::kMainInventoryConsumableSlotFirst,
                             oldsrv::config::kMainInventoryConsumableSlotLast);
    if (changed_slots.empty()) {
        return;
    }

    PacketGuard packets[29];
    int packet_indices[29] = {};
    int packet_counts[29] = {};
    for (int item_space = 0; item_space <= 28; ++item_space) {
        PacketGuard& packet = packets[item_space];
        packet.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                          ENUM_NOTIPACKET_UPDATE_ITEM_LIST);
        packet.put_byte(item_space);
        packet_indices[item_space] = packet.get_index();
        packet.put_short(0);
    }

    for (std::vector<std::pair<int, int> >::const_iterator it =
             changed_slots.begin();
         it != changed_slots.end();
         ++it) {
        const int item_space = it->first;
        const int slot = it->second;
        PacketGuard& packet = packets[item_space];

        if (item_space == 2) {
            if (getCurCharacCargoR()->MakeItemPacket(&packet, slot)) {
                ++packet_counts[item_space];
            }
        } else if (item_space == 12) {
            if (IsExistAccountCargo()) {
                if (GetAccountCargo()->MakeItemPacket(&packet, slot)) {
                    ++packet_counts[item_space];
                }
            }
        } else {
            int inventory_type = 1;
            switch (item_space) {
                case 3:
                    inventory_type = 0;
                    break;
                case 7:
                    inventory_type = 3;
                    break;
                case 1:
                    inventory_type = 2;
                    break;
            }

            const Inven_Item item = getCurCharacInvenR()->GetInvenSlot(
                inventory_type, slot);
            if (!item.item_id_) {
                if (!item_trade_notification::
                        AppendProjectedEmptyItemNotificationRecord(
                            *packet.get(),
                            static_cast<uint16_t>(slot),
                            -1,
                            0,
                            g_emptySlot)) {
                    continue;
                }
            }
            ++packet_counts[item_space];
        }
    }

    for (int item_space = 0; item_space <= 28; ++item_space) {
        if (packet_counts[item_space]) {
            PacketGuard& packet = packets[item_space];
            packet.put_short(packet_indices[item_space],
                             packet_counts[item_space]);
            if (packet.finalize(true) != 0 && packet.is_finallized() &&
                packet.getLastError() ==
                    PacketBuf::PACKETBUF_ERROR_NONE) {
                Send(packet);
            }
        }
    }
}
