#include "old_game/social/friend/friend_inter_return_dispatchers.h"

#include <stdint.h>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/network/packet/server_dispatch_packets.h"
#include "old_game/player/core/cuser.h"
#include "old_game/social/friend/friend_pending_transaction.h"
#include "old_game/social/friend/friend_wire.h"

// IDA_EA: 0x84D14B0
// IDA_NAME: _ZN21Inter_MonitorAddBuddy12dispatch_sigEP5CUserPci
int Inter_MonitorAddBuddy::dispatch_sig(CUser* user,
                                        char* payload,
                                        int payload_size) {
    if (!user) {
        return 0;
    }
    if (!payload ||
        payload_size !=
            static_cast<int>(sizeof(Packet_Monitor_Add_Buddy_Reply))) {
        if (oldsrv::friend_transaction::CancelOwnedStage(
                user,
                oldsrv::friend_transaction::PENDING_ADD_MONITOR) &&
            user->get_state() > 2) {
            user->SendCmdErrorPacket(ENUM_CMDPACKET_ADD_FRIEND, 1);
        }
        return 0;
    }

    const Packet_Monitor_Add_Buddy_Reply& reply =
        *reinterpret_cast<const Packet_Monitor_Add_Buddy_Reply*>(payload);
    if (reply.header.type != 0x0672u ||
        reply.header.size != sizeof(Packet_Monitor_Add_Buddy_Reply)) {
        if (oldsrv::friend_transaction::CancelOwnedStage(
                user,
                oldsrv::friend_transaction::PENDING_ADD_MONITOR) &&
            user->get_state() > 2) {
            user->SendCmdErrorPacket(ENUM_CMDPACKET_ADD_FRIEND, 1);
        }
        return 0;
    }

    if (reply.error_code != 0) {
        const oldsrv::friend_transaction::Resolution resolution =
            oldsrv::friend_transaction::ResolveMonitorError(
                user,
                oldsrv::friend_transaction::PENDING_ADD_MONITOR,
                reply.requester_charac_no);
        if (resolution ==
                oldsrv::friend_transaction::RESOLUTION_MATCHED_OWNER &&
            user->get_state() > 2) {
            PacketGuard client_packet;
            if (friend_wire::WriteCommandError(
                    client_packet,
                    ENUM_CMDPACKET_ADD_FRIEND,
                    reply.error_code) &&
                client_packet.getLastError() ==
                    PacketBuf::PACKETBUF_ERROR_NONE) {
                user->Send(client_packet);
            }
        }
        return 0;
    }

    const Packet_Monitor_Buddy_Snapshot& snapshot = reply.buddy_snapshot;
    const int name_length = friend_wire::BoundedTerminatedStringLength(
        snapshot.character_name, sizeof(snapshot.character_name));
    if (!friend_wire::IsCharacterNameLengthValid(snapshot.character_name,
                                                 name_length)) {
        if (oldsrv::friend_transaction::CancelOwnedStage(
                user,
                oldsrv::friend_transaction::PENDING_ADD_MONITOR) &&
            user->get_state() > 2) {
            user->SendCmdErrorPacket(ENUM_CMDPACKET_ADD_FRIEND, 1);
        }
        return 0;
    }
    const oldsrv::friend_transaction::Resolution resolution =
        oldsrv::friend_transaction::ResolveMonitor(
            user,
            oldsrv::friend_transaction::PENDING_ADD_MONITOR,
            reply.requester_charac_no,
            snapshot.character_name,
            static_cast<size_t>(name_length));
    if (resolution !=
            oldsrv::friend_transaction::RESOLUTION_MATCHED_OWNER ||
        user->get_state() <= 2) {
        return 0;
    }

    PacketGuard client_packet;
    friend_wire::AddFriendResult result;
    result.character_name = snapshot.character_name;
    result.character_name_length = name_length;
    result.level = static_cast<uint8_t>(snapshot.level & 0xffu);
    result.job = snapshot.job;
    result.grow_type = snapshot.grow_type;
    result.character_no = snapshot.character_no;
    result.channel = snapshot.channel;
    result.relation_type = snapshot.relation_type;
    const bool wrote_packet = friend_wire::WriteAddFriendSuccess(
        client_packet, ENUM_CMDPACKET_ADD_FRIEND, result);
    if (wrote_packet &&
        client_packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE) {
        user->Send(client_packet);
    }
    return 0;
}

// IDA_EA: 0x84ED818 / 0x84F973E / 0x84F976E
Inter_MonitorAddBuddy::Inter_MonitorAddBuddy() : ISigDispatcher() {}
Inter_MonitorAddBuddy::~Inter_MonitorAddBuddy() {}

// IDA_EA: 0x84D16F6
// IDA_NAME: _ZN21Inter_MonitorDelBuddy12dispatch_sigEP5CUserPci
int Inter_MonitorDelBuddy::dispatch_sig(CUser* user,
                                        char* payload,
                                        int payload_size) {
    if (!user) {
        return 0;
    }
    if (!payload ||
        payload_size !=
            static_cast<int>(sizeof(Packet_Monitor_Del_Buddy_Reply))) {
        if (oldsrv::friend_transaction::CancelOwnedStage(
                user,
                oldsrv::friend_transaction::PENDING_REMOVE_MONITOR) &&
            user->get_state() > 2) {
            user->SendCmdErrorPacket(ENUM_CMDPACKET_REMOVE_FRIEND, 1);
        }
        return 0;
    }

    const Packet_Monitor_Del_Buddy_Reply& reply =
        *reinterpret_cast<const Packet_Monitor_Del_Buddy_Reply*>(payload);
    if (reply.header.type != 0x0674u ||
        reply.header.size != sizeof(Packet_Monitor_Del_Buddy_Reply)) {
        if (oldsrv::friend_transaction::CancelOwnedStage(
                user,
                oldsrv::friend_transaction::PENDING_REMOVE_MONITOR) &&
            user->get_state() > 2) {
            user->SendCmdErrorPacket(ENUM_CMDPACKET_REMOVE_FRIEND, 1);
        }
        return 0;
    }

    if (reply.error_code != 0) {
        const oldsrv::friend_transaction::Resolution resolution =
            oldsrv::friend_transaction::ResolveMonitorError(
                user,
                oldsrv::friend_transaction::PENDING_REMOVE_MONITOR,
                reply.requester_charac_no);
        if (resolution ==
                oldsrv::friend_transaction::RESOLUTION_MATCHED_OWNER &&
            user->get_state() > 2) {
            PacketGuard client_packet;
            if (friend_wire::WriteCommandError(
                    client_packet,
                    ENUM_CMDPACKET_REMOVE_FRIEND,
                    reply.error_code) &&
                client_packet.getLastError() ==
                    PacketBuf::PACKETBUF_ERROR_NONE) {
                user->Send(client_packet);
            }
        }
        return 0;
    }

    const int name_length = friend_wire::BoundedTerminatedStringLength(
        reply.character_name, sizeof(reply.character_name));
    if (!friend_wire::IsCharacterNameLengthValid(reply.character_name,
                                                 name_length)) {
        if (oldsrv::friend_transaction::CancelOwnedStage(
                user,
                oldsrv::friend_transaction::PENDING_REMOVE_MONITOR) &&
            user->get_state() > 2) {
            user->SendCmdErrorPacket(ENUM_CMDPACKET_REMOVE_FRIEND, 1);
        }
        return 0;
    }
    const oldsrv::friend_transaction::Resolution resolution =
        oldsrv::friend_transaction::ResolveMonitor(
            user,
            oldsrv::friend_transaction::PENDING_REMOVE_MONITOR,
            reply.requester_charac_no,
            reply.character_name,
            static_cast<size_t>(name_length));
    if (resolution !=
            oldsrv::friend_transaction::RESOLUTION_MATCHED_OWNER ||
        user->get_state() <= 2) {
        return 0;
    }

    PacketGuard client_packet;
    const bool wrote_packet = friend_wire::WriteRemoveFriendSuccess(
        client_packet,
        ENUM_CMDPACKET_REMOVE_FRIEND,
        reply.character_name,
        name_length);
    if (wrote_packet &&
        client_packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE) {
        user->Send(client_packet);
    }
    return 0;
}

// IDA_EA: 0x84ED834 / 0x84F96F0 / 0x84F9720
Inter_MonitorDelBuddy::Inter_MonitorDelBuddy() : ISigDispatcher() {}
Inter_MonitorDelBuddy::~Inter_MonitorDelBuddy() {}
