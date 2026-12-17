#include "infra/network/dispatcher/set_ip_dispatcher.h"
#include "infra/network/dispatcher/set_udp_ip_port_protocol.h"

#include "common/manager/global_data.h"
#include "common/manager/global_tools.h"
#include "infra/network/transport/network_identity_abi.h"
#include "infra/log/format/trace.h"
#include "old_data/db/auth_security/db_select_allow_proxy_user.h"
#include "old_data/db/auth_security/save_proxy_log_payload.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/network/transport/network_endpoint.h"
#include "infra/security/policy/checksum.h"

#include <arpa/inet.h>
#include <cstring>
#include <stdint.h>

namespace {

const char kDispatchSignature[] =
    "virtual int DisPatcher_SetIP::dispatch_sig(CUser*, PacketBuf&)";

}  // namespace

// IDA_EA: 0x8595564
// IDA_NAME: _ZN16DisPatcher_SetIPC2Ev
// DEMANGLED: DisPatcher_SetIP::DisPatcher_SetIP(void)
DisPatcher_SetIP::DisPatcher_SetIP() {}

// IDA_EA: 0x8232FDC
// IDA_NAME: _ZN16DisPatcher_SetIPD2Ev
// DEMANGLED: DisPatcher_SetIP::~DisPatcher_SetIP()
// IDA_EA: 0x823300C
// IDA_NAME: _ZN16DisPatcher_SetIPD0Ev
// DEMANGLED: DisPatcher_SetIP::~DisPatcher_SetIP()
DisPatcher_SetIP::~DisPatcher_SetIP() {}

// IDA_EA: 0x81F468C
// IDA_NAME: _ZN16DisPatcher_SetIP12dispatch_sigEP5CUserR9PacketBuf
// DEMANGLED: DisPatcher_SetIP::dispatch_sig(CUser *,PacketBuf &)
int DisPatcher_SetIP::dispatch_sig(CUser* user, PacketBuf& packet) {
    if (user->get_state() > 3) {
        return 0;
    }

    // The server owns one client protocol: the exact 45-byte CN CMD2 frame.
    // Parse its complete 32-byte body before mutating CNetwork.
    set_udp_ip_port_protocol::Request request = {};
    if (!set_udp_ip_port_protocol::ReadRequest(packet, request)) {
        return LineFunc(33026, kDispatchSignature, 0, 0);
    }

    // The 0828 client serializes the detected NAT IPv4 value in host order,
    // while CNetwork stores in_addr::s_addr network order.  Without this
    // conversion 192.168.200.1 becomes 1.200.168.192 and is rejected as a
    // proxy after the UDP-identification timeout.
    const unsigned int network_nat_ip = htonl(request.nat_ip);

    // The original CMD 2 body directly owns this named embedded CNetwork
    // child for set_nat, GetPeerIP2, and get_str_ip.  No synthetic CUser
    // accessor is introduced.
    CNetwork4096_450000* network = &user->network_;
    network->set_nat(static_cast<char>(request.nat_type),
                     request.inner_ip,
                     network_nat_ip,
                     request.nat_port,
                     request.mtu);

    cMyTrace trace(kDispatchSignature, 33035, 0);
    trace("(acc_id: %s) (nat type: %d) (inner_ip: %d) (nat_ip: %d) (nat_port: %d) (identity_bytes: %u) (mtu: %d)",
          NumberToString(static_cast<unsigned int>(user->get_acc_id()), 0),
          static_cast<int>(request.nat_type),
          static_cast<int>(request.inner_ip),
          static_cast<int>(network_nat_ip),
          static_cast<int>(request.nat_port),
          static_cast<unsigned int>(request.opaque_identity_length),
          static_cast<int>(request.mtu));

    char peer_ip[20];
    std::memset(peer_ip, 0, sizeof(peer_ip));
    char* peer_ip_result = network->GetPeerIP2(peer_ip, 20);
    const char* str_ip = network->get_str_ip();
    if (checkDenyIP(str_ip, peer_ip_result)) {
        Stream* stream = GlobalData::stream_pool()->Acquire(
            "PacketDispatcher_Impl_1.cpp", 33053);
        CStreamGuard stream_guard(stream, true);
        stream_guard << 158;
        stream_guard << -1;

        SIG_SAVE_PROXY_LOG* payload =
            stream_guard.GetInBuffer<SIG_SAVE_PROXY_LOG>();
        payload->m_id = static_cast<uint32_t>(user->get_acc_id());
        std::strncpy(payload->first_ip, network->get_str_ip(), 0x10u);
        std::strncpy(payload->second_ip, peer_ip, 0x10u);
        payload->proxy_flag = request.nat_type;
        GlobalData::msgq_mgr()->put(MsgQueueMgr::LOGDB_Q, stream_guard);
        DB_SelectAllowProxyUser::makeRequest(
            user->GetUID(), static_cast<unsigned int>(user->get_acc_id()));
    } else {
        PacketGuard reply;
        int send_result = 0;
        if (set_udp_ip_port_protocol::BuildSuccess(*reply.get())) {
            send_result = user->Send(reply);
        }
        LogManager::logFormat(
            1,
            "set_ip_dispatcher.cpp",
            kDispatchSignature,
            0,
            "[CHARVIEW][CMD2_ACCEPT] opaque_identity=%u send=%d",
            static_cast<unsigned int>(request.opaque_identity_length),
            send_result);
    }
    return 0;
}

// IDA_EA: 0x8232FC8
// IDA_NAME: _ZN16DisPatcher_SetIP4readER9PacketBufR8MSG_BASE
// DEMANGLED: DisPatcher_SetIP::read(PacketBuf &,MSG_BASE &)
int DisPatcher_SetIP::read(PacketBuf& packet, MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

// IDA_EA: 0x8232FD2
// IDA_NAME: _ZN16DisPatcher_SetIP7processEP5CUserR8MSG_BASER9ParamBase
// DEMANGLED: DisPatcher_SetIP::process(CUser *,MSG_BASE &,ParamBase &)
int DisPatcher_SetIP::process(CUser* user,
                              MSG_BASE& message,
                              ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}
