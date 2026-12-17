#include "old_game/dungeon/instance/packet_dispatcher_req_peer.h"
#include "old_game/dungeon/instance/party_peer_pending_runtime.h"

#include "common/manager/global_data.h"
#include "common/manager/global_tools.h"
#include "common/manager/gm_accounts_abi.h"
#include "infra/security/policy/secu_protection_field_abi.h"
#include "infra/security/policy/service_restrict_manager_abi.h"
#include "old_game/pvp/battlefield/pvp_assault.h"
#include "old_game/pvp/arena/pvp_room.h"
#include "old_game/pvp/battlefield/war_room.h"
#include "old_game/social/party/party.h"
#include "old_game/social/party/peer_party_protocol.h"
#include "old_game/economy/mail/mail_trade_runtime.h"
#include "old_game/progression/quest/quest_runtime.h"
#include "old_game/player/core/cuser.h"
#include "old_game/world/region/game_world.h"
#include "old_game/world/region/client_object_owner_state.h"
#include "old_game/pvp/battlefield/power_war_runtime.h"
#include "old_game/dungeon/raid/raid_packet_dispatchers.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/log/format/trace.h"
#include "common/manager/system_time.h"

#include <cstdio>


namespace {

const char kReqPeerSignature[] =
    "virtual int DisPatcher_ReqPeer::dispatch_sig(CUser*, PacketBuf&)";

int ProbeRemainingLength(PacketBuf& packet) {
    // PacketBuf::is_len_end(n) reports (index + n > length) without moving the
    // cursor, so the remaining byte count is one below the first tripping n.
    for (int remaining = 0; remaining <= 256; ++remaining) {
        if (packet.is_len_end(remaining)) {
            return remaining - 1;
        }
    }
    return 256;
}

void DumpPeerRequestBody(CUser* user, const char* stage, PacketBuf& packet) {
    const int begin = packet.get_index();
    const int count = ProbeRemainingLength(packet);
    char hex[3 * 96 + 1];
    int out = 0;
    for (int i = 0; i < count && i < 96; ++i) {
        out += std::snprintf(hex + out, sizeof(hex) - out, "%02X",
                             packet.at(begin + i) & 0xFF);
    }
    hex[out] = 0;
    LogManager::logFormat(
        1, "packet_dispatcher_req_peer.cpp",
        "DisPatcher_ReqPeer::dispatch_sig", __LINE__,
        "[CN_PROTOCOL][CMD10_BODY] stage=%s charac=%d body_len=%d body=%s",
        stage, user->getCurCharacNo(), count, hex);
}

int SendPeerError(CUser* user, uint8_t request_type, int error) {
    return user->SendCmdPeerErrorPacket(
        ENUM_CMDPACKET_REQUEST_PEER,
        static_cast<ENUM_PEER_REQUEST_TYPE>(request_type),
        static_cast<unsigned char>(error));
}

int SendPeerRequest(CUser* requester,
                    CUser* target,
                    uint8_t request_type,
    int payload) {
    peer_party_protocol::PeerRequestNotification notification;
    peer_party_protocol::InitializePeerRequestNotification(&notification);
    notification.requester_unique_id =
        static_cast<uint16_t>(requester->get_unique_id());
    notification.request_type = request_type;
    notification.input_value = static_cast<uint32_t>(payload);
    PacketGuard packet;
    return peer_party_protocol::BuildPeerRequestNotification(
               packet, notification)
               ? target->Send(packet)
               : 0;
}

int GetTargetOption(uint8_t request_type) {
    switch (request_type) {
    case 0:
        return 6;
    case 1:
        return 31;
    case 2:
        return 7;
    case 3:
        return 8;
    default:
        return 36;
    }
}

bool IsPowerWarLocationCompatible(CUser* requester, CUser* target) {
    if (!CPowerManager::IsPowerWarEventOn()) return true;

    const int requester_village = requester->getCurCharacVill();
    const int target_village = target->getCurCharacVill();
    if (requester_village == 7 && target_village == 7)
        return requester->getPowerSide() == target->getPowerSide();
    return requester_village != 7 && target_village != 7;
}

bool IsAssaultTryAvailable(CUser* requester, CUser* target) {
    const int current_second = GlobalData::s_systemTime_.getCurSec();
    CParty* const requester_party = requester->GetParty();
    CParty* const target_party = target->GetParty();

    const bool target_side_available =
        !expert_job::CAlchemist::GetAssaultPrevent(requester, 0) ||
        (target->GetCurCharacChaosKillTime() + 600 <= current_second &&
         (!target_party || !target_party->CheckMemberLastTryAssaultTime()));

    const bool requester_side_available =
        requester->GetCurCharacChaosKillTime() + 600 <= current_second ||
        (!expert_job::CAlchemist::GetAssaultPrevent(target, 0) &&
         (!requester_party ||
          !requester_party->CheckMemberLastTryAssaultTime() ||
          !expert_job::CAlchemist::GetAssaultPrevent(target, 0)));

    return CPowerManager::IsPowerWarEventOn() ||
           (target_side_available && requester_side_available);
}

bool SendAssaultPeerRequest(CUser* requester,
                            CUser* target,
                            int input_value,
                            uint16_t extension,
                            int requester_nat_type,
                            int target_nat_type) {
    if (requester->get_state() == 5 || !requester_nat_type) {
        SendPeerError(requester, 0, 19);
        return false;
    }
    if (target->isBlackUser(requester->get_charac_no(-1))) {
        SendPeerError(requester, 0, 77);
        return false;
    }
    if (requester->isCompetitionMercenary()) {
        SendPeerError(requester, 0, 234);
        return false;
    }
    if (target->isCompetitionMercenary()) {
        SendPeerError(requester, 0, 190);
        return false;
    }
    if (private_store::GetInstancePrivateStoreMgr()->IsBusyPrivateStore(target)) {
        SendPeerError(requester, 0, 61);
        return false;
    }
    if (target->IsCurCharacGhost()) {
        SendPeerError(requester, 0, 19);
        return false;
    }
    if (target->get_state() == 5 || !target_nat_type) {
        SendPeerError(requester, 0, 3);
        return false;
    }
    if (!IsPowerWarLocationCompatible(requester, target)) {
        SendPeerError(requester, 0, 19);
        return false;
    }

    CParty* const party = requester->GetParty();
    if (party && (party->get_member_count() > 3 ||
                  !party->CanDoPartyActionAssalutState())) {
        SendPeerError(requester, 0, 19);
        return false;
    }
    if (requester->CheckInParty() && target->CheckInParty()) {
        SendPeerError(requester, 0, 18);
        return false;
    }
    if (!IsAssaultTryAvailable(requester, target)) {
        SendPeerError(requester, 0, 250);
        return false;
    }

    peer_party_protocol::PeerRequestNotification notification;
    peer_party_protocol::InitializePeerRequestNotification(&notification);
    notification.requester_unique_id =
        static_cast<uint16_t>(requester->get_unique_id());
    notification.request_type = 0u;
    notification.input_value = static_cast<uint32_t>(input_value);
    notification.type0_or_10_value0 = static_cast<uint16_t>(
        requester->getCurCharacTotalMaxFatigue() -
        requester->getCurCharacTotalFatigue());
    notification.type0_or_10_value1 =
        static_cast<uint16_t>(requester->getCurCharacStamina());
    notification.type0_or_10_value2 = extension;
    PacketGuard packet;
    if (!peer_party_protocol::BuildPeerRequestNotification(packet, notification))
        return false;

    party_peer_response_policy::SessionIdentity sender_identity;
    party_peer_response_policy::SessionIdentity receiver_identity;
    if (!party_peer_pending_runtime::Snapshot(requester, &sender_identity) ||
        !party_peer_pending_runtime::Snapshot(target, &receiver_identity)) {
        SendPeerError(requester, 0, 19);
        return false;
    }
    // Publish sender identity and received subtype as one critical section
    // after successful delivery. A fast rejection cannot race registration.
    MutexGuard pending_guard(&party_peer_pending_runtime::Lock());
    party_peer_response_policy::PendingInvitations& pending =
        party_peer_pending_runtime::Store();
    const uint32_t now = party_peer_pending_runtime::Now();
    if (!pending.CanRecord(receiver_identity, now)) {
        SendPeerError(requester, 0, 19);
        return false;
    }
    if (target->Send(packet) == 0) return false;
    if (!pending.RecordSent(sender_identity, receiver_identity, now)) return false;
    target->SetReceivedRequestType(0);
    return true;
}

bool BuildRaidPeerRequesterInfo(CUser* requester, PacketGuard& packet) {
    // HandleNotiRequestPeer@B67F00 looks up the sender with 12C5FD0 and
    // silently returns if unknown. Private Raid decks intentionally omit
    // unrelated actors from their ordinary login/area broadcasts. Seed only
    // this request's public character metadata, not NOTI23/24 position data:
    // USERINFO mode 0 creates the UID owner at D834E0 -> D7EFE0.
    return requester && requester->IsCurCharacVisible() && packet.get() &&
           packet.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                             ENUM_NOTIPACKET_USERINFO) == 1 &&
           packet.put_byte(0) == 1 && packet.put_short(1) == 1 &&
           requester->make_basic_info(packet, 0) == 1 &&
           packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           packet.finalize(true) != 0 && packet.is_finallized() &&
           packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

// Raid assault-party invite/apply (subtype 10) carries no fatigue/stamina
// probe; the three client extension values from the request tail are
// forwarded verbatim so the invite dialog sees the bytes it sent.
bool SendRaidPeerRequest(CUser* requester,
                         CUser* target,
                         int input_value,
                         uint16_t extension0,
                         uint16_t extension1,
                         uint16_t extension2) {
    if (!requester || !target || requester == target) return false;
    peer_party_protocol::PeerRequestNotification notification;
    peer_party_protocol::InitializePeerRequestNotification(&notification);
    notification.requester_unique_id =
        static_cast<uint16_t>(requester->get_unique_id());
    notification.request_type = 10u;
    notification.input_value = static_cast<uint32_t>(input_value);
    notification.type0_or_10_value0 = extension0;
    notification.type0_or_10_value1 = extension1;
    notification.type0_or_10_value2 = extension2;
    PacketGuard packet;
    if (!peer_party_protocol::BuildPeerRequestNotification(packet, notification))
        return false;

    party_peer_response_policy::SessionIdentity sender_identity;
    party_peer_response_policy::SessionIdentity receiver_identity;
    if (!party_peer_pending_runtime::Snapshot(requester, &sender_identity) ||
        !party_peer_pending_runtime::Snapshot(target, &receiver_identity)) {
        SendPeerError(requester, 10, 19);
        return false;
    }
    const uint16_t requester_uid =
        static_cast<uint16_t>(requester->get_unique_id());
    const bool seed_owner = !village_object::SnapshotClientObjectOwnerState(
        target).IsEstablished(requester_uid);
    // Serialize before the pending lock: make_basic_info owns the CUser lock.
    PacketGuard requester_info;
    if (seed_owner && !BuildRaidPeerRequesterInfo(requester, requester_info)) {
        SendPeerError(requester, 10, 19);
        return false;
    }
    // Same delivery/registration critical section as the type-0 producer: a
    // fast accept must never race the pending record or subtype publish.
    MutexGuard pending_guard(&party_peer_pending_runtime::Lock());
    party_peer_response_policy::PendingInvitations& pending =
        party_peer_pending_runtime::Store();
    const uint32_t now = party_peer_pending_runtime::Now();
    if (!pending.CanRecord(receiver_identity, now)) {
        SendPeerError(requester, 10, 19);
        return false;
    }
    if (seed_owner) {
        const int owner_sent = target->Send(requester_info);
        village_object::EstablishDeliveredClientObjectOwners(
            target, &requester_uid, 1u, owner_sent);
        if (owner_sent != 1) {
            SendPeerError(requester, 10, 19);
            return false;
        }
    }
    const int request_sent = target->Send(packet);
    LogManager::logFormat(
        1, "packet_dispatcher_req_peer.cpp", "SendRaidPeerRequest", __LINE__,
        "[RAID_PEER_REQUEST] sender_char=%d receiver_char=%d sender_uid=%u receiver_uid=%u owner_seeded=%d sent=%d",
        requester->getCurCharacNo(), target->getCurCharacNo(),
        static_cast<unsigned>(requester_uid),
        static_cast<unsigned>(static_cast<uint16_t>(target->get_unique_id())),
        seed_owner ? 1 : 0, request_sent);
    if (request_sent == 0) return false;
    if (!pending.RecordSent(sender_identity, receiver_identity, now)) return false;
    target->SetReceivedRequestType(10);
    return true;
}

}  // namespace

// IDA_EA: 0x85954D8
// IDA_NAME: _ZN18DisPatcher_ReqPeerC2Ev
// DEMANGLED: DisPatcher_ReqPeer::DisPatcher_ReqPeer(void)
DisPatcher_ReqPeer::DisPatcher_ReqPeer() {}

// IDA_EA: 0x8232DF2
// IDA_NAME: _ZN18DisPatcher_ReqPeerD2Ev
// DEMANGLED: DisPatcher_ReqPeer::~DisPatcher_ReqPeer()
// IDA_EA: 0x8232E22
// IDA_NAME: _ZN18DisPatcher_ReqPeerD0Ev
// DEMANGLED: DisPatcher_ReqPeer::~DisPatcher_ReqPeer()
DisPatcher_ReqPeer::~DisPatcher_ReqPeer() {}

// IDA_EA: 0x81EED08
// IDA_NAME: _ZN18DisPatcher_ReqPeer12dispatch_sigEP5CUserR9PacketBuf
// DEMANGLED: DisPatcher_ReqPeer::dispatch_sig(CUser *,PacketBuf &)
int DisPatcher_ReqPeer::dispatch_sig(CUser* user, PacketBuf& packet) {
    const int state = user->get_state();
    if (state != 3 && state != 6 && state != 8) return 0;

    PacketGuard output;
    MSG_REQ_TO_PEER request = {};
    DumpPeerRequestBody(user, "entry", packet);
    if (packet.get_short(request.target_unique_id) != 1)
        return LineFunc(29274, kReqPeerSignature, 0, 0);
    if (packet.get_byte(request.request_type) != 1)
        return LineFunc(29275, kReqPeerSignature, 0, 0);
    if (packet.get_int(request.input_value) != 1)
        return LineFunc(29276, kReqPeerSignature, 0, 0);

    // The 140828 type-0 sender appends one required u16; the CN12 type-10
    // sender appends five bytes.  Parse the complete branch before any
    // target lookup or business mutation so a truncated or forged-tail
    // request cannot silently become an extension value of zero.
    uint16_t native_extension = 0;
    if (request.request_type == 0u &&
        packet.get_short(native_extension) != 1) {
        return LineFunc(29276, kReqPeerSignature, 0, 0);
    }
    // The CN12 raid peer request appends a five-byte client extension
    // (u16, u16, u8) that the invite dialog expects echoed back inside the
    // type-10 notification.  Older captures always carried it; a truncated
    // tail still links, with zeroed extensions.
    uint16_t raid_extension0 = 0;
    uint16_t raid_extension1 = 0;
    uint16_t raid_extension2 = 0;
    if (request.request_type == 10u && ProbeRemainingLength(packet) >= 5) {
        uint8_t raid_extension_low = 0;
        if (packet.get_short(raid_extension0) != 1 ||
            packet.get_short(raid_extension1) != 1 ||
            packet.get_byte(raid_extension_low) != 1) {
            return LineFunc(29277, kReqPeerSignature, 0, 0);
        }
        raid_extension2 = raid_extension_low;
    }
    // CN12 raid-channel war-room invites append a client extension tail the
    // 0828 parser never modeled; the prefix fields already carry every value
    // the handlers consume, so log the tail and keep the session instead of
    // dropping the player.
    if (!packet.is_business_read_complete()) {
        DumpPeerRequestBody(user, "trailing-tolerated", packet);
    }
    if (private_store::GetInstancePrivateStoreMgr()->IsBusyPrivateStore(user)) {
        SendPeerError(user, request.request_type, 60);
        return 0;
    }
    if (user->IsBusyDisjointStore()) {
        SendPeerError(user, request.request_type, 191);
        return 0;
    }
    if (user->IsCurCharacGhost() ||
        (G_GameWorld()->IsIntegratedPvPBaseChannel() &&
         request.request_type != 2)) {
        SendPeerError(user, request.request_type, 19);
        return 0;
    }

    CUser* const target = G_GameWorld()->find_from_world(
        request.target_unique_id);
    if (!target) {
        SendPeerError(user, request.request_type, 3);
        return 0;
    }
    if (target->alonePlay_Mode(request)) {
        user->Send_SoloPlay_Reject_NotiPack(
            target->getCurCharacName(), 1, target->get_SoloPlay_msgType(request));
        return 0;
    }

    const int option = GetTargetOption(request.request_type);
    if (option != 36 && target->GetGameOptionRef()->get_etc_option(option)) {
        user->Send_SoloPlay_Reject_NotiPack(
            target->getCurCharacName(), 0, target->get_SoloPlay_msgType(request));
        return 0;
    }
    if (G_GameWorld()->IsIntegratedPvPBaseChannel() &&
        (target->get_state() == 6 || target->get_state() == 7)) {
        SendPeerError(user, request.request_type, 19);
        return 0;
    }
    if (target->IsBusyDisjointStore()) {
        SendPeerError(user, request.request_type, 192);
        return 0;
    }
    // CLIENT_IDA_EVIDENCE: the helper's char argument is this peer request
    // subtype; the helper itself owns the CMD REQUEST_PEER response header.
    if (pvp_assault::GetInstanceAssaultMgr()->check_party_teleport_user(
            static_cast<char>(request.request_type), user, target, true) > 0)
        return 0;

    switch (request.request_type) {
    case 0:
        if (!SendAssaultPeerRequest(user,
                                    target,
                                    request.input_value,
                                    native_extension,
                                    user->network_.get_nat_type(),
                                    target->network_.get_nat_type()))
            return 0;
        // The successful type-0 producer already published its exact pending
        // record and subtype together. Do not resurrect the subtype here if a
        // rapid response consumed it on another dispatch thread.
        return 0;

    case 1: {
        ServiceRestrictManager* const restrict_manager =
            ARAD::Singleton<ServiceRestrictManager>::Get();
        if (restrict_manager->isRestricted(
                user, RestrictCategory::AuthMobile, 6) ||
            restrict_manager->isRestricted(
                target, RestrictCategory::AuthMobile, 6)) {
            SendPeerError(user, 1, 209);
            return 0;
        }
        const int protection = GlobalData::s_pSecuProtectionField->CheckOpposite(
            user, static_cast<SECURITY_PROTCTION>(54), target);
        if (protection) {
            SendPeerError(user, 1, protection);
            return 0;
        }
        if (private_store::GetInstancePrivateStoreMgr()->IsBusyPrivateStore(target)) {
            SendPeerError(user, 1, 61);
            return 0;
        }
        if (target->IsCurCharacGhost()) {
            SendPeerError(user, 1, 19);
            return 0;
        }
        if (target->isBlackUser(user->get_charac_no(-1))) {
            SendPeerError(user, 1, 77);
            return 0;
        }
        if (target->CheckInTrade()) {
            SendPeerError(user, 1, 18);
            return 0;
        }
        if (user->get_state() != target->get_state()) {
            SendPeerError(user, 1, 1);
            return 0;
        }
        peer_party_protocol::PeerRequestNotification notification;
        peer_party_protocol::InitializePeerRequestNotification(&notification);
        notification.requester_unique_id =
            static_cast<uint16_t>(user->get_unique_id());
        notification.request_type = 1u;
        notification.input_value = request.input_value;
        notification.type1_create_time =
            static_cast<uint32_t>(user->getCurCharacCreateTime());
        PacketGuard trade_request;
        if (!peer_party_protocol::BuildPeerRequestNotification(
                trade_request, notification)) {
            return 0;
        }
        target->Send(trade_request);
        break;
    }

    case 2:
        if (!user->GetPVPRoom())
            return LineFunc(29844, kReqPeerSignature, 0, 0);
        if (private_store::GetInstancePrivateStoreMgr()->IsBusyPrivateStore(target)) {
            SendPeerError(user, 2, 61);
            return 0;
        }
        if (target->IsCurCharacGhost()) {
            SendPeerError(user, 2, 19);
            return 0;
        }
        if (target->isCompetitionMercenary()) {
            SendPeerError(user, 2, 190);
            return 0;
        }
        if (target->get_state() > 4) return 0;
        SendPeerRequest(user, target, 2, request.target_unique_id);
        break;

    case 3: {
        WarRoom* const room = user->GetWarRoom();
        if (!room) return LineFunc(29887, kReqPeerSignature, 0, 0);
        if (target->get_state() > 4 || room->GetState() == 2) return 0;
        SendPeerRequest(user, target, 3, request.target_unique_id);
        break;
    }

    case 4: {
        const int protection = GlobalData::s_pSecuProtectionField->Check(
            user, static_cast<SECURITY_PROTCTION>(55));
        if (protection) {
            SendPeerError(user, 4, protection);
            return 0;
        }
        if (target->get_state() > 4) return 0;
        if (!user->isGMUser() && target->isGMUser()) return 0;
        if (pvp_assault::GetInstanceAssaultMgr()->OnRequestAssault(
                user, target, 0) != 1)
            return 30096;
        break;
    }

    case 5:
    case 7: {
        ServiceRestrictManager* const restrict_manager =
            ARAD::Singleton<ServiceRestrictManager>::Get();
        if (restrict_manager->isRestricted(
                user, RestrictCategory::AuthMobile, 8)) {
            SendPeerError(user, request.request_type, 209);
            return 0;
        }
        const int protection = GlobalData::s_pSecuProtectionField->Check(
            user, static_cast<SECURITY_PROTCTION>(33));
        if (protection) {
            SendPeerError(user, request.request_type, protection);
            return 0;
        }
        if (target->GetCurCharacExpertJobType() != 1) {
            SendPeerError(user, request.request_type, 23);
            return 0;
        }
        GlobalData::s_ExpertJobMgr->OnRequestPeer(
            user,
            target,
            static_cast<ENUM_PEER_REQUEST_TYPE>(request.request_type),
            output);
        break;
    }

    case 6:
    case 8: {
        ServiceRestrictManager* const restrict_manager =
            ARAD::Singleton<ServiceRestrictManager>::Get();
        if (restrict_manager->isRestricted(
                user, RestrictCategory::AuthMobile, 8)) {
            SendPeerError(user, request.request_type, 209);
            return 0;
        }
        const int protection = GlobalData::s_pSecuProtectionField->CheckOpposite(
            user, static_cast<SECURITY_PROTCTION>(32), target);
        if (protection) {
            SendPeerError(user, request.request_type, protection);
            return 0;
        }
        if (user->GetCurCharacExpertJobType() != 1) {
            SendPeerError(user, request.request_type, 23);
            return 0;
        }
        GlobalData::s_ExpertJobMgr->OnRequestPeer(
            user,
            target,
            static_cast<ENUM_PEER_REQUEST_TYPE>(request.request_type),
            output);
        break;
    }

    case 10: {
        // CN12 raid channel: assault-party invite (Raid side reaches out to
        // a guest) and join application (guest asks the Raid side) share
        // this subtype; the accept path attaches the guest's party.
        if (target->IsCurCharacGhost()) {
            SendPeerError(user, 10, 19);
            return 0;
        }
        if (target->isBlackUser(user->get_charac_no(-1))) {
            SendPeerError(user, 10, 77);
            return 0;
        }
        if (target->get_state() == 5) {
            SendPeerError(user, 10, 3);
            return 0;
        }
        if (!raid::CanLinkRaidPeer(user, target)) {
            SendPeerError(user, 10, 19);
            return 0;
        }
        // The producer publishes the pending record and subtype itself.
        if (!SendRaidPeerRequest(user,
                                 target,
                                 request.input_value,
                                 raid_extension0,
                                 raid_extension1,
                                 raid_extension2))
            return 0;
        return 0;
    }

    default:
        break;
    }

    target->SetReceivedRequestType(static_cast<char>(request.request_type));
    return 0;
}

// IDA_EA: 0x8232DDE
// IDA_NAME: _ZN18DisPatcher_ReqPeer4readER9PacketBufR8MSG_BASE
int DisPatcher_ReqPeer::read(PacketBuf& packet, MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

// IDA_EA: 0x8232DE8
// IDA_NAME: _ZN18DisPatcher_ReqPeer7processEP5CUserR8MSG_BASER9ParamBase
int DisPatcher_ReqPeer::process(CUser* user,
                                 MSG_BASE& message,
                                 ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}
