#include "old_game/social/guild/guild_membership_return_dispatchers.h"

#include <stdint.h>

#include "common/manager/global_tools.h"
#include "infra/log/format/trace.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/network/packet/server_dispatch_packets.h"
#include "old_game/player/core/cuser.h"
#include "old_game/social/guild/guild_membership_wire.h"

namespace {

bool IsTargetGuildUser(CUser* user,
                       int32_t target_user_uid,
                       uint32_t target_charac_no,
                       int source_line,
                       const char* function_name) {
    if (!user || !user->get_state()) {
        return false;
    }
    const int actual_charac_no = user->get_charac_no(-1);
    if (target_user_uid == user->GetUID() &&
        actual_charac_no == static_cast<int>(target_charac_no)) {
        return true;
    }

    LogManager::logFormat(
        1,
        "InterDispatcher.cpp",
        function_name,
        source_line,
        "GUILD/MEMBER Inter return: uid(%d/%d) charac_no(%d/%u)",
        user->GetUID(),
        target_user_uid,
        actual_charac_no,
        target_charac_no);
    return false;
}

bool SendCommandResult(CUser* user,
                       int command_id,
                       uint32_t result_code) {
    if (!user || result_code > 0xffu) {
        return false;
    }
    PacketGuard reply;
    if (!oldsrv::guild_membership_wire::PutCommandStatus(
            reply,
            command_id,
            result_code == 0u,
            static_cast<unsigned char>(result_code)) ||
        !oldsrv::guild_membership_wire::Finalize(reply)) {
        return false;
    }
    return user->Send(reply) == 1;
}

}  // namespace

// IDA_EA: 0x84D2A26
// IDA_NAME: _ZN29Inter_CallGuildInviteToCaller12dispatch_sigEP5CUserPci
int Inter_CallGuildInviteToCaller::dispatch_sig(CUser* user,
                                                char* payload,
                                                int payload_size) {
    if (!payload ||
        payload_size != static_cast<int>(sizeof(Packet_Guild_User_Result))) {
        return 0;
    }
    const Packet_Guild_User_Result& result =
        *reinterpret_cast<const Packet_Guild_User_Result*>(payload);
    if (result.header.type != 0x0434u ||
        result.header.size != sizeof(result) ||
        !IsTargetGuildUser(
            user,
            result.target_user_uid,
            result.target_charac_no,
            0x335c,
            "virtual int Inter_CallGuildInviteToCaller::dispatch_sig(CUser*, char*, int)")) {
        return 0;
    }
    SendCommandResult(
        user, ENUM_CMDPACKET_CALL_GUILD_INVITE, result.result_code);
    return 0;
}

// IDA_EA: 0x84ED968 / 0x84F93E4 / 0x84F9414
Inter_CallGuildInviteToCaller::Inter_CallGuildInviteToCaller()
    : ISigDispatcher() {}
Inter_CallGuildInviteToCaller::~Inter_CallGuildInviteToCaller() {}

// IDA_EA: 0x84D2DFE
// IDA_NAME: _ZN31Inter_ReplyGuildInviteToInvited12dispatch_sigEP5CUserPci
int Inter_ReplyGuildInviteToInvited::dispatch_sig(CUser* user,
                                                  char* payload,
                                                  int payload_size) {
    if (!payload ||
        payload_size != static_cast<int>(sizeof(Packet_Guild_User_Result))) {
        return 0;
    }
    const Packet_Guild_User_Result& result =
        *reinterpret_cast<const Packet_Guild_User_Result*>(payload);
    if (result.header.type != 0x0436u ||
        result.header.size != sizeof(result) ||
        !IsTargetGuildUser(
            user,
            result.target_user_uid,
            result.target_charac_no,
            0x33ae,
            "virtual int Inter_ReplyGuildInviteToInvited::dispatch_sig(CUser*, char*, int)")) {
        return 0;
    }

    // DNF12 consumes a one-byte command error here.  The former i32 write
    // shifted the client cursor by three bytes on every failed invite reply.
    SendCommandResult(
        user, ENUM_CMDPACKET_REPLY_GUILD_INVITE, result.result_code);
    return 0;
}

// IDA_EA: 0x84ED9A0 / 0x84F9348 / 0x84F9378
Inter_ReplyGuildInviteToInvited::Inter_ReplyGuildInviteToInvited()
    : ISigDispatcher() {}
Inter_ReplyGuildInviteToInvited::~Inter_ReplyGuildInviteToInvited() {}

// IDA_EA: 0x84D2F6E
// IDA_NAME: _ZN30Inter_ReplyGuildInviteToCaller12dispatch_sigEP5CUserPci
int Inter_ReplyGuildInviteToCaller::dispatch_sig(CUser* user,
                                                 char* payload,
                                                 int payload_size) {
    if (!payload ||
        payload_size !=
            static_cast<int>(sizeof(Packet_Guild_Reply_Invite_To_Caller))) {
        return 0;
    }
    const Packet_Guild_Reply_Invite_To_Caller& result =
        *reinterpret_cast<const Packet_Guild_Reply_Invite_To_Caller*>(payload);
    if (result.header.type != 0x0437u ||
        result.header.size != sizeof(result) || result.result_code > 0xffu ||
        !IsTargetGuildUser(
            user,
            result.target_user_uid,
            result.target_charac_no,
            0x33cf,
            "virtual int Inter_ReplyGuildInviteToCaller::dispatch_sig(CUser*, char*, int)")) {
        return 0;
    }
    // Results 0/1 carry the target name on NOTI148; 2/3 consume the same
    // fixed field in the local solo-play rejection path.  All other u8
    // values are generic client errors and have no name on their wire body.
    if (result.result_code <= 3u &&
        oldsrv::guild_membership_wire::BoundedTextLength(
            result.target_name, sizeof(result.target_name), false) < 0) {
        return 0;
    }

    if (result.result_code == 2u) {
        user->Send_SoloPlay_Reject_NotiPack(result.target_name, 1, 4);
        return 0;
    }
    if (result.result_code == 3u) {
        user->Send_SoloPlay_Reject_NotiPack(result.target_name, 0, 4);
        return 0;
    }

    PacketGuard reply;
    if (!oldsrv::guild_membership_wire::PutNotificationHeader(
            reply, ENUM_NOTIPACKET_REPLY_GUILD_INVITE_TO_CALLER) ||
        reply.put_byte(static_cast<unsigned char>(result.result_code)) == 0 ||
        (result.result_code < 2u &&
         !oldsrv::guild_membership_wire::PutLengthPrefixedText(
             reply,
             result.target_name,
             sizeof(result.target_name),
             false)) ||
        !oldsrv::guild_membership_wire::Finalize(reply)) {
        return 0;
    }
    user->Send(reply);
    return 0;
}

// IDA_EA: 0x84ED9BC / 0x84F92FA / 0x84F932A
Inter_ReplyGuildInviteToCaller::Inter_ReplyGuildInviteToCaller()
    : ISigDispatcher() {}
Inter_ReplyGuildInviteToCaller::~Inter_ReplyGuildInviteToCaller() {}

// IDA_EA: 0x84C9A32
// IDA_NAME: _ZN31Inter_NoticeGuildMasterDelegate12dispatch_sigEP5CUserPci
int Inter_NoticeGuildMasterDelegate::dispatch_sig(CUser* user,
                                                  char* payload,
                                                  int payload_size) {
    if (!payload ||
        payload_size !=
            static_cast<int>(sizeof(Packet_Guild_Notice_Master_Delegate))) {
        return 0;
    }
    const Packet_Guild_Notice_Master_Delegate& notice =
        *reinterpret_cast<const Packet_Guild_Notice_Master_Delegate*>(payload);
    if (notice.header.type != 0x043du ||
        notice.header.size != sizeof(notice) ||
        !IsTargetGuildUser(
            user,
            notice.target_user_uid,
            notice.target_charac_no,
            0x23a0,
            "virtual int Inter_NoticeGuildMasterDelegate::dispatch_sig(CUser*, char*, int)") ||
        oldsrv::guild_membership_wire::BoundedTextLength(
            notice.master_name, sizeof(notice.master_name), false) < 0) {
        return 0;
    }

    PacketGuard reply;
    if (!oldsrv::guild_membership_wire::PutNotificationHeader(
            reply, ENUM_NOTIPACKET_GUILD_MASTER_DELEGATE) ||
        !oldsrv::guild_membership_wire::PutLengthPrefixedText(
            reply,
            notice.master_name,
            sizeof(notice.master_name),
            false) ||
        !oldsrv::guild_membership_wire::Finalize(reply)) {
        return 0;
    }
    user->Send(reply);
    return 0;
}

// IDA_EA: 0x84EDA64 / 0x84FA14C / 0x84FA17C
Inter_NoticeGuildMasterDelegate::Inter_NoticeGuildMasterDelegate()
    : ISigDispatcher() {}
Inter_NoticeGuildMasterDelegate::~Inter_NoticeGuildMasterDelegate() {}

// IDA_EA: 0x84C9B9A
// IDA_NAME: _ZN35Inter_GuildReplyGuildMasterDelegate12dispatch_sigEP5CUserPci
int Inter_GuildReplyGuildMasterDelegate::dispatch_sig(CUser* user,
                                                      char* payload,
                                                      int payload_size) {
    if (!payload ||
        payload_size != static_cast<int>(sizeof(Packet_Guild_User_Result))) {
        return 0;
    }
    const Packet_Guild_User_Result& result =
        *reinterpret_cast<const Packet_Guild_User_Result*>(payload);
    if (result.header.type != 0x043bu ||
        result.header.size != sizeof(result) ||
        !IsTargetGuildUser(
            user,
            result.target_user_uid,
            result.target_charac_no,
            0x23ba,
            "virtual int Inter_GuildReplyGuildMasterDelegate::dispatch_sig(CUser*, char*, int)")) {
        return 0;
    }
    SendCommandResult(
        user, ENUM_CMDPACKET_GUILD_MASTER_DELEGATE, result.result_code);
    return 0;
}

// IDA_EA: 0x84EDA80 / 0x84FA0FE / 0x84FA12E
Inter_GuildReplyGuildMasterDelegate::Inter_GuildReplyGuildMasterDelegate()
    : ISigDispatcher() {}
Inter_GuildReplyGuildMasterDelegate::~Inter_GuildReplyGuildMasterDelegate() {}

// IDA_EA: 0x84C9D0A
// IDA_NAME: _ZN30Inter_NoticeHasBeenGuildMaster12dispatch_sigEP5CUserPci
int Inter_NoticeHasBeenGuildMaster::dispatch_sig(CUser* user,
                                                 char* payload,
                                                 int payload_size) {
    if (!payload ||
        payload_size !=
            static_cast<int>(sizeof(Packet_Guild_Notice_Has_Been_Master))) {
        return 0;
    }
    const Packet_Guild_Notice_Has_Been_Master& notice =
        *reinterpret_cast<const Packet_Guild_Notice_Has_Been_Master*>(payload);
    if (notice.header.type != 0x043eu ||
        notice.header.size != sizeof(notice) ||
        !IsTargetGuildUser(
            user,
            notice.target_user_uid,
            notice.target_charac_no,
            0x23da,
            "virtual int Inter_NoticeHasBeenGuildMaster::dispatch_sig(CUser*, char*, int)")) {
        return 0;
    }

    PacketGuard reply;
    if (!oldsrv::guild_membership_wire::PutNotificationHeader(
            reply, ENUM_NOTIPACKET_HAS_BEEN_GUILD_MASTER) ||
        !oldsrv::guild_membership_wire::Finalize(reply)) {
        return 0;
    }
    user->Send(reply);
    return 0;
}

// IDA_EA: 0x84EDA9C / 0x84FA0B0 / 0x84FA0E0
Inter_NoticeHasBeenGuildMaster::Inter_NoticeHasBeenGuildMaster()
    : ISigDispatcher() {}
Inter_NoticeHasBeenGuildMaster::~Inter_NoticeHasBeenGuildMaster() {}

// IDA_EA: 0x84CC650
// IDA_NAME: _ZN29Inter_GuildNoticeGuildMessage12dispatch_sigEP5CUserPci
int Inter_GuildNoticeGuildMessage::dispatch_sig(CUser* user,
                                                char* payload,
                                                int payload_size) {
    if (!payload ||
        payload_size != static_cast<int>(sizeof(Packet_Guild_Notice_Message))) {
        return 0;
    }
    const Packet_Guild_Notice_Message& notice =
        *reinterpret_cast<const Packet_Guild_Notice_Message*>(payload);
    if (notice.header.type != 0x042du ||
        notice.header.size != sizeof(notice) ||
        !IsTargetGuildUser(
            user,
            notice.target_user_uid,
            notice.target_charac_no,
            0,
            "virtual int Inter_GuildNoticeGuildMessage::dispatch_sig(CUser*, char*, int)") ||
        oldsrv::guild_membership_wire::BoundedTextLength(
            notice.message, sizeof(notice.message), false) < 0) {
        return 0;
    }

    PacketGuard reply;
    if (!oldsrv::guild_membership_wire::PutNotificationHeader(
            reply, ENUM_NOTIPACKET_GUILD_MESSAGE_TO_GUILD_MEMBER) ||
        !oldsrv::guild_membership_wire::PutLengthPrefixedText(
            reply, notice.message, sizeof(notice.message), false) ||
        !oldsrv::guild_membership_wire::Finalize(reply)) {
        return 0;
    }
    user->Send(reply);
    return 0;
}

// IDA_EA: 0x84ED594 / 0x84F9F78 / 0x84F9FA8
Inter_GuildNoticeGuildMessage::Inter_GuildNoticeGuildMessage()
    : ISigDispatcher() {}
Inter_GuildNoticeGuildMessage::~Inter_GuildNoticeGuildMessage() {}
