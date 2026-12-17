#include "old_game/world/region/game_world.h"

#include "old_data/PVF/data/datamanager/server_parameter_script.h"
#include "core/config/env/environment.h"
#include "old_game/gm/core/cgm_manager_abi.h"
#include "common/manager/game_manager.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "old_game/social/guild/guild_server_proxy_abi.h"
#include "common/manager/monitor_server_proxy_abi.h"
#include "common/manager/slang_filter.h"
#include "infra/log/format/trace.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_data/channel/packet_dispatch/channel_packets.h"
#include "old_game/pvp/battlefield/pvp_assault.h"
#include "old_game/pvp/arena/pvp_room.h"
#include "old_game/dungeon/instance/zombie_mode_result.h"
#include "old_game/activity/schedule/blue_marble_runtime.h"
#include "old_game/social/party/party.h"
#include "old_game/player/core/cuser.h"
#include "old_game/world/broadcast/megaphone_notification_protocol.h"
#include "old_game/world/broadcast/native_megaphone_runtime.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/inventory/item.h"
#include "infra/security/policy/secu_protection_field_abi.h"
#include "common/config.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"

#include <cstring>
#include <string>

namespace native_megaphone {

Result Send(CUser* user, uint8_t type, uint16_t item_space,
            uint32_t slot, const char* encoded_message, int message_length) {
    GameWorld* const world = G_GameWorld();
    CEnvironment* const environment = G_CEnvironment();
    const int expected_item = ItemId(type);
    if (!user || !world || !environment || !G_CDataManager() ||
        !GlobalData::s_pSecuProtectionField || !expected_item ||
        user->get_state() <= 2 || user->IsCurCharacGhost() ||
        item_space != 0u || slot < 3u ||
        slot > static_cast<uint32_t>(oldsrv::config::kMainInventoryLastSlot) ||
        !encoded_message || message_length <= 0 || message_length > 255 ||
        std::memchr(encoded_message, 0, message_length) != 0) {
        return kRejectedBeforeConsume;
    }
    CInventory* const inventory = user->getCurCharacInvenR();
    const int unique_id = user->get_unique_id();
    const int channel = environment->get_channel_no();
    if (!inventory || unique_id < 0 || unique_id > 65535 ||
        channel < 0 || channel > 255 ||
        world->find_from_world(static_cast<uint16_t>(unique_id)) != user ||
        world->IsForbiddenChat(user->getCurCharacName())) {
        return kRejectedBeforeConsume;
    }
    const Inven_Item* const before = inventory->GetInvenRef(1, slot);
    CItem* const prototype = G_CDataManager()->find_item(expected_item);
    if (!before || before->getKey() != expected_item ||
        before->get_add_info() <= 0 || !prototype ||
        prototype->is_stackable() != 1 ||
        user->CheckItemLock(1, static_cast<int>(slot))) {
        return kRejectedBeforeConsume;
    }
    const int security_error = GlobalData::s_pSecuProtectionField->Check(
        user, static_cast<SECURITY_PROTCTION>(36));
    if (security_error) {
        return kRejectedBeforeConsume;
    }
    const std::string filtered = CSyncSlangFilter::GetInstance()->Filter(
        std::string(encoded_message, static_cast<size_t>(message_length)));
    if (filtered.empty() || filtered.size() > 255u ||
        filtered.find('\0') != std::string::npos) {
        return kRejectedBeforeConsume;
    }
    const char* const name = user->getCurCharacName();
    const void* const name_end = name ? std::memchr(name, 0, 30) : 0;
    if (!name_end) return kRejectedBeforeConsume;
    const size_t name_length = static_cast<const char*>(name_end) - name;

    // Prepare every packet and resolve the routing owner before consumption.
    PacketGuard local_packet;
    Packet_Monitor_MegaPhone monitor_packet;
    CMonitorServerProxy* proxy = 0;
    if (type == 12u) {
        if (!GlobalData::s_monitor_proxy_mgr) return kRejectedBeforeConsume;
        proxy = GlobalData::s_monitor_proxy_mgr->GetServerProxy(
            static_cast<ENUM_SERVER_GROUP>(user->GetServerGroup()));
        if (!proxy || proxy->server_ip_.empty() || proxy->udp_port_ <= 0 ||
            proxy->udp_port_ > 65535 ||
            !megaphone_notification_protocol::BuildMonitorMegaphonePacket(
                monitor_packet, static_cast<uint8_t>(channel),
                static_cast<uint16_t>(unique_id), type, name, name_length,
                filtered.data(), filtered.size())) {
            return kRejectedBeforeConsume;
        }
    } else if (!megaphone_notification_protocol::BuildMegaphoneMessageNotification(
                   local_packet, type, static_cast<uint8_t>(channel),
                   static_cast<uint16_t>(unique_id), name, name_length,
                   filtered.data(), filtered.size())) {
        return kRejectedBeforeConsume;
    }

    char audit_message[256] = {};
    std::memcpy(audit_message, filtered.data(), filtered.size());
    world->WriteLogChatMsg(user, static_cast<char>(type), audit_message);
    const int before_count = before->get_add_info();
    const int use_result = user->use_stackable(
        static_cast<short>(slot), 0, -1, -1);
    const Inven_Item* const after = inventory->GetInvenRef(1, slot);
    // use_stackable also returns 1 for an alchemist/cooldown denial after
    // sending its own failure packet. The inventory delta is authoritative.
    if (after && after->getKey() == expected_item &&
        after->get_add_info() == before_count) {
        return kRejectedBeforeConsume;
    }
    if (use_result != 1 || !after || !IsExactOneItemConsumption(
                      expected_item, before_count, after->getKey(),
                      after->get_add_info())) {
        LogManager::logFormat(1, "native_megaphone", "Send", 0,
            "[CN12_MEGAPHONE] uid=%d type=%u slot=%u result=consumption_unverified no_retry=1",
            unique_id, static_cast<unsigned int>(type), slot);
        return kConsumedDeliveryUncertain;
    }
    user->enableSaveInven();
    int accepted = 0;
    int attempted = 0;
    if (type == 12u) {
        attempted = 1;
        // SendPacket forwards CUdpHandler::SendToServer's raw result: 1 on a
        // complete datagram, 0 on failure — never the byte count.
        accepted = proxy->SendPacket(
            reinterpret_cast<char*>(&monitor_packet),
            monitor_packet.header.size) == 1 ? 1 : 0;
    } else {
        // GameWorld::send_all historically returns "map nonempty" and
        // ignores each Send result. Count actual queue acceptance instead.
        for (GameWorldUserMap::iterator it = world->users_in_world_.begin();
             it != world->users_in_world_.end(); ++it) {
            CUser* const recipient = it->second;
            if (!recipient || recipient->get_state() <= 2) continue;
            ++attempted;
            if (recipient->Send(local_packet) != 0) ++accepted;
        }
    }
    // NOTI118 itself deducts the local sender's count. An extra NOTI14
    // emitted before an asynchronous monitor echo would deduct it twice.
    // Sending is not replay-safe: after any delivery attempt retain the
    // charge and report uncertain/partial delivery instead of granting a
    // free broadcast or fabricating success. No automatic retry is allowed.
    LogManager::logFormat(1, "native_megaphone", "Send", 0,
        "[CN12_MEGAPHONE] uid=%d type=%u slot=%u consumed=1 accepted=%d attempted=%d relay_udp=%d no_retry=1",
        unique_id, static_cast<unsigned int>(type), slot, accepted, attempted,
        type == 12u ? 1 : 0);
    return attempted > 0 && accepted == attempted
               ? kAccepted : kConsumedDeliveryUncertain;
}

}  // namespace native_megaphone

// IDA_EA: 0x86C975E
// IDA_NAME: _ZN9GameWorld13send_chat_msgEP5CUserctjPciS2_i15ENUM_NOTIPACKET
// DEMANGLED: GameWorld::send_chat_msg(CUser *,char,unsigned short,unsigned int,char *,int,char *,int,ENUM_NOTIPACKET)
void GameWorld::send_chat_msg(CUser* user,
                              char chat_type,
                              uint16_t item_space,
                              uint32_t item_position,
                              char* message,
                              int message_length,
                              char* target_name,
                              int target_name_length,
                              ENUM_NOTIPACKET notification) {
    const unsigned int type_value = static_cast<unsigned int>(chat_type);
    if (type_value <= 0x1Eu &&
        ((1u << type_value) & 0x7FFF0411u) != 0u &&
        user) {
        user->DisConnSig(static_cast<DISCONN_SIG>(24), true, 0);
        return;
    }

    if (chat_type != 0) {
        const std::string filtered =
            CSyncSlangFilter::GetInstance()->Filter(std::string(message));
        if (filtered.empty()) {
            return;
        }
        std::strncpy(message, filtered.c_str(), filtered.size());
    }

    PacketGuard packet;
    if (user && IsForbiddenChat(user->getCurCharacName())) {
        const unsigned int remaining =
            GetLeftTimeOfForbiddenChat(user->getCurCharacName());
        if (remaining) {
            cMyTrace trace(
                "void GameWorld::send_chat_msg(CUser*, char, short unsigned int, unsigned int, char*, int, char*, int, ENUM_NOTIPACKET)",
                3571,
                0);
            trace("%s is forbidden to chat for %d msec.\n",
                  user->getCurCharacName(),
                  remaining);
            // TARGET_OWNER_BLOCKER: the 0828 client interpreted message type
            // 10 as {u8 type,u16 sender,u32 remaining_minutes}.  Registered
            // DNF12 NOTI12 instead requires
            // {u8 type,u16 sender,u8 server_group,DSTR encoded_text} and no
            // authoritative server-side localized text source is present.
            // Keep the chat prohibition active, but do not emit the malformed
            // legacy body or invent a player-visible translation.
        } else {
            EnableChat(user->getCurCharacName());
        }
        return;
    }

    WriteLogChatMsg(user, chat_type, message);
    switch (chat_type) {
    case 0:
        if (user) {
            user->get_acc_id();
        } else {
            if (make_packet_chat_msg(packet,
                                     0,
                                     message,
                                     message_length,
                                     chat_type,
                                     notification) == 1) {
                send_all(packet);
            }
        }
        break;

    case 1:
    case 33: {
        CUser* const recipient = find_from_world(item_space);
        if (recipient) {
            PacketGuard whisper;
            if (recipient->isBlackUser(user->get_charac_no(-1)) ||
                user->isBlackUser(recipient->get_charac_no(-1))) {
                whisper.put_header(0, 65);
                whisper.put_byte(chat_type);
                whisper.put_byte(77);
                const int name_length =
                    static_cast<int>(std::strlen(
                        recipient->getCurCharacName()));
                whisper.put_int(name_length);
                whisper.put_str(
                    const_cast<char*>(recipient->getCurCharacName()),
                    name_length);
                whisper.put_int(message_length);
                whisper.put_str(message, message_length);
                whisper.finalize(true);
                user->Send(whisper);
            } else if (GlobalData::s_GM_Manager->IsGm(
                           recipient->get_acc_id())) {
                whisper.put_header(0, 65);
                whisper.put_byte(chat_type);
                whisper.put_byte(90);
                const int name_length =
                    static_cast<int>(std::strlen(
                        recipient->getCurCharacName()));
                whisper.put_int(name_length);
                whisper.put_str(
                    const_cast<char*>(recipient->getCurCharacName()),
                    name_length);
                whisper.put_int(message_length);
                whisper.put_str(message, message_length);
                whisper.finalize(true);
                user->Send(whisper);
            } else if (G_GameWorld()->IsIntegratedPvPBaseChannel() &&
                       user->GetServerGroup() !=
                           recipient->GetServerGroup()) {
                whisper.put_header(0, 65);
                whisper.put_byte(chat_type);
                whisper.put_byte(21);
                const int name_length =
                    static_cast<int>(std::strlen(
                        recipient->getCurCharacName()));
                whisper.put_int(name_length);
                whisper.put_str(
                    const_cast<char*>(recipient->getCurCharacName()),
                    name_length);
                whisper.put_int(message_length);
                whisper.put_str(message, message_length);
                whisper.finalize(true);
                user->Send(whisper);
            } else {
                whisper.put_header(0, 65);
                whisper.put_byte(chat_type);
                whisper.put_byte(0);
                const int name_length =
                    static_cast<int>(std::strlen(user->getCurCharacName()));
                whisper.put_int(name_length);
                whisper.put_str(
                    const_cast<char*>(user->getCurCharacName()),
                    name_length);
                whisper.put_int(message_length);
                whisper.put_str(message, message_length);
                whisper.finalize(true);
                recipient->Send(whisper);
            }
        } else {
            Packet_Monitor_Other_Channel_Chat other_channel;
            other_channel.chat_type =
                static_cast<unsigned char>(chat_type);
            other_channel.charac_no =
                static_cast<uint32_t>(user->getCurCharacNo());
            other_channel.item_position = item_position;
            other_channel.target_name_length =
                static_cast<unsigned char>(target_name_length);
            std::memcpy(other_channel.target_name,
                        target_name,
                        static_cast<size_t>(target_name_length));
            other_channel.message_length =
                static_cast<unsigned char>(message_length);
            std::memcpy(other_channel.message,
                        message,
                        static_cast<size_t>(message_length));
            other_channel.header.size =
                static_cast<uint16_t>(message_length + 59);
            CMonitorServerProxy* const proxy =
                GlobalData::s_monitor_proxy_mgr->GetServerProxy(
                    static_cast<ENUM_SERVER_GROUP>(
                        user->GetServerGroup()));
            proxy->SendPacket(
                reinterpret_cast<char*>(&other_channel),
                static_cast<int>(other_channel.header.size));
        }
        break;
    }

    case 2:
        if (user) {
            CParty* const party = user->GetParty();
            if (party &&
                make_packet_chat_msg(packet,
                                     user,
                                     message,
                                     message_length,
                                     chat_type,
                                     notification) == 1) {
                party->send_to_party(packet);
            }
        }
        break;

    case 3: {
        Village* const village = G_GameWorld()->getUserVillage(user);
        if (!village) {
            cMyTrace trace(
                "void GameWorld::send_chat_msg(CUser*, char, short unsigned int, unsigned int, char*, int, char*, int, ENUM_NOTIPACKET)",
                3869,
                5);
            trace("getUserVillage() call failed");
            break;
        }

        bool send_area_message =
            village->get_gate_area() == user->get_area(false) ||
            user->getCurCharacVill() == 8 ||
            notification == ENUM_NOTIPACKET_CREATURE_MESSAGE ||
            notification == ENUM_NOTIPACKET_CREATURE_SCRIPT_MESSAGE;
        if (!send_area_message) {
            ServerParameterScript* const parameters =
                G_CDataManager()->get_server_parameter_script();
            const int increment =
                parameters->GetCleanChattingCount(
                    user->get_charac_level());
            const int multiplier =
                user->isDuplicationMessage(std::string(message))
                    ? parameters->GetPaneltyDupMessage()
                    : 1;
            user->incChattingMessageCount(increment * multiplier);
            if (user->getChattingMessageCount() <=
                parameters->GetMaxCleanChattingCount()) {
                send_area_message = true;
            } else {
                user->setChattingMessageCount(0);
                user->reqHumanCertify4ClearMap(false);
            }
        }
        if (send_area_message) {
            if (make_packet_chat_msg(packet,
                                     user,
                                     message,
                                     message_length,
                                     chat_type,
                                     notification) == 1) {
                send_to_area(user->getCurCharacVill(),
                             user->get_area(false),
                             packet);
            }
        }
        break;
    }

    case 4:
        if (make_packet_chat_msg(packet,
                                 user,
                                 message,
                                 message_length,
                                 chat_type,
                                 notification) == 1) {
            send_all(packet);
        }
        break;

    case 5:
        if (user) {
            if (make_packet_chat_msg(packet,
                                     user,
                                     message,
                                     message_length,
                                     chat_type,
                                     notification) != 1) {
                break;
            }
            if (user->GetAssaultPlace()) {
                pvp_assault::GetInstanceAssaultMgr()->SendPacket(
                    user, false, &packet);
            } else {
                PvP_Room* const room = G_CGameManager()->GetPvp(
                    user->GetPvpIndex(), user, 0);
                if (room) {
                    if (!zombie_mode::SendFactionChat(room, user, packet))
                        room->send_to_pvp(packet);
                }
            }
        }
        break;

    case 6:
        if (user->getCurCharacNo() &&
            user->get_charac_guildkey()) {
            Packet_Monitor_Guild_Chat guild;
            guild.guild_key =
                static_cast<uint32_t>(user->get_charac_guildkey());
            guild.charac_no =
                static_cast<uint32_t>(user->getCurCharacNo());
            guild.message_length =
                static_cast<unsigned char>(message_length);
            std::memcpy(guild.message,
                        message,
                        static_cast<size_t>(message_length));
            guild.header.size =
                static_cast<uint16_t>(message_length + 19);
            CGuildServerProxy* const proxy =
                GlobalData::s_guild_proxy_mgr->GetServerProxy(
                    static_cast<ENUM_SERVER_GROUP>(
                        user->GetServerGroup()));
            proxy->SendPacket(reinterpret_cast<char*>(&guild),
                              static_cast<int>(guild.header.size));
        } else {
            LogManager::logFormat(
                1,
                "world.cpp",
                "void GameWorld::send_chat_msg(CUser*, char, short unsigned int, unsigned int, char*, int, char*, int, ENUM_NOTIPACKET)",
                0xF8C,
                "GUILD_CHAT_ERROR : charac no == %d || guild key == %d ",
                user->getCurCharacNo(),
                user->get_charac_guildkey());
        }
        break;

    case 8:
        if (user->getCurCharacNo() &&
            user->get_charac_memberkey()) {
            Packet_Monitor_Member_Chat member;
            member.member_key =
                static_cast<uint32_t>(user->get_charac_memberkey());
            member.message_length =
                static_cast<unsigned char>(message_length);
            std::memcpy(member.message,
                        message,
                        static_cast<size_t>(message_length));
            member.header.size =
                static_cast<uint16_t>(message_length + 15);
            CMonitorServerProxy* const proxy =
                GlobalData::s_monitor_proxy_mgr->GetServerProxy(
                    static_cast<ENUM_SERVER_GROUP>(
                        user->GetServerGroup()));
            proxy->SendPacket(reinterpret_cast<char*>(&member),
                              static_cast<int>(member.header.size));
        } else {
            LogManager::logFormat(
                1,
                "world.cpp",
                "void GameWorld::send_chat_msg(CUser*, char, short unsigned int, unsigned int, char*, int, char*, int, ENUM_NOTIPACKET)",
                0xFA3,
                "MEMBER_CHAT_ERROR : member key == %d ",
                user->get_charac_memberkey());
        }
        break;

    case 9:
        if (user) {
            if (make_packet_chat_msg(packet,
                                     user,
                                     message,
                                     message_length,
                                     chat_type,
                                     notification) != 1) {
                break;
            }
            if (user->GetAssaultPlace()) {
                pvp_assault::GetInstanceAssaultMgr()->SendPacket(
                    user, true, &packet);
            } else {
                PvP_Room* const room = G_CGameManager()->GetPvp(
                    user->GetPvpIndex(), user, 0);
                if (room) {
                    if (!zombie_mode::SendFactionChat(room, user, packet))
                        room->send_to_pvp_team(packet, user);
                }
            }
        }
        break;

    case 11:
    case 12:
    case 14: {
        CEnvironment* const environment = G_CEnvironment();
        if (!user || !environment || !message || message_length < 0 ||
            !GlobalData::s_monitor_proxy_mgr) {
            break;
        }
        const int channel_no = environment->get_channel_no();
        const int unique_id = user->get_unique_id();
        const char* const speaker_name = user->getCurCharacName();
        const void* const speaker_name_end =
            speaker_name
                ? std::memchr(
                      speaker_name, 0,
                      megaphone_notification_protocol::kSpeakerNameCapacity)
                : 0;
        if (!speaker_name_end || channel_no < 0 || channel_no > 0xFF ||
            unique_id < 0 || unique_id > 0xFFFF) {
            break;
        }
        const size_t speaker_name_length =
            static_cast<const char*>(speaker_name_end) - speaker_name;
        Packet_Monitor_MegaPhone megaphone;
        if (!megaphone_notification_protocol::BuildMonitorMegaphonePacket(
                megaphone,
                static_cast<uint8_t>(channel_no),
                static_cast<uint16_t>(unique_id),
                static_cast<uint8_t>(chat_type),
                speaker_name,
                speaker_name_length,
                message,
                static_cast<size_t>(message_length))) {
            break;
        }
        CMonitorServerProxy* const proxy =
            GlobalData::s_monitor_proxy_mgr->GetServerProxy(
                static_cast<ENUM_SERVER_GROUP>(
                    user->GetServerGroup()));
        if (proxy) {
            proxy->SendPacket(reinterpret_cast<char*>(&megaphone),
                              megaphone.header.size);
        }
        break;
    }

    case 13:
    case 15: {
        CEnvironment* const environment = G_CEnvironment();
        if (!user || !environment || !message || message_length < 0) {
            break;
        }
        const int channel_no = environment->get_channel_no();
        const int unique_id = user->get_unique_id();
        const char* const speaker_name = user->getCurCharacName();
        const void* const speaker_name_end =
            speaker_name
                ? std::memchr(
                      speaker_name, 0,
                      megaphone_notification_protocol::kSpeakerNameCapacity)
                : 0;
        if (!speaker_name_end || channel_no < 0 || channel_no > 0xFF ||
            unique_id < 0 || unique_id > 0xFFFF) {
            break;
        }
        const size_t speaker_name_length =
            static_cast<const char*>(speaker_name_end) - speaker_name;
        PacketGuard megaphone;
        if (megaphone_notification_protocol::
                BuildMegaphoneMessageNotification(
                    megaphone,
                    static_cast<uint8_t>(chat_type),
                    static_cast<uint8_t>(channel_no),
                    static_cast<uint16_t>(unique_id),
                    speaker_name,
                    speaker_name_length,
                    message,
                    static_cast<size_t>(message_length))) {
            G_GameWorld()->send_all(megaphone);
        }
        break;
    }

    case 34:
        if (user) {
            if (make_packet_chat_msg(packet,
                                     user,
                                     message,
                                     message_length,
                                     chat_type,
                                     notification) == 1) {
                send_to_area(user->getCurCharacVill(),
                             user->get_area(false),
                             packet);
            }
        }
        break;

    case 40:
        if (user) {
            BlueMarble* const blue_marble = user->getBlueMarble();
            if (blue_marble &&
                make_packet_chat_msg(packet,
                                     user,
                                     message,
                                     message_length,
                                     chat_type,
                                     notification) == 1) {
                blue_marble->sendToBlueMarble(packet);
            }
        }
        break;

    default:
        break;
    }
}
