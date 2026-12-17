#include "old_game/gm/core/game_master_recovered_control_commands.h"

#include <cstdlib>
#include <cstring>

#include "common/manager/global_tools.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_game/economy/inventory/item.h"
#include "old_game/player/core/cuser.h"
#include "old_game/world/region/game_world.h"

namespace game_master {

// Donor GmCmds_F/execute_1.inc.  The world owner selects the daily quests.
void CReselectDailyQuestCmd::execute() {
    G_GameWorld()->ReselectDailyQuest();
}

// Donor GmCmds_F/execute_2.inc.  Retain the current character quest owner.
void CResetTrainingQuestCmd::execute() {
    GetUser()->ResetTrainingQuest();
}

// Donor GmCmds_C/execute.inc.  The world owner also publishes the new seed.
void CCraneNeedMaterial::execute() {
    G_GameWorld()->UpdateMiniCraneSeed();
}

CChoiceItem::CChoiceItem() : CCommand(), item_id_(0u) {}

// Donor GmCmds_B/parse_5.inc.
void CChoiceItem::parse() {
    std::string& arguments = parser_->command_tail();
    trim(arguments);
    item_id_ = static_cast<unsigned int>(std::atoi(arguments.c_str()));
}

// Donor GmCmds_B/execute_6.inc.  Zero disables the override; an invalid or
// stackable item preserves the previous choice rather than changing it.
void CChoiceItem::execute() {
    CDataManager* const data = G_CDataManager();
    if (item_id_ == 0u) {
        data->setChoiceItem(false, 0xffffffffu);
        return;
    }
    CItem* const item = data->find_item(static_cast<int>(item_id_));
    if (!item || item->is_stackable()) {
        return;
    }
    data->setChoiceItem(true, item_id_);
}

CIndependentDropByForce::CIndependentDropByForce()
    : CCommand(), force_drop_enabled_(false) {}

// Donor GmCmds_D/parse_5.inc.  Only the exact trimmed "on" enables it.
void CIndependentDropByForce::parse() {
    std::string& arguments = parser_->command_tail();
    trim(arguments);
    force_drop_enabled_ = arguments == "on";
}

// Donor GmCmds_D/execute_7.inc.  Keep the sender and chat type while routing
// NOTI12 through GameWorld's current registered CN message writer.
void CIndependentDropByForce::execute() {
    CUser* const user = GetUser();
    if (!user) {
        return;
    }
    char enabled_message[] = "independent drop item 100% on";
    char disabled_message[] = "independent drop item 100% off";
    char* const message =
        force_drop_enabled_ ? enabled_message : disabled_message;
    PacketGuard packet;
    if (G_GameWorld()->make_packet_chat_msg(
            packet, user, message, static_cast<int>(std::strlen(message)), 2,
            ENUM_NOTIPACKET_MESSAGE) == 1) {
        user->Send(packet);
    }
    user->setForceDropFlag(force_drop_enabled_);
}

}  // namespace game_master
