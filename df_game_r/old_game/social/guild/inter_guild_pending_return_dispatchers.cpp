#include "old_game/social/guild/inter_guild_pending_return_dispatchers.h"

#include <cstring>
#include <stdint.h>

#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "old_game/social/guild/guild_create_wire.h"
#include "old_game/social/guild/guild_create_transaction.h"
#include "old_game/social/guild/guild_membership_wire.h"
#include "old_game/social/guild/guild_server_proxy_abi.h"
#include "old_game/social/guild/packet_dispatcher_break_guild.h"
#include "common/manager/user_history_log_abi.h"
#include "infra/log/format/trace.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_data/PVF/etc/guild_parameter_script.h"
#include "old_game/player/core/cuser.h"
#include "old_game/world/region/game_world.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/network/packet/server_dispatch_packets.h"

namespace {
CGuildServerProxy* GuildProxyFor(CUser* user) {
    return user && GlobalData::s_guild_proxy_mgr
               ? GlobalData::s_guild_proxy_mgr->GetServerProxy(
                     static_cast<ENUM_SERVER_GROUP>(user->GetServerGroup()))
               : 0;
}

void LogCharacterMismatch(const char* function_name,
                          int source_line,
                          const char* text,
                          CUser* user,
                          uint32_t expected_charac_no) {
    LogManager::logFormat(1,
                          "InterDispatcher.cpp",
                          function_name,
                          source_line,
                          text,
                          user->get_charac_no(-1),
                          expected_charac_no);
}

}  // namespace

// IDA_EA: 0x84D2B96
// IDA_NAME: _ZN30Inter_CallGuildInviteToInvited12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_CallGuildInviteToInvited::dispatch_sig(CUser *,char *,int)
int Inter_CallGuildInviteToInvited::dispatch_sig(CUser* user,
                                                 char* payload,
                                                 int payload_size) {
    if (!user || !payload || !user->get_state() ||
        payload_size !=
            static_cast<int>(sizeof(Packet_Guild_Call_Invite_To_Invited))) {
        return 0;
    }

    const Packet_Guild_Call_Invite_To_Invited& reply =
        *reinterpret_cast<const Packet_Guild_Call_Invite_To_Invited*>(payload);
    if (reply.header.type != 0x0435u ||
        reply.header.size != sizeof(reply) ||
        reply.target_user_uid != user->GetUID() ||
        static_cast<uint32_t>(user->get_charac_no(-1)) !=
        reply.target_charac_no) {
        LogCharacterMismatch(
            "virtual int Inter_CallGuildInviteToInvited::dispatch_sig(CUser*, char*, int)",
            0x337b,
            "MEMBER : Inter_CallGuildInviteToInvited::dispatch_sig() : pUser->get_charac_no(%d) != recv->m_uCharID(%d)",
            user,
            reply.target_charac_no);
        return 0;
    }

    if (oldsrv::guild_membership_wire::BoundedTextLength(
            reply.guild_name, sizeof(reply.guild_name), false) < 0 ||
        oldsrv::guild_membership_wire::BoundedTextLength(
            reply.inviter_name, sizeof(reply.inviter_name), false) < 0) {
        return 0;
    }

    if (user->alonePlay_Mode()) {
        CGuildServerProxy* const proxy = GuildProxyFor(user);
        if (proxy) {
            proxy->SendReplyGuildInvite(
                static_cast<unsigned int>(user->getCurCharacNo()), 2u);
        }
        return 0;
    }

    if (user->GetGameOptionRef() &&
        user->GetGameOptionRef()->get_etc_option(0x1e) != 0) {
        CGuildServerProxy* const proxy = GuildProxyFor(user);
        if (proxy) {
            proxy->SendReplyGuildInvite(
                static_cast<unsigned int>(user->getCurCharacNo()), 3u);
        }
        return 0;
    }

    PacketGuard packet;
    if (!oldsrv::guild_membership_wire::PutNotificationHeader(
            packet, ENUM_NOTIPACKET_CALL_GUILD_INVITE_TO_INVITED) ||
        !oldsrv::guild_membership_wire::PutLengthPrefixedText(
            packet, reply.guild_name, sizeof(reply.guild_name), false) ||
        !oldsrv::guild_membership_wire::PutLengthPrefixedText(
            packet, reply.inviter_name, sizeof(reply.inviter_name), false) ||
        !oldsrv::guild_membership_wire::Finalize(packet)) {
        return 0;
    }
    user->Send(packet);
    return 0;
}

// IDA_EA: 0x84ED984 / 0x84F9396 / 0x84F93C6
Inter_CallGuildInviteToInvited::Inter_CallGuildInviteToInvited()
    : ISigDispatcher() {}
Inter_CallGuildInviteToInvited::~Inter_CallGuildInviteToInvited() {}

// IDA_EA: 0x84C9768
// IDA_NAME: _ZN22Inter_ReplyGuildSecede12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_ReplyGuildSecede::dispatch_sig(CUser *,char *,int)


int Inter_ReplyGuildSecede::dispatch_sig(CUser* user, char* payload, int payload_size) {
  if (!user || !payload || !user->get_state() ||
      payload_size != static_cast<int>(sizeof(Packet_Guild_Reply_Secede))) {
    return 0;
  }

  const Packet_Guild_Reply_Secede& reply =
      *reinterpret_cast<const Packet_Guild_Reply_Secede*>(payload);
  if (reply.header.type != 0x0439u || reply.header.size != sizeof(reply) ||
      reply.target_user_uid != user->GetUID() ||
      static_cast<uint32_t>(user->get_charac_no(-1)) != reply.target_charac_no) {
    LogCharacterMismatch(
        "virtual int Inter_ReplyGuildSecede::dispatch_sig(CUser*, char*, int)",
        0x236b,
        "Inter_ReplyGuildSecede::dispatch_sig() : pUser->get_charac_no(%d) != recv->m_uCharID(%d)",
        user,
        reply.target_charac_no);
    return 0;
  }

  if (reply.result_code > 0xffu ||
      (reply.result_code == 0u && (reply.member_index == 0u ||
                                   oldsrv::guild_membership_wire::BoundedTextLength(
                                       reply.guild_name, sizeof(reply.guild_name), false) < 0 ||
                                   oldsrv::guild_membership_wire::BoundedTextLength(
                                       reply.charac_name, sizeof(reply.charac_name), false) < 0))) {
    return 0;
  }

  if (break_guild_request::HandleReply(user, reply)) {
    return 0;
  }

  PacketGuard packet;
  const bool success = reply.result_code == 0u;
  if (!oldsrv::guild_membership_wire::PutCommandStatus(
          packet,
          ENUM_CMDPACKET_REQ_GUILD_SECEDE,
          success,
          static_cast<unsigned char>(reply.result_code)) ||
      (success && (packet.put_byte(reply.guild_member_grade) == 0 ||
                   !oldsrv::guild_membership_wire::PutLengthPrefixedText(
                       packet, reply.guild_name, sizeof(reply.guild_name), false) ||
                   !oldsrv::guild_membership_wire::PutLengthPrefixedText(
                       packet, reply.charac_name, sizeof(reply.charac_name), false))) ||
      !oldsrv::guild_membership_wire::Finalize(packet)) {
    return 0;
  }

  if (success) {
    CUser_history_log(user)->GuildOut(reply.guild_key,
                                      reply.guild_name,
                                      reply.target_charac_no,
                                      static_cast<char>(reply.guild_member_grade),
                                      static_cast<unsigned short>(reply.member_index - 1u));
  }
  if (user->Send(packet) != 1) {
    return 0;
  }

  // The original resends every lock list for both result branches.
  user->getCurCharacInvenR()->SendItemLockListInven();
  user->getCurCharacInvenR()->SendItemLockListAvatar();
  user->getCurCharacCargoR()->SendItemLockList();
  user->getCurCharacInvenR()->SendItemLockListCreature();
  return 0;
}


// IDA_EA: 0x84EDA48 / 0x84FA19A / 0x84FA1CA
Inter_ReplyGuildSecede::Inter_ReplyGuildSecede() : ISigDispatcher() {}
Inter_ReplyGuildSecede::~Inter_ReplyGuildSecede() {}

// IDA_EA: 0x84D368A
// IDA_NAME: _ZN22Inter_ReplyGuildCreate12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_ReplyGuildCreate::dispatch_sig(CUser *,char *,int)
int Inter_ReplyGuildCreate::dispatch_sig(CUser* user,
                                         char* payload,
                                         int payload_size) {
    if (!user || !payload ||
        payload_size != static_cast<int>(sizeof(Packet_Guild_Create_Reply))) {
        return 0;
    }

    const Packet_Guild_Create_Reply& reply =
        *reinterpret_cast<const Packet_Guild_Create_Reply*>(payload);
    if (reply.header.type != 0x043Fu ||
        reply.header.size != sizeof(Packet_Guild_Create_Reply)) {
        return 0;
    }
    if (reply.result_code < 0 || reply.result_code > 0xff) {
        return 0;
    }
    if (reply.result_code == 0) {
        const char* const guild_name_end = static_cast<const char*>(
            std::memchr(reply.guild_name, 0, sizeof(reply.guild_name)));
        if (!guild_name_end || guild_name_end == reply.guild_name) {
            return 0;
        }
    }

    oldsrv::guild_create_transaction::GuildCreatePublicationGuard
        publication;

    // Record the typed result against the original route/owner before any
    // live-session gate.  A selecting, disconnected, or recycled UID must not
    // strand the debit or authorize effects on the new occupant.
    if (oldsrv::guild_create_transaction::ObserveServerReply(
            237,
            reply.target_user_uid,
            payload,
            payload_size) !=
        oldsrv::guild_create_transaction::GUILD_CREATE_OBSERVATION_MATCHED) {
        return 0;
    }
    if (!oldsrv::guild_create_transaction::IsReplyRouteTracked(
            reply.target_user_uid) ||
        !oldsrv::guild_create_transaction::IsReplyRouteOwnedByUser(
            user, reply.target_user_uid, reply.target_charac_no)) {
        return 0;
    }

    if (user->get_state() <= 2) {
        LogManager::logFormat(
            1,
            "InterDispatcher.cpp",
            "virtual int Inter_ReplyGuildCreate::dispatch_sig(CUser*, char*, int)",
            0x3464,
            "GUILD : Inter_ReplyGuildCreate:: recv->m_uCharID(%d)",
            reply.target_charac_no);
        return 0;
    }

    if (reply.target_user_uid != user->GetUID() ||
        static_cast<uint32_t>(user->get_charac_no(-1)) !=
        reply.target_charac_no) {
        LogCharacterMismatch(
            "virtual int Inter_ReplyGuildCreate::dispatch_sig(CUser*, char*, int)",
            0x346a,
            "GUILD : Inter_ReplyGuildCreate:: : pUser->get_charac_no(%d) != recv->m_uCharID(%d)",
            user,
            reply.target_charac_no);
        return 0;
    }

    oldsrv::guild_create_transaction::GuildCreateTransactionView
        transaction_view;
    if (!oldsrv::guild_create_transaction::GetTransactionView(
            user, &transaction_view) ||
        transaction_view.command_result_delivered ||
        transaction_view.state ==
            oldsrv::guild_create_transaction::
                GUILD_CREATE_TRANSACTION_CONFLICT) {
        // A non-zero authoritative key outranks a contradictory late failure.
        // Keep the transaction for explicit reconciliation and do not publish
        // a false failure or refund.
        return 0;
    }

    PacketGuard packet;
    if (!oldsrv::guild_create_wire::PutCommandStatus(
            packet,
            ENUM_CMDPACKET_CALL_GUILD_CREATE_RIGHT,
            reply.result_code == 0u,
            static_cast<unsigned char>(reply.result_code)) ||
        !oldsrv::guild_create_wire::Finalize(packet)) {
        return 0;
    }

    // Build and finalize the complete CMD68 result before applying the
    // authoritative refund/result effects.  Packet capacity/finalization
    // failure therefore cannot mutate inventory without a valid response
    // frame.  Success history is deferred to 0x040C, which owns the
    // authoritative non-zero guild key.
    if (reply.result_code != 0) {
        // The journal owns the refund claim and keeps any amount rejected by
        // the character money cap in refund_remaining for login/periodic retry.
        oldsrv::guild_create_transaction::Reconcile(user);
    }
    const bool command_result_sent = user->Send(packet) == 1;
    if (command_result_sent) {
        oldsrv::guild_create_transaction::MarkCommandResultDelivered(
            user, reply.target_charac_no);
    }

    if (reply.result_code != 0) {
        return 0;
    }

    // Signal 237 owns the create command result but has no guild-key field.
    // The authoritative 0x040c -> Inter 98 notification is the sole NOTI71
    // owner.  Keeping the result path response-only prevents 0x040b/0x040c/
    // 0x043f queue order from displaying the create confirmation twice.

    STGuildProxy guild_proxy;
    guild_proxy.guild_name[sizeof(guild_proxy.guild_name) - 1u] = '\0';
    std::memcpy(guild_proxy.guild_name,
                reply.guild_name,
                sizeof(guild_proxy.guild_name) - 1u);
    guild_proxy.guild_level = 0;
    guild_proxy.power_side = 0;
    user->SetGuildInfoProxy(guild_proxy);

    packet.clear();
    if (packet.put_header(0, ENUM_NOTIPACKET_USERINFO) == 0 ||
        packet.put_byte(0) == 0 || packet.put_short(1) == 0) {
        return 0;
    }
    user->make_basic_info(packet, 0);
    if (!oldsrv::guild_create_wire::Finalize(packet) ||
        !command_result_sent || !G_GameWorld()) {
        return 0;
    }
    G_GameWorld()->send_all(packet, user);
    return 0;
}

// IDA_EA: 0x84EDAF0 / 0x84F90D8 / 0x84F9108
Inter_ReplyGuildCreate::Inter_ReplyGuildCreate() : ISigDispatcher() {}
Inter_ReplyGuildCreate::~Inter_ReplyGuildCreate() {}
