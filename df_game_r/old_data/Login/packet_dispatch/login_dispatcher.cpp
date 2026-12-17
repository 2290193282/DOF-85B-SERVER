#include "old_data/Login/packet_dispatch/login_dispatcher.h"

#include <cstring>

#include "core/config/env/environment.h"
#include "old_game/economy/mall/auction_server_proxy_abi.h"
#include "old_game/economy/mall/auction_service_notification_protocol.h"
#include "old_game/activity/reward/event_manager_abi.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/global_tools.h"
#include "infra/log/format/trace.h"
#include "old_data/Login/packet_dispatch/login_protocol.h"
#include "old_data/db/account/login_payloads.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/core/session_transition_protocol.h"
#include "old_game/world/region/game_world.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "common/manager/system_time.h"

namespace {

const char kDispatchSignature[] =
    "virtual int DisPatcher_Login::dispatch_sig(CUser*, PacketBuf&)";

int LoginLineFailure(int line) {
    return LineFunc(line, kDispatchSignature, 0, 0);
}

int LoginAccountLineFailure(int line, CUser* user) {
    return LineFunc(line, kDispatchSignature, 0, user->get_acc_id());
}

}  // namespace

int DisPatcher_Login::DispatchAccountCredentialLogin(
    CUser* user,
    const login_protocol::AccountCredentialLoginRequest& request,
    const char* verified_proof_text,
    GameWorld* world) {
    if (!verified_proof_text) {
        return LoginLineFailure(26452);
    }
    CStreamGuard guard(
        GlobalData::big_stream_pool()->Acquire("PacketDispatcher_Impl_1.cpp",
                                               26994),
        true);
    *guard << 3;
    *guard << user->GetUID();
    SIG_LOGIN_DATA* const login = guard.GetInBuffer<SIG_LOGIN_DATA>();
    std::memset(login, 0, sizeof(*login));

    // The account-credential packet has no Taiwan server-group or local-IP
    // fields.  Keep the official DB/session defaults and let CMD2 establish
    // the UDP/NAT identity after login.
    login->server_group = 0;
    user->SetServerGroup(static_cast<ENUM_SERVER_GROUP>(0));
    user->SetLogInOutState(0);
    std::strncpy(login->login_user_id,
                 request.member_id,
                 sizeof(login->login_user_id) - 1u);
    std::strncpy(login->login_password,
                 request.password_hash,
                 sizeof(login->login_password) - 1u);
    login->token_timestamp =
        static_cast<uint32_t>(GlobalData::system_time()->getCurSec());
    login->game_server_group = world->IsIntegratedPvPBaseChannel()
        ? static_cast<uint32_t>(G_CEnvironment()->get_gc_no_hardcode(0))
        : static_cast<uint32_t>(G_CEnvironment()->get_server_group());
    user->network_.GetPeerIP2(login->login_ip, sizeof(login->login_ip));
    // The China client's normal parser/channel mode is 3.  It is a wire-side
    // client mode, not member_info.hangame_flag; the migrated account rows use
    // the ordinary database login state 0.
    login->login_state = request.login_kind == 3u
        ? 0u
        : request.login_kind;
    user->SetLoginTime(GlobalData::system_time()->getCurSec());

    // Inter_LoginInfo consumes token_state as CUser::client_version_.  The
    // target writer's executable-version dword is the only proven client
    // version field in this request; the other two dwords remain unguessed.
    login->token_state = request.executable_version;
    std::memcpy(login->encrypted_password,
                verified_proof_text,
                sizeof(login->encrypted_password));

    user->login_session_connected_at_ =
        static_cast<uint32_t>(GlobalData::system_time()->getCurSec());
    user->network_.GetPeerIP2(user->login_session_peer_ip_,
                              sizeof(user->login_session_peer_ip_));
    user->login_session_active_ = 0;
    user->last_sell_item_tick_ = 0;
    user->sell_item_time_count_ = 0;
    user->item_time_check_.sample_count = 0;

    PacketGuard auction_status;
    PacketBuf* const auction_status_packet = auction_status.get();
    if (auction_status_packet &&
        auction_service_notification_protocol::
            BuildAuctionServiceStatusNotification(
                *auction_status_packet,
                0u,
                GlobalData::s_auction_proxy->IsRunning() ? 1u : 0u)) {
        user->Send(auction_status);
    }
    PacketGuard cera_auction_status;
    PacketBuf* const cera_auction_status_packet = cera_auction_status.get();
    if (cera_auction_status_packet &&
        auction_service_notification_protocol::
            BuildAuctionServiceStatusNotification(
                *cera_auction_status_packet,
                1u,
                GlobalData::s_cera_auction_proxy->IsRunning() ? 1u : 0u)) {
        user->Send(cera_auction_status);
    }

    // Do not log the member id, credential hash, decrypted mouse password,
    // proof bytes, or peer IP.  The proof has already passed the target CTEA,
    // character-domain, and zero-padding checks before any session mutation.
    LogManager::logFormat(
        1, "login_flow_diag.cpp", kDispatchSignature, 0,
        "[LOGIN_FLOW][ACCOUNT_CREDENTIAL_DB_ENQUEUE] uid=%d signal=3 "
        "kind=%u proof_len=%u executable=%u repeat=%u",
        static_cast<int>(user->GetUID()),
        static_cast<unsigned int>(request.login_kind),
        request.login_proof_length,
        request.executable_version,
        static_cast<unsigned int>(request.repeat_login_flag));
    GlobalData::msgq_mgr()->put(MsgQueueMgr::DB_Q, guard);
    return 0;
}

// IDA_EA: 0x85953D2
// IDA_NAME: _ZN16DisPatcher_LoginC2Ev
// DEMANGLED: DisPatcher_Login::DisPatcher_Login(void)
DisPatcher_Login::DisPatcher_Login() : version_mismatch_count_(0) {}

// IDA_EA: 0x8232A1C
// IDA_NAME: _ZN16DisPatcher_LoginD2Ev
// DEMANGLED: DisPatcher_Login::~DisPatcher_Login()
// IDA_EA: 0x8232A4C
// IDA_NAME: _ZN16DisPatcher_LoginD0Ev
// DEMANGLED: DisPatcher_Login::~DisPatcher_Login()
DisPatcher_Login::~DisPatcher_Login() {}

// IDA_EA: 0x81E8C78
// IDA_NAME: _ZN16DisPatcher_Login12dispatch_sigEP5CUserR9PacketBuf
// DEMANGLED: DisPatcher_Login::dispatch_sig(CUser *,PacketBuf &)
int DisPatcher_Login::dispatch_sig(CUser* user, PacketBuf& packet) {
    if (user->get_state() != 1) {
        PacketGuard rejected;
        if (session_transition_protocol::BuildCommandSuccess(
                rejected, ENUM_CMDPACKET_EXIT)) {
            user->Send(rejected);
        }
        return 0;
    }

    login_protocol::AccountCredentialLoginRequest account_request = {};
    char verified_proof_text[
        login_protocol::kAccountCredentialProofTextCapacity] = {};
    // This process owns one login wire: the ABACA CN account-credential
    // request. Fail closed before any session mutation when its verifier or
    // exact request body is invalid.
    if (!login_protocol::IsAccountCredentialProofVerifierReady()) {
        LogManager::logFormat(
            1, "login_flow_diag.cpp", kDispatchSignature, 0,
            "[LOGIN_FLOW][ACCOUNT_CREDENTIAL_PROOF_GATE_CLOSED] uid=%d",
            static_cast<int>(user->GetUID()));
        return 0;
    }
    if (!login_protocol::ReadAccountCredentialLoginRequest(
            packet, account_request)) {
        return LoginLineFailure(26113);
    }
    if (!login_protocol::VerifyAccountCredentialLoginProof(
            account_request,
            verified_proof_text,
            sizeof(verified_proof_text))) {
        user->SendCmdErrorPacket(ENUM_CMDPACKET_LOGIN, 1);
        LogManager::logFormat(
            1, "login_flow_diag.cpp", kDispatchSignature, 0,
            "[LOGIN_FLOW][ACCOUNT_CREDENTIAL_PROOF_REJECTED] uid=%d "
            "proof_len=%u",
            static_cast<int>(user->GetUID()),
            account_request.login_proof_length);
        return LoginAccountLineFailure(26452, user);
    }

    user->OnRecvEvent();

    GameWorld* const world = G_GameWorld();
    if (world->GetChannelType() == 6) {
        CEventManager* const events = GlobalData::s_event_manager;
        if (events->GetRepeatEvent(33)->IsEventing(0) != 1) {
            PacketGuard denied;
            denied.put_header(1, 1);
            denied.put_byte(0);
            denied.put_byte(66);
            denied.finalize(true);
            user->Send(denied);
            user->DisConnSig(static_cast<DISCONN_SIG>(22), true, 0);
            return 0;
        }
    }

    // The retired Taiwan AuthMobile pre-token gate has no field in the CN
    // request. Account security is enforced by the normal post-login owners.
    return DispatchAccountCredentialLogin(user,
                                          account_request,
                                          verified_proof_text,
                                          world);
}

// IDA_EA: 0x8232A6A
// IDA_NAME: _ZN16DisPatcher_Login4readER9PacketBufR8MSG_BASE
// DEMANGLED: DisPatcher_Login::read(PacketBuf &,MSG_BASE &)
int DisPatcher_Login::read(PacketBuf& packet, MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

// IDA_EA: 0x8232A74
// IDA_NAME: _ZN16DisPatcher_Login7processEP5CUserR8MSG_BASER9ParamBase
// DEMANGLED: DisPatcher_Login::process(CUser *,MSG_BASE &,ParamBase &)
int DisPatcher_Login::process(CUser* user, MSG_BASE& message, ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}
