#include "old_game/dungeon/instance/packet_dispatcher_res_peer.h"
#include "old_game/dungeon/instance/party_peer_pending_runtime.h"

#include "common/manager/game_manager.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/global_tools.h"
#include "old_game/pvp/battlefield/pvp_assault.h"
#include "old_game/pvp/arena/pvp_room.h"
#include "old_game/pvp/battlefield/war_room.h"
#include "old_game/social/party/party.h"
#include "old_game/social/party/peer_party_protocol.h"
#include "old_game/progression/quest/quest_runtime.h"
#include "old_game/player/core/cuser.h"
#include "old_game/world/region/game_world.h"
#include "old_game/pvp/battlefield/power_war_runtime.h"
#include "old_game/dungeon/raid/raid_packet_dispatchers.h"
#include "old_game/dungeon/raid/raid_party_membership_sync.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/log/format/trace.h"
#include "common/manager/system_time.h"

#include <cstdio>


namespace {

const char kResPeerSignature[] =
    "virtual int DisPatcher_ResPeer::dispatch_sig(CUser*, PacketBuf&)";

int SendResponseError(CUser* user, int response_type, int error) {
    PacketGuard packet;
    (void)user->SendCmdPeerErrorPacket(
        ENUM_CMDPACKET_RESPONSE_PEER,
        static_cast<ENUM_PEER_REQUEST_TYPE>(response_type),
        static_cast<unsigned char>(error),
        packet);
    return 0;
}

void SendAssaultJoinNotice(CUser* target,
                           CUser* responder,
                           uint16_t target_unique_id) {
    peer_party_protocol::PeerResponseNotification notification;
    peer_party_protocol::InitializePeerResponseNotification(&notification);
    notification.peer_unique_id =
        static_cast<uint16_t>(responder->get_unique_id());
    notification.response_type = 0u;
    notification.input_value = target_unique_id;
    PacketGuard packet;
    if (peer_party_protocol::BuildPeerResponseNotification(
            packet, notification)) {
        target->Send(packet);
    }
}

int GetPartyJoinError(int result) {
    if (result == -2) return 19;
    if (result == -1) return 4;
    return 1;
}

int GetAssaultJoinAvailabilityError(CUser* responder, CUser* target) {
    if (CPowerManager::IsPowerWarEventOn()) {
        const int responder_village = responder->getCurCharacVill();
        const int target_village = target->getCurCharacVill();
        if (responder_village == 7 && target_village == 7)
            return responder->getPowerSide() == target->getPowerSide() ? 0 : 19;
        return responder_village != 7 && target_village != 7 ? 0 : 19;
    }

    const int current_second = GlobalData::s_systemTime_.getCurSec();
    const bool target_recent_assault =
        target->GetCurCharacChaosKillTime() + 600 > current_second &&
        expert_job::CAlchemist::GetAssaultPrevent(responder, 0);
    const bool responder_recent_assault =
        responder->GetCurCharacChaosKillTime() + 600 > current_second &&
        expert_job::CAlchemist::GetAssaultPrevent(target, 0);
    CParty* const responder_party = responder->GetParty();
    const bool responder_party_recent_assault =
        responder_party && responder_party->CheckMemberLastTryAssaultTime() &&
        expert_job::CAlchemist::GetAssaultPrevent(target, 0);
    CParty* const target_party = target->GetParty();
    const bool target_party_recent_assault =
        target_party && target_party->CheckMemberLastTryAssaultTime() &&
        expert_job::CAlchemist::GetAssaultPrevent(responder, 0);

    return target_recent_assault || responder_recent_assault ||
                   responder_party_recent_assault || target_party_recent_assault
               ? 250
               : 0;
}

int JoinAssaultParty(CUser* responder,
                     CUser* target,
                     uint16_t target_unique_id) {
    CParty* party = 0;
    if (!responder->CheckInParty() && !target->CheckInParty()) {
        raid::RaidPartyMembershipSync raid_sync;
        if (!raid_sync.PrepareJoin(responder, target))
            return SendResponseError(responder, 0, 19);
        party = G_CGameManager()->GetParty();
        if (!party) return SendResponseError(responder, 0, 4);

        party->create_party(target);
        party->setDungIndex(0);
        party->setDungDiffi(5);
        const int result = party->join_user(responder);
        if (result != 1) {
            // The party was created for this request.  Remove its sole
            // creator through the normal lifecycle instead of destroying a
            // party that may still contain a user.
            if (target->GetParty() == party)
                (void)party->leave_user(
                    target, static_cast<ENUM_PARTY_INFO_TYPE>(2));
            return SendResponseError(responder, 0, GetPartyJoinError(result));
        }
        party->send_party_realtime_info();
        SendAssaultJoinNotice(target, responder, target_unique_id);
        party->send_party_ipinfo();
        G_GameWorld()->send_party_info_to_all(party, 0);
        if (!raid_sync.CommitJoin(party)) {
            CParty* const current = responder->GetParty();
            if (current)
                (void)current->leave_user(
                    responder, static_cast<ENUM_PARTY_INFO_TYPE>(2));
            // Restore the pre-request no-party state of the creator too.
            CParty* const created = target->GetParty();
            if (created && created->get_member_count() == 1)
                (void)created->leave_user(
                    target, static_cast<ENUM_PARTY_INFO_TYPE>(2));
            return SendResponseError(responder, 0, 19);
        }
        return 0;
    }

    if (responder->CheckInParty() && !target->CheckInParty()) {
        party = responder->GetParty();
        if (!party) return SendResponseError(responder, 0, 4);
        if (!party->CanDoPartyActionAssalutState())
            return SendResponseError(responder, 0, 19);

        raid::RaidPartyMembershipSync raid_sync;
        if (!raid_sync.PrepareJoin(target, party->getManager()))
            return SendResponseError(responder, 0, 19);
        const int result = party->join_user(target);
        if (result != 1)
            return SendResponseError(responder, 0, GetPartyJoinError(result));

        party->send_quick_party_matching_result(false, 0);
        party->set_quick_party(false);
        party->send_party_realtime_info();
        SendAssaultJoinNotice(target, responder, target_unique_id);
        party->send_party_ipinfo();
        G_GameWorld()->send_party_info_to_all(party, 2);
        if (!raid_sync.CommitJoin(party)) {
            CParty* const current = target->GetParty();
            if (current)
                (void)current->leave_user(
                    target, static_cast<ENUM_PARTY_INFO_TYPE>(2));
            return SendResponseError(responder, 0, 19);
        }
        return 0;
    }

    if (!responder->CheckInParty() && target->CheckInParty()) {
        party = G_CGameManager()->GetParty(target->GetPartyIndex());
        if (!party) return SendResponseError(responder, 0, 4);
        if (!party->CanDoPartyActionAssalutState())
            return SendResponseError(responder, 0, 19);

        raid::RaidPartyMembershipSync raid_sync;
        if (!raid_sync.PrepareJoin(responder, party->getManager()))
            return SendResponseError(responder, 0, 19);
        const int result = party->join_user(responder);
        if (result != 1)
            return SendResponseError(responder, 0, GetPartyJoinError(result));

        party->send_quick_party_matching_result(false, 0);
        party->set_quick_party(false);
        party->send_party_realtime_info();
        SendAssaultJoinNotice(target, responder, target_unique_id);
        party->send_party_ipinfo();
        G_GameWorld()->send_party_info_to_all(party, 2);
        if (!raid_sync.CommitJoin(party)) {
            CParty* const current = responder->GetParty();
            if (current)
                (void)current->leave_user(
                    responder, static_cast<ENUM_PARTY_INFO_TYPE>(2));
            return SendResponseError(responder, 0, 19);
        }
    }
    return 0;
}

}  // namespace

// IDA_EA: 0x8595510
// IDA_NAME: _ZN18DisPatcher_ResPeerC2Ev
// DEMANGLED: DisPatcher_ResPeer::DisPatcher_ResPeer(void)
DisPatcher_ResPeer::DisPatcher_ResPeer() {}

// IDA_EA: 0x8232EB6
// IDA_NAME: _ZN18DisPatcher_ResPeerD2Ev
// DEMANGLED: DisPatcher_ResPeer::~DisPatcher_ResPeer()
// IDA_EA: 0x8232EE6
// IDA_NAME: _ZN18DisPatcher_ResPeerD0Ev
// DEMANGLED: DisPatcher_ResPeer::~DisPatcher_ResPeer()
DisPatcher_ResPeer::~DisPatcher_ResPeer() {}

// IDA_EA: 0x81F088E
// IDA_NAME: _ZN18DisPatcher_ResPeer12dispatch_sigEP5CUserR9PacketBuf
// DEMANGLED: DisPatcher_ResPeer::dispatch_sig(CUser *,PacketBuf &)
int DisPatcher_ResPeer::dispatch_sig(CUser* user, PacketBuf& packet) {
    if (user->get_state() != 3) return 0;

    {
        const int begin = packet.get_index();
        // is_len_end(n) reports (index + n > length) without moving the
        // cursor; the remaining count is one below the first tripping n.
        int count = 256;
        for (int remaining = 0; remaining <= 256; ++remaining) {
            if (packet.is_len_end(remaining)) {
                count = remaining - 1;
                break;
            }
        }
        char hex[3 * 96 + 1];
        int out = 0;
        for (int i = 0; i < count && i < 96; ++i) {
            out += std::snprintf(hex + out, sizeof(hex) - out, "%02X",
                                 packet.at(begin + i) & 0xFF);
        }
        hex[out] = 0;
        LogManager::logFormat(
            1, "packet_dispatcher_res_peer.cpp",
            "DisPatcher_ResPeer::dispatch_sig", __LINE__,
            "[CN_PROTOCOL][CMD11_BODY] charac=%d body_len=%d body=%s",
            user->getCurCharacNo(), count, hex);
    }

    party_peer_response_policy::Response response;
    if (!party_peer_response_policy::ReadResponse(packet, response))
        return LineFunc(30679, kResPeerSignature, 0, 0);

    const int response_type = static_cast<int>(
        static_cast<int8_t>(response.response_type));
    int previous_type = -1;
    party_peer_response_policy::SessionIdentity original_sender;
    {
        // Synchronize with successful invitation delivery + subtype publish.
        MutexGuard pending_guard(&party_peer_pending_runtime::Lock());
        previous_type = user->GetReceivedRequestType();
        const bool is_matching_response =
            ((previous_type == 5 || previous_type == 7) &&
             (response_type == 5 || response_type == 7)) ||
            ((previous_type == 6 || previous_type == 8) &&
             (response_type == 6 || response_type == 8)) ||
            ((previous_type != 5 && previous_type != 7 &&
              previous_type != 6 && previous_type != 8) &&
             response_type == previous_type);
        if (!is_matching_response) return 0;
        party_peer_response_policy::SessionIdentity receiver_identity;
        const bool receiver_valid =
            party_peer_pending_runtime::Snapshot(user, &receiver_identity);
        if (response.declined) {
            if (!receiver_valid ||
                !party_peer_pending_runtime::Store().ConsumeDecline(
                    receiver_identity, response.target_unique_id,
                    party_peer_pending_runtime::Now(), &original_sender))
                return 0;
        } else if (receiver_valid) {
            party_peer_pending_runtime::Store().ForgetReceiver(receiver_identity);
        }
        user->InitReceivedRequestType();
    }
    if (response.declined) {
        CUser* const target = G_GameWorld()->find_from_world(
            response.target_unique_id);
        party_peer_response_policy::SessionIdentity current_sender;
        if (target && target != user &&
            party_peer_pending_runtime::Snapshot(target, &current_sender) &&
            current_sender == original_sender) {
            // Native HandleCmdResponsePeer@0xB108F1 error 0x85/type0 owns
            // the declined-party message. CMD10 error133/type0 is ignored.
            // The Raid invite/apply dialog carries its own subtype, so a
            // type-10 decline must wear type 10 to close that dialog.
            // No success ACK is invented for the decliner's closed dialog.
            const int decline_type = previous_type == 10 ? 10 : 0;
            target->SendCmdPeerErrorPacket(
                ENUM_CMDPACKET_RESPONSE_PEER,
                static_cast<ENUM_PEER_REQUEST_TYPE>(decline_type),
                static_cast<unsigned char>(party_peer_response_policy::kDeclined));
        }
        return 0;  // A declined invitation must never reach JoinAssaultParty.
    }

    switch (response_type) {
    case 0: {
        CUser* const target = G_GameWorld()->find_from_world(
            response.target_unique_id);
        if (!target) return SendResponseError(user, 0, 3);
        if (target == user || target->getCurCharacNo() == user->getCurCharacNo())
            return 0;
        if (user->get_state() == 5 || target->get_state() == 5) return 0;

        const int assault_error =
            pvp_assault::GetInstanceAssaultMgr()->check_party_teleport_user(
                0, user, target, false);
        if (assault_error > 0)
            return SendResponseError(user, 0, assault_error);
        if (target->get_state() != 3) return SendResponseError(user, 0, 19);
        if (user->CheckInParty() && target->CheckInParty())
            return SendResponseError(user, 0, 18);
        if (user->isCompetitionMercenary() || target->isCompetitionMercenary()) {
            return user->SendCmdPeerErrorPacket(
                ENUM_CMDPACKET_RESPONSE_PEER,
                static_cast<ENUM_PEER_REQUEST_TYPE>(0), 234);
        }
        const int availability_error = GetAssaultJoinAvailabilityError(
            user, target);
        if (availability_error == 19)
            return SendResponseError(user, 0, availability_error);
        if (availability_error == 250) {
            return user->SendCmdPeerErrorPacket(
                ENUM_CMDPACKET_RESPONSE_PEER,
                static_cast<ENUM_PEER_REQUEST_TYPE>(0), 250);
        }
        return JoinAssaultParty(user, target, response.target_unique_id);
    }

    case 1: {
        if (user->CheckInTrade()) return 0;

        CUser* const target = G_GameWorld()->find_from_world(
            response.target_unique_id);
        int error = -1;
        if (!target) {
            error = 3;
        } else if (target->CheckInTrade()) {
            error = 18;
        } else if (user->get_state() != target->get_state()) {
            error = 19;
        }
        if (error != -1) return SendResponseError(user, 1, error);

        const int assault_error =
            pvp_assault::GetInstanceAssaultMgr()->check_party_teleport_user(
                0, user, target, false);
        if (assault_error > 0)
            return SendResponseError(user, 1, assault_error);

        CTradeSpace* const trade_space = G_CGameManager()->GetTradeSpace();
        if (!trade_space) return SendResponseError(user, 1, 1);

        trade_space->set_traders(target, user);
        peer_party_protocol::PeerResponseNotification notification;
        peer_party_protocol::InitializePeerResponseNotification(&notification);
        notification.peer_unique_id =
            static_cast<uint16_t>(user->get_unique_id());
        notification.response_type = 1u;
        notification.input_value = response.input_value;
        notification.type1_reliability =
            static_cast<uint8_t>(user->GetReliablePerson());
        notification.type1_create_time =
            static_cast<uint32_t>(user->getCurCharacCreateTime());
        PacketGuard output;
        if (!peer_party_protocol::BuildPeerResponseNotification(
                output, notification)) {
            return 0;
        }
        target->Send(output);

        output.clear();
        output.put_header(1, ENUM_CMDPACKET_RESPONSE_PEER);
        output.put_byte(1);
        output.put_short(response.target_unique_id);
        output.put_byte(1);
        output.put_byte(target->GetReliablePerson());
        output.finalize(true);
        user->Send(output);
        return 0;
    }

    case 2: {
        CUser* const target = G_GameWorld()->find_from_world(
            response.target_unique_id);
        if (!target) return SendResponseError(user, 2, 3);

        const int assault_error =
            pvp_assault::GetInstanceAssaultMgr()->check_party_teleport_user(
                0, user, target, false);
        if (assault_error > 0)
            return SendResponseError(user, 2, assault_error);

        PvP_Room* const room = G_CGameManager()->GetPvp(
            target->GetPvpIndex(), user, 0);
        if (!room) return SendResponseError(user, 2, 19);

        int seat = 0;
        const int result = room->join_room(
            user, seat, G_GameWorld()->IsSameTeamChannelJoin());
        if (result > 0) return SendResponseError(user, 2, result);

        G_CGameManager()->CheckOutParty(user, false);
        PacketGuard output;
        if (room->make_seat_info(reinterpret_cast<char*>(&output), seat) == 1) {
            G_GameWorld()->send_all(output);
        }
        G_GameWorld()->goto_pvp(user);
        return 0;
    }

    case 3: {
        CUser* const target = G_GameWorld()->find_from_world(
            response.target_unique_id);
        if (!target) return SendResponseError(user, 3, 3);

        const int assault_error =
            pvp_assault::GetInstanceAssaultMgr()->check_party_teleport_user(
                0, user, target, false);
        if (assault_error > 0)
            return SendResponseError(user, 3, assault_error);

        WarRoom* const room = G_CGameManager()->GetWarRoom(
            target->GetWarRoomIndex());
        if (!room) return SendResponseError(user, 3, 19);

        int slot = 0;
        int result = room->IsJoinable(user);
        if (result <= 0) result = room->Join(user, slot);
        if (result > 0) return SendResponseError(user, 3, result);

        G_CGameManager()->CheckOutParty(user, false);
        // WarRoom::Join already prepared/finalized and broadcast the NOTI89
        // seat record before committing membership.
        G_GameWorld()->goto_warroom(user);
        if (room->GetWaiterCount() > 2 && !room->GetState()) room->Start();
        return 0;
    }

    case 5:
    case 7: {
        CUser* const target = G_GameWorld()->find_from_world(
            response.target_unique_id);
        if (!target) {
            return user->SendCmdPeerErrorPacket(
                ENUM_CMDPACKET_RESPONSE_PEER,
                static_cast<ENUM_PEER_REQUEST_TYPE>(response_type), 3);
        }
        const int assault_error =
            pvp_assault::GetInstanceAssaultMgr()->check_party_teleport_user(
                0, user, target, false);
        if (assault_error > 0) {
            return user->SendCmdPeerErrorPacket(
                ENUM_CMDPACKET_RESPONSE_PEER,
                static_cast<ENUM_PEER_REQUEST_TYPE>(response_type),
                static_cast<unsigned char>(assault_error));
        }
        if (user->GetCurCharacExpertJobType() != 1) {
            return user->SendCmdPeerErrorPacket(
                ENUM_CMDPACKET_RESPONSE_PEER,
                static_cast<ENUM_PEER_REQUEST_TYPE>(response_type), 23);
        }
        PacketGuard output;
        GlobalData::s_ExpertJobMgr->OnResponsePeer(
            user,
            target,
            user,
            target,
            response.input_value,
            static_cast<ENUM_PEER_REQUEST_TYPE>(response_type),
            output);
        return 0;
    }

    case 6:
    case 8: {
        CUser* const target = G_GameWorld()->find_from_world(
            response.target_unique_id);
        if (!target) {
            return user->SendCmdPeerErrorPacket(
                ENUM_CMDPACKET_RESPONSE_PEER,
                static_cast<ENUM_PEER_REQUEST_TYPE>(response_type), 3);
        }
        const int assault_error =
            pvp_assault::GetInstanceAssaultMgr()->check_party_teleport_user(
                0, user, target, false);
        if (assault_error > 0) {
            return user->SendCmdPeerErrorPacket(
                ENUM_CMDPACKET_RESPONSE_PEER,
                static_cast<ENUM_PEER_REQUEST_TYPE>(response_type),
                static_cast<unsigned char>(assault_error));
        }
        if (target->GetCurCharacExpertJobType() != 1) {
            return user->SendCmdPeerErrorPacket(
                ENUM_CMDPACKET_RESPONSE_PEER,
                static_cast<ENUM_PEER_REQUEST_TYPE>(response_type), 23);
        }
        PacketGuard output;
        GlobalData::s_ExpertJobMgr->OnResponsePeer(
            user,
            target,
            target,
            user,
            response.input_value,
            static_cast<ENUM_PEER_REQUEST_TYPE>(response_type),
            output);
        return 0;
    }

    case 10: {
        // Raid assault-party invite/apply accepted: attach the guest side
        // (with its ordinary party) to the formation of the Raid side.
        CUser* const target = G_GameWorld()->find_from_world(
            response.target_unique_id);
        if (!target) return SendResponseError(user, 10, 3);
        if (target == user || target->getCurCharacNo() == user->getCurCharacNo())
            return 0;
        if (target->get_state() != 3) return SendResponseError(user, 10, 19);

        const int link_error = raid::AcceptRaidPeerLink(user, target);
        if (link_error != 0) return SendResponseError(user, 10, link_error);

        // Close the original sender's pending dialog; the formation change
        // itself reaches both clients through the Raid UPDATE_MEMBERS
        // channel broadcast inside AcceptRaidPeerLink.
        peer_party_protocol::PeerResponseNotification notification;
        peer_party_protocol::InitializePeerResponseNotification(&notification);
        notification.peer_unique_id =
            static_cast<uint16_t>(user->get_unique_id());
        notification.response_type = 10u;
        notification.input_value = static_cast<uint32_t>(response.input_value);
        PacketGuard accepted;
        if (peer_party_protocol::BuildPeerResponseNotification(
                accepted, notification)) {
            target->Send(accepted);
        }
        return 0;
    }

    default:
        return 0;
    }
}

// IDA_EA: 0x8232EA2
// IDA_NAME: _ZN18DisPatcher_ResPeer4readER9PacketBufR8MSG_BASE
int DisPatcher_ResPeer::read(PacketBuf& packet, MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

// IDA_EA: 0x8232EAC
// IDA_NAME: _ZN18DisPatcher_ResPeer7processEP5CUserR8MSG_BASER9ParamBase
int DisPatcher_ResPeer::process(CUser* user,
                                 MSG_BASE& message,
                                 ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}
