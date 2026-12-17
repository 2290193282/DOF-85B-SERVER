#include "old_game/social/guild/packet_dispatcher_break_guild.h"

#include <map>
#include <stdint.h>

#include "common/manager/global_data.h"
#include "infra/security/policy/secu_protection_field_abi.h"
#include "old_game/player/core/cuser.h"
#include "old_game/pvp/battlefield/power_war_runtime.h"
#include "old_game/social/guild/break_guild_notification_protocol.h"
#include "old_game/social/guild/guild_membership_wire.h"
#include "old_game/social/guild/guild_server_proxy_abi.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/network/packet/server_dispatch_packets.h"

namespace break_guild_request {
namespace {

struct Pending {
  int uid;
  unsigned int account;
  unsigned int unique;
  unsigned int character;
  unsigned int guild;
  bool break_command;
};

typedef std::map<CUser*, Pending> PendingMap;
PendingMap requests;


bool Owns(CUser* user, const Pending& request) {
  return user && user->get_state() > 2 && user->getCurCharacR() && request.uid == user->GetUID() &&
         request.account == static_cast<unsigned int>(user->get_acc_id()) &&
         request.unique == static_cast<unsigned int>(user->get_unique_id()) &&
         request.character == static_cast<unsigned int>(user->getCurCharacNo());
}


bool SendResult(CUser* user, unsigned int result) {
  PacketGuard ack;
  if (!user || result > 255u ||
      !oldsrv::guild_membership_wire::PutCommandStatus(
          ack, ENUM_CMDPACKET_BREAK_GUILD, result == 0u, static_cast<unsigned char>(result)) ||
      !oldsrv::guild_membership_wire::Finalize(ack))
    return false;
  if (user->Send(ack) != 1)
    return false;
  if (result != 0u) {
    PacketGuard notification;
    if (!break_guild_protocol::BuildNotification(notification, static_cast<int32_t>(result), 0u))
      return false;
    return user->Send(notification) == 1;
  }
  return true;
}


} // namespace


bool IsPending(CUser* user) {
  PendingMap::iterator it = requests.find(user);
  if (it == requests.end())
    return false;
  if (!Owns(user, it->second)) {
    requests.erase(it);
    return false;
  }
  return true;
}


void Detach(CUser* user) {
  requests.erase(user);
}


bool TrackOrdinary(CUser* user) {
  if (!user || IsPending(user))
    return false;
  const Pending pending = {user->GetUID(),
                           static_cast<unsigned int>(user->get_acc_id()),
                           static_cast<unsigned int>(user->get_unique_id()),
                           static_cast<unsigned int>(user->getCurCharacNo()),
                           static_cast<unsigned int>(user->get_charac_guildkey()),
                           false};
  requests[user] = pending;
  return true;
}


bool HandleReply(CUser* user, const Packet_Guild_Reply_Secede& reply) {
  PendingMap::iterator it = requests.find(user);
  if (it == requests.end())
    return false;
  const Pending request = it->second;
  if (!Owns(user, request) || reply.target_user_uid != request.uid ||
      reply.target_charac_no != request.character ||
      (reply.guild_key != request.guild && (reply.result_code == 0u || reply.guild_key != 0u)))
    return false;
  // A pending native request has no retry lease: repeated UI clicks cannot
  // send another destructive request while its DB outcome is outstanding.
  requests.erase(it);
  if (!request.break_command)
    return false;
  const unsigned int current_guild = static_cast<unsigned int>(user->get_charac_guildkey());
  if (current_guild != 0u && current_guild != request.guild)
    return true;
  if (reply.result_code != 0u) {
    SendResult(user, reply.result_code);
    return true;
  }
  // DBMW GuildSecede @08078b8f explicitly permits the self/master route only
  // with one member; it sets expire_flag and removes the guild dependencies.
  // A cached count alone never causes a local or SQL guild deletion here.
  PacketGuard notification;
  if (!break_guild_protocol::BuildNotification(
          notification, 0, static_cast<uint16_t>(user->get_unique_id())))
    return true;
  user->resetGuildDBInfo();
  SendResult(user, 0u);
  user->Send(notification);
  user->send_skill_info();
  user->SendNotiPacket(static_cast<CUser::eSendTarget>(1), ENUM_NOTIPACKET_USERINFO, 1);
  return true;
}


} // namespace break_guild_request


Dispatcher_BreakGuild::Dispatcher_BreakGuild() {
}


Dispatcher_BreakGuild::~Dispatcher_BreakGuild() {
}


int Dispatcher_BreakGuild::dispatch_sig(CUser* user, PacketBuf& packet) {
  // CLIENT_IDA_EVIDENCE: E34870 begins CMD303 and sends no business fields.
  if (!packet.is_business_read_complete() || !user || user->get_state() != 3 ||
      !user->getCurCharacR())
    return 0;
  const unsigned int guild = static_cast<unsigned int>(user->get_charac_guildkey());
  unsigned int error = guild ? 0u : 34u;
  if (!error && !user->IsGuildMaster())
    error = 36u;
  STGuildDBInfoOnly* const info = user->GetGuildDBInfo();
  if (!error && (!info || info->guild_member_count != 1u))
    error = 4u;
  if (!error && (user->getCurCharacVill() == 7 || CPowerManager::IsPowerWarEventOn() ||
                 break_guild_request::IsPending(user)))
    error = 19u;
  if (!error) {
    if (!GlobalData::s_pSecuProtectionField)
      error = 19u;
    else
      error = static_cast<unsigned int>(
          GlobalData::s_pSecuProtectionField->Check(user, static_cast<SECURITY_PROTCTION>(13)));
  }
  CGuildServerProxy* const proxy = GlobalData::s_guild_proxy_mgr
                                       ? GlobalData::s_guild_proxy_mgr->GetServerProxy(
                                             static_cast<ENUM_SERVER_GROUP>(user->GetServerGroup()))
                                       : 0;
  if (!error && !proxy)
    error = 19u;
  if (error) {
    break_guild_request::SendResult(user, error);
    return 0;
  }
  const break_guild_request::Pending pending = {user->GetUID(),
                                                static_cast<unsigned int>(user->get_acc_id()),
                                                static_cast<unsigned int>(user->get_unique_id()),
                                                static_cast<unsigned int>(user->getCurCharacNo()),
                                                guild,
                                                true};
  break_guild_request::requests[user] = pending;
  char empty_name[1] = {0};
  if (proxy->SendRequestGuildSecede(guild, pending.character, 0, empty_name) != 1) {
    break_guild_request::Detach(user);
    break_guild_request::SendResult(user, 19u);
  }
  return 0;
}


int Dispatcher_BreakGuild::read(PacketBuf& packet, MSG_BASE&) {
  return packet.is_business_read_complete() ? 0 : 1;
}


int Dispatcher_BreakGuild::process(CUser*, MSG_BASE&, ParamBase&) {
  return 0;
}
