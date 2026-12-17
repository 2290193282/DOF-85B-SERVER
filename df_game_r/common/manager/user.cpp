#include "common/types/compiler_symbol.h"
#include "common/manager/user.h"

#include "old_game/player/core/cuser.h"

#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "infra/log/format/trace.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/network/dispatcher/packet_register_gm_mid.h"
#include "infra/network/transport/network_endpoint.h"
#include "infra/security/policy/pi_sender_manager.h"
#include "infra/security/dynamic_abi/antibot_adapter.h"
#include "infra/security/policy/packet_integrity.h"
#include "old_game/world/region/game_world.h"

#include <stdint.h>
#include <string.h>


const char* GetPacketName(int packet_class, unsigned short packet_id);

int OldSrv_CUser_AntibotSend_wrap_encrypt_required_as_NOTI_DPROTO(
    CUser* user, PacketBuf* packet)
    __asm__(DNF_COMPILER_SYMBOL("OldSrv_CUser_AntibotSend_wrap_encrypt_required_as_NOTI_DPROTO"));

namespace {

// Carries the inner notification id through the one synchronous recursive
// CUser::Send call used to transmit NOTI935.  The gameplay server is
// multi-threaded, so this observation-only correlation must remain TLS.
__thread uint16_t g_return_trace_inner_packet_id = 0;

bool IsReturnFlowNotification(unsigned char packet_class,
                              unsigned short packet_id) {
    if (packet_class != ENUM_PACKETCLASS_NOTIPACKET) {
        return false;
    }
    return packet_id == ENUM_NOTIPACKET_AREA_USERS ||
           packet_id == ENUM_NOTIPACKET_PARTY_INFO ||
           packet_id == ENUM_NOTIPACKET_USER_STATE ||
           packet_id == ENUM_NOTIPACKET_FATIGUE ||
           packet_id == ENUM_NOTIPACKET_USER_FATIGUE_ACCELERATION_STATE ||
           packet_id == ENUM_NOTIPACKET_USERINFO;
}

}  // namespace

// CUser/CUserCharacInfo gameplay identity accessors moved to
// old_game/userinfo/cuser_identity_command_runtime.cpp.

// IDA_EA: 0x86945D4
// IDA_NAME: _ZN22Packet_Register_GM_MIDC2Ev
// DEMANGLED: Packet_Register_GM_MID::Packet_Register_GM_MID(void)
Packet_Register_GM_MID::Packet_Register_GM_MID()
    : type(0x1F44u),
      size(0x000Eu),
      checksum(0),
      reserved(0),
      charac_no(0) {
}

// CUser/CUserCharacInfo gameplay name/level and command-result transitions
// moved to old_game/userinfo/cuser_identity_command_runtime.cpp.

// IDA_EA: 0x864809C
// IDA_NAME: OldSrv_CUser_AntibotSend_wrap_encrypt_required_as_NOTI_DPROTO
// DEMANGLED: CUser::AntibotSend(PacketBuf&)
int OldSrv_CUser_AntibotSend_wrap_encrypt_required_as_NOTI_DPROTO(
    CUser* user, PacketBuf* packet) {
    const SC_Header* const sc_header =
        reinterpret_cast<const SC_Header*>(packet->get_packet(0));
    const unsigned short packet_id = sc_header->type;
    const unsigned char packet_class = sc_header->cmd;
    const bool trace_return_packet =
        IsReturnFlowNotification(packet_class, packet_id);
    const bool trace_outer_dproto =
        packet_class == ENUM_PACKETCLASS_NOTIPACKET &&
        packet_id == ENUM_NOTIPACKET_DPROTO &&
        g_return_trace_inner_packet_id != 0;
    int downlist_result = 0;
    // The bundled server TSS policy predates the May-2015 China client and
    // reports NOTI24 as an ordinary direct packet.  The target client checks
    // its security policy before normal NOTI dispatch and silently rejects
    // that direct frame.  Keep packet construction and encryption entirely
    // server-owned, but close this one proven down-list drift through the same
    // official NOTI935 wrapper used by the rest of the protected down path.
    const bool client_policy_requires_dproto =
        packet_class == ENUM_PACKETCLASS_NOTIPACKET &&
        packet_id == ENUM_NOTIPACKET_AREA_USERS;
    bool dproto_wrap_required = client_policy_requires_dproto;

    IAntibotInterface* checker = GlobalData::antibot_checker();
    if (client_policy_requires_dproto &&
        (!packet->isEncryptRequired() || checker == 0)) {
        cMyTrace trace("bool CUser::AntibotSend(PacketBuf&)", __LINE__, 0);
        trace("[DPROTO_REQUIRED_UNAVAILABLE] PacketID:%d encrypt:%d checker:%d",
              packet_id,
              packet->isEncryptRequired() ? 1 : 0,
              checker ? 1 : 0);
        return 0;
    }
    if (packet->isEncryptRequired() && checker != 0) {
        downlist_result = AntibotCheckerIsCmdInDownList(
            checker,
            static_cast<uint32_t>(user->getAntibotKey()),
            static_cast<int>(packet_id));
        if (downlist_result != 0 || client_policy_requires_dproto) {
            dproto_wrap_required = true;
        }
    }
    if (trace_return_packet) {
        LogManager::logFormat(
            1,
            "user.cpp",
            "bool CUser::AntibotSend(PacketBuf&)",
            0,
            "[RETURN_TX][CLASSIFY] uid=%d opcode=%u plain_len=%d encrypt=%d "
            "checker=%d downlist=%d policy_override=%d dproto=%d "
            "socket=%d queued=%d",
            user->GetUID(),
            static_cast<unsigned int>(packet_id),
            packet->get_len(),
            packet->isEncryptRequired() ? 1 : 0,
            checker ? 1 : 0,
            downlist_result,
            client_policy_requires_dproto ? 1 : 0,
            dproto_wrap_required ? 1 : 0,
            user->network_.get_socket(),
            user->network_.GetRemainSendSize());
    }

    if (dproto_wrap_required) {
        PacketGuard dproto_packet;
        const int packet_len = packet->get_len();
        const int dproto_capacity = packet_len + 500;
        uint32_t dproto_len = static_cast<uint32_t>(dproto_capacity);
        char* dproto_payload =
            static_cast<char*>(__builtin_alloca(dproto_capacity));
        memset(dproto_payload, 0, static_cast<size_t>(dproto_capacity));

        if (dproto_packet.clear() == 0 ||
            dproto_packet.put_header(0, ENUM_NOTIPACKET_DPROTO) != 1) {
            return 0;
        }
        const int wrap_result =
            AntibotCheckerRecvBufferForEncrypt(
                checker,
                static_cast<uint32_t>(user->getAntibotKey()),
                reinterpret_cast<uint8_t*>(packet->get_packet(0)),
                static_cast<uint32_t>(packet_len),
                reinterpret_cast<uint8_t*>(dproto_payload),
                &dproto_len);
        if (trace_return_packet) {
            LogManager::logFormat(
                1,
                "user.cpp",
                "bool CUser::AntibotSend(PacketBuf&)",
                0,
                "[RETURN_TX][WRAP] uid=%d opcode=%u result=%d plain_len=%d "
                "capacity=%d wrapped_len=%u",
                user->GetUID(),
                static_cast<unsigned int>(packet_id),
                wrap_result,
                packet_len,
                dproto_capacity,
                static_cast<unsigned int>(dproto_len));
        }
        if (wrap_result != 0) {
            cMyTrace trace("bool CUser::AntibotSend(PacketBuf&)", 2055, 0);
            trace("[RecvBufferForEncrypt] result : %d, PacketID : %d, Key : %d, Length : %d",
                  wrap_result,
                  packet_id,
                  user->getAntibotKey(),
                  packet_len);
            return 0;
        } else {
            GameWorld* const world = G_GameWorld();
            if (world && world->GetChannelType() == 19 &&
                (user->GetPvpIndex() >= 0 || user->get_state() == 5)) {
                cMyTrace trace(
                    "OldSrv_CUser_AntibotSend_wrap_encrypt_required_as_NOTI_DPROTO",
                    __LINE__,
                    5);
                trace("[ZOMBIE_DPROTO][INNER] class=%u opcode=%u plain_len=%d wrapped_len=%u state=%d pvp_index=%d",
                      static_cast<unsigned int>(
                          static_cast<unsigned char>(packet->get_packet(0)[0])),
                      static_cast<unsigned int>(packet_id),
                      packet_len,
                      static_cast<unsigned int>(dproto_len),
                      user->get_state(),
                      user->GetPvpIndex());
            }
            if (dproto_len > static_cast<uint32_t>(dproto_capacity) ||
                dproto_packet.put_binary(
                    dproto_payload, static_cast<int>(dproto_len)) != 1 ||
                dproto_packet.finalize(false) == 0 ||
                !dproto_packet.is_finallized() ||
                dproto_packet.getLastError() !=
                    PacketBuf::PACKETBUF_ERROR_NONE) {
                return 0;
            }
            const int outer_len = dproto_packet.get()->get_len();
            const uint16_t previous_trace_inner =
                g_return_trace_inner_packet_id;
            if (trace_return_packet) {
                g_return_trace_inner_packet_id = packet_id;
            }
            const int outer_sent = user->Send(dproto_packet);
            g_return_trace_inner_packet_id = previous_trace_inner;
            if (trace_return_packet) {
                LogManager::logFormat(
                    1,
                    "user.cpp",
                    "bool CUser::AntibotSend(PacketBuf&)",
                    0,
                    "[RETURN_TX][DPROTO_SEND] uid=%d opcode=%u outer_len=%d "
                    "normalized_sent=%d socket=%d queued=%d",
                    user->GetUID(),
                    static_cast<unsigned int>(packet_id),
                    outer_len,
                    outer_sent,
                    user->network_.get_socket(),
                    user->network_.GetRemainSendSize());
            }
            return outer_sent;
        }
    }

    PacketBuf final_packet;
    char* packet_bytes = packet->get_packet(0);
    int packet_len = packet->get_len();
    if (!dproto_wrap_required && packet->isEncryptRequired()) {
        final_packet.copy(*packet);
        final_packet.encrypt_packet();
        packet_bytes = final_packet.get_packet(0);
        packet_len = final_packet.get_len();
        final_packet.encFinalize();
    }

    _NS_PI_2ND_SendHash_SC(packet_bytes,
                           static_cast<uint16_t>(packet_len),
                           user);
    const bool is_initial_hello =
        static_cast<unsigned char>(packet_bytes[0]) == 0u && packet_id == 1u;
    if (is_initial_hello) {
        // Metadata only: no cipher key, PI value, address, or packet bytes.
        LogManager::logFormat(
            1, "hello_wire_diag.cpp",
            "int CUser::AntibotSend(PacketBuf&)", 0,
            "[DIAG0627][HELLO_WIRE] fd=%d wire_len=%d encrypted=%d dproto=%d",
            user->network_.get_socket(), packet_len,
            packet->isEncryptRequired() ? 1 : 0,
            dproto_wrap_required ? 1 : 0);
    }
    const int queued_before = user->network_.GetRemainSendSize();
    const int sent = user->network_.send_packet(packet_bytes, packet_len);
    const int queued_after = user->network_.GetRemainSendSize();
    if (trace_return_packet || trace_outer_dproto) {
        LogManager::logFormat(
            1,
            "user.cpp",
            "bool CUser::AntibotSend(PacketBuf&)",
            0,
            "[RETURN_TX][SOCKET_SEND] uid=%d opcode=%u inner_opcode=%u "
            "wire_len=%d rc=%d socket=%d queued_before=%d queued_after=%d",
            user->GetUID(),
            static_cast<unsigned int>(packet_id),
            static_cast<unsigned int>(
                trace_outer_dproto ? g_return_trace_inner_packet_id : 0),
            packet_len,
            sent,
            user->network_.get_socket(),
            queued_before,
            queued_after);
    }
    if (is_initial_hello) {
        LogManager::logFormat(
            1, "hello_wire_diag.cpp",
            "int CUser::AntibotSend(PacketBuf&)", 0,
            "[DIAG0627][HELLO_WRITE] fd=%d requested=%d result=%d queued=%d",
            user->network_.get_socket(), packet_len, sent,
            user->network_.GetRemainSendSize());
    }
    if (sent >= 0) {
        return 1;
    }

    cMyTrace trace("bool CUser::AntibotSend(PacketBuf&)", 2100, 0);
    trace("User %s - send_packet() fail length(ID:%d,LEN:%d),",
          user->getCurCharacName(),
          packet_id,
          packet_len);
    if (packet_id != ENUM_NOTIPACKET_DISCONNECT_REASON) {
        user->DisConnSig(static_cast<DISCONN_SIG>(6), false, 0);
    }
    return 0;
}
