#include "old_game/player/core/cuser.h"

#include <cstring>

#include "common/config.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/statistics_runtime.h"
#include "old_data/PVF/common/rdar_script.h"
#include "old_data/db/taiwan/inter_slots_331_353.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/mail/mail_trade_runtime.h"
#include "old_game/progression/quest/quest_runtime.h"
#include "infra/network/packet/packet_guard.h"
#include "old_game/player/core/character_link_notification_protocol.h"


namespace {

size_t BoundedCharacterNameLength(const char* name, size_t capacity) {
    if (!name) {
        return 0u;
    }
    size_t length = 0u;
    while (length < capacity && name[length] != '\0') {
        ++length;
    }
    return length;
}

void CopyLinkedCharacterName(const CUser& user,
                             int link_slot,
                             char (&destination)[30]) {
    const char* const source = user.get_charac_name(link_slot);
    if (!source) {
        return;
    }
    const size_t length =
        BoundedCharacterNameLength(source, sizeof(destination) - 1u);
    if (length != 0u) {
        std::memcpy(destination, source, length);
    }
    destination[length] = '\0';
}

void FillCharacterLinkBonusNotification(
    character_link_protocol::CharacterLinkBonusNotification& notification,
    const char* linked_character_name,
    uint32_t mail_item_id,
    uint32_t experience,
    uint16_t skill_point_delta,
    uint16_t skill_style_point_delta) {
    notification.linked_character_name = linked_character_name;
    notification.linked_character_name_length =
        BoundedCharacterNameLength(linked_character_name, 29u);
    notification.mail_item_id = mail_item_id;
    notification.experience = experience;
    notification.skill_point_delta = skill_point_delta;
    notification.skill_style_point_delta = skill_style_point_delta;
}

bool BuildCharacterLinkBonusNotification(
    PacketGuard& packet,
    const char* linked_character_name,
    uint32_t mail_item_id,
    uint32_t experience,
    uint16_t skill_point_delta,
    uint16_t skill_style_point_delta) {
    if (!linked_character_name) {
        return false;
    }
    character_link_protocol::CharacterLinkBonusNotification notification;
    FillCharacterLinkBonusNotification(
        notification, linked_character_name, mail_item_id, experience,
        skill_point_delta, skill_style_point_delta);
    return character_link_protocol::WriteCharacterLinkBonusNotification(
        packet, notification);
}

bool PrepareCharacterLinkBonusExperienceNotification(
    CUser& user,
    unsigned int experience,
    PacketGuard& packet,
    character_link_protocol::PreparedCharacterLinkBonusNotification&
        prepared) {
    char linked_character_name[30] = {};
    const int link_slot = static_cast<char>(user.getLinkCharacSlotIndex());
    CopyLinkedCharacterName(user, link_slot, linked_character_name);

    character_link_protocol::CharacterLinkBonusNotification notification;
    FillCharacterLinkBonusNotification(
        notification, linked_character_name, 0u, experience, 0u, 0u);
    return character_link_protocol::PrepareCharacterLinkBonusNotification(
        packet, notification, prepared);
}

bool ApplyPreparedCharacterLinkBonusExperience(
    CUser& user,
    unsigned int experience,
    PacketGuard& bonus_packet,
    const character_link_protocol::PreparedCharacterLinkBonusNotification&
        prepared) {
    int gained_sp = 0;
    int gained_sfp = 0;

    const ENUM_SKILL_TREE_KIND skill_tree =
        static_cast<ENUM_SKILL_TREE_KIND>(user.GetCurCharacSkillTreeIndex());
    const int previous_sp =
        user.getCurCharacSkillR()->get_remain_sp_at_index(skill_tree);

    user.calcHelpAbuseRatio(experience, false);
    const bool level_changed = user.gain_exp_sp(
        static_cast<int>(experience), gained_sp, gained_sfp,
        static_cast<eExpAddReason>(3), 0, true);

    const ENUM_SKILL_TREE_KIND current_skill_tree =
        static_cast<ENUM_SKILL_TREE_KIND>(user.GetCurCharacSkillTreeIndex());
    const int current_sp =
        user.getCurCharacSkillR()->get_remain_sp_at_index(current_skill_tree);

    // Prepare validated the complete variable-length prefix and reserved this
    // exact four-byte tail before any state change.  Indexed writes stay
    // within that reservation and do not advance the final write cursor.
    if (!character_link_protocol::SetPreparedCharacterLinkBonusPointDeltas(
            bonus_packet, prepared,
            static_cast<uint16_t>(current_sp - previous_sp),
            static_cast<uint16_t>(gained_sfp)) ||
        !character_link_protocol::FinalizeCharacterLinkBonusNotification(
            bonus_packet)) {
        return false;
    }

    // Commit the character-link notification before any secondary level-up
    // broadcast.  Transport failure remains a runtime/retry concern; packet
    // construction cannot fail after the experience mutation.
    (void)user.Send(bonus_packet);

    if (level_changed) {
        PacketGuard packet;
        packet.put_header(0, 2);
        packet.put_byte(0);
        packet.put_short(1);
        user.make_basic_info(packet, 0);
        packet.finalize(true);
        G_GameWorld()->send_all(packet, &user);
    }

    user.SendNotiPacket(static_cast<CUser::eSendTarget>(1),
                        static_cast<ENUM_NOTIPACKET>(2), 1);
    user.send_skill_info();
    return true;
}

}  // namespace


// IDA_EA: 0x8652564
// IDA_NAME: _ZN5CUser22giveCharacLinkBonusExpEj
// DEMANGLED: CUser::giveCharacLinkBonusExp(unsigned int)
void CUser::giveCharacLinkBonusExp(unsigned int exp) {
    PacketGuard bonus_packet;
    character_link_protocol::PreparedCharacterLinkBonusNotification prepared;
    if (!PrepareCharacterLinkBonusExperienceNotification(
            *this, exp, bonus_packet, prepared)) {
        return;
    }
    (void)ApplyPreparedCharacterLinkBonusExperience(
        *this, exp, bonus_packet, prepared);
}


// IDA_EA: 0x84E1F02
// IDA_NAME: _ZN25Inter_LoadCharacLinkBonus12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_LoadCharacLinkBonus::dispatch_sig(CUser *,char *,int)
int Inter_LoadCharacLinkBonus::dispatch_sig(CUser* user,
                                            char* payload,
                                            int payload_size) {
    if (!user || !payload ||
        payload_size !=
            static_cast<int>(sizeof(SIG_LOAD_CHARAC_LINK_BONUS))) {
        return 0;
    }

    const SIG_LOAD_CHARAC_LINK_BONUS* const reply =
        reinterpret_cast<const SIG_LOAD_CHARAC_LINK_BONUS*>(payload);

    const unsigned int reward_exp = reply->reward_exp;
    const unsigned int mail_item_id = reply->mail_item_id;
    if (!reward_exp && !mail_item_id) {
        return 0;
    }

    char link_character_name[30] = {};
    const int link_slot =
        static_cast<char>(user->getLinkCharacSlotIndex());
    CopyLinkedCharacterName(*user, link_slot, link_character_name);

    PacketGuard mail_notification;
    if (mail_item_id &&
        !BuildCharacterLinkBonusNotification(
            mail_notification, link_character_name, mail_item_id,
            0u, 0u, 0u)) {
        return 0;
    }

    const bool apply_experience =
        reward_exp && user->get_charac_level() !=
                          oldsrv::config::kCharacterLevelMaximum;
    PacketGuard experience_notification;
    character_link_protocol::PreparedCharacterLinkBonusNotification
        prepared_experience;
    if (apply_experience &&
        !PrepareCharacterLinkBonusExperienceNotification(
            *user, reward_exp, experience_notification,
            prepared_experience)) {
        return 0;
    }

    char mail_text[256] = {};
    char mail_title[21] = {};
    std::strncpy(mail_title,
                 g_scriptStringManager_.findString(
                     4, "game_server_msg_149", 0),
                 0x14u);
    std::strncpy(mail_text,
                 g_scriptStringManager_.findString(
                     4, "game_server_msg_150", 0),
                 0xffu);
    Inven_Item empty_mail_item;

    // Both possible NOTI294 candidates are fully prepared before entering
    // either mail/experience/DB side-effect path.
    if (apply_experience &&
        !ApplyPreparedCharacterLinkBonusExperience(
            *user, reward_exp, experience_notification,
            prepared_experience)) {
        return 0;
    }

    if (mail_item_id) {
        WongWork::CMailBoxHelper::ReqDBSendNewSystemMail(
            mail_title, empty_mail_item, mail_item_id,
            static_cast<unsigned int>(user->getCurCharacNo()), mail_text,
            static_cast<int>(std::strlen(mail_text)), 0,
            static_cast<ENUM_SERVER_GROUP>(user->GetServerGroup()), false,
            false);

        (void)user->Send(mail_notification);

        GetInstanceCirculationStatistic()->AddCirculationStatistic(
            static_cast<CIRCULATION_STATISTIC_FIELD>(17), user,
            mail_item_id);
    }
    user->UpdateCharacLinkBonus(
        0, 0, static_cast<unsigned int>(user->getCurCharacNo()),
        static_cast<ENUM_CHARAC_LINK_BONUS_STATE>(1));
    user->setCharacLinkBonusSetting(
        user->get_charac_idx(user->getCurCharacNo()), false);
    return 0;
}


// IDA_EA: 0x84EE810
// IDA_NAME: _ZN25Inter_LoadCharacLinkBonusC2Ev
// DEMANGLED: Inter_LoadCharacLinkBonus::Inter_LoadCharacLinkBonus(void)
Inter_LoadCharacLinkBonus::Inter_LoadCharacLinkBonus() : ISigDispatcher() {}

// IDA_EA: 0x84F6DCE (D2), 0x84F6DFE (D0)
Inter_LoadCharacLinkBonus::~Inter_LoadCharacLinkBonus() {}
