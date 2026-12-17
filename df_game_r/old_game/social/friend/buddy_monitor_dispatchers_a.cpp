#include "old_game/social/friend/buddy_monitor_dispatchers_a.h"
#include "old_game/social/friend/friend_wire.h"

#include <cstddef>
#include <cstring>
#include <stdint.h>

#include "old_data/PVF/common/rdar_script.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/mail/mail_trade_runtime.h"
#include "old_game/player/core/cuser.h"
#include "old_game/world/region/game_world.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/network/packet/server_dispatch_packets.h"
#include "common/manager/os_api.h"

// IDA_EA: 0x84C8EC0
// IDA_NAME: _ZN23Inter_MonitorBuddyInOut12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_MonitorBuddyInOut::dispatch_sig(CUser *,char *,int)
int Inter_MonitorBuddyInOut::dispatch_sig(CUser* user,
                                          char* payload,
                                          int payload_size) {
    if (!user || !payload ||
        payload_size != static_cast<int>(sizeof(Packet_Monitor_Buddy_InOut))) {
        return 0;
    }
    if (!user->get_state()) {
        return 0;
    }

    const Packet_Monitor_Buddy_InOut& reply =
        *reinterpret_cast<const Packet_Monitor_Buddy_InOut*>(payload);
    if (reply.header.type != 0x03EFu ||
        reply.header.size != sizeof(Packet_Monitor_Buddy_InOut)) {
        return 0;
    }

    const int buddy_name_length = friend_wire::BoundedTerminatedStringLength(
        reply.buddy_name, sizeof(reply.buddy_name));
    if (!friend_wire::IsCharacterNameLengthValid(reply.buddy_name,
                                                 buddy_name_length)) {
        return 0;
    }

    PacketGuard packet;
    if (friend_wire::WriteBuddyInOutNotification(
            packet,
            reply.is_buddy_in == 1 ? ENUM_NOTIPACKET_BUDDY_IN
                                   : ENUM_NOTIPACKET_BUDDY_OUT,
            reply.buddy_state,
            reply.buddy_charac_no,
            reply.buddy_name,
            buddy_name_length,
            reply.relation_type) &&
        packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE) {
        user->Send(packet);
    }

    // The old body queues a system mail only for return-user replies and only
    // when a current character is available.  It builds a real empty
    // Inven_Item and routes it through the ordinary mailbox DB transaction.
    if (reply.send_return_mail == 1 && user->getCurCharacR()) {
        Inven_Item item;
        char text[256];
        const char* const format =
            g_scriptStringManager_.findString(4, "return_user_msg_3", 0);
        OS_API::snprintf(text, 0xffu, format, user->getCurCharacName(),
                         reply.buddy_name);

        const int server_group = user->GetServerGroup();
        const int text_length = static_cast<int>(std::strlen(text));
        const int charac_no = user->getCurCharacNo();
        const char* const title =
            g_scriptStringManager_.findString(4, "return_user_msg_title", 0);
        WongWork::CMailBoxHelper::ReqDBSendNewSystemMail(
            title, item, 0, static_cast<unsigned int>(charac_no), text,
            text_length, 0, static_cast<ENUM_SERVER_GROUP>(server_group),
            false, false);
    }
    return 0;
}

// IDA_EA: 0x84EA42A
// IDA_NAME: _ZN23Inter_MonitorBuddyInOutC2Ev
Inter_MonitorBuddyInOut::Inter_MonitorBuddyInOut() : ISigDispatcher() {}

// IDA_EA: 0x84EA446
// IDA_NAME: _ZN23Inter_MonitorBuddyInOutD2Ev
// IDA_EA: 0x84EA476
// IDA_NAME: _ZN23Inter_MonitorBuddyInOutD0Ev
Inter_MonitorBuddyInOut::~Inter_MonitorBuddyInOut() {}

// IDA_EA: 0x84C9148
// IDA_NAME: _ZN27Inter_MonitorReplyBuddyList12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_MonitorReplyBuddyList::dispatch_sig(CUser *,char *,int)
int Inter_MonitorReplyBuddyList::dispatch_sig(CUser*,
                                              char* payload,
                                              int payload_size) {
    const size_t header_size =
        sizeof(Packet_Monitor_Reply_Buddy_List_Prefix);
    if (!payload || payload_size < static_cast<int>(header_size)) {
        return 0;
    }
    const Packet_Monitor_Reply_Buddy_List_Prefix& reply =
        *reinterpret_cast<const Packet_Monitor_Reply_Buddy_List_Prefix*>(
            payload);
    const size_t entry_count = static_cast<size_t>(reply.count);
    const size_t expected_size = header_size + entry_count * sizeof(BuddyList);
    BuddyList* const records =
        reinterpret_cast<BuddyList*>(payload + header_size);
    if (reply.header.type != 0x03F2u ||
        reply.header.size != expected_size ||
        entry_count > friend_wire::kMaximumBuddyConnectionCount ||
        static_cast<size_t>(payload_size) != expected_size ||
        !friend_wire::ValidateBuddyConnectionRecords(records,
                                                      reply.count)) {
        return 0;
    }
    // The legacy member ABI takes a non-const BuddyList pointer even though
    // the sender performs only binary reads.  Preserve that exact signature
    // and pass the validated monitor-owned record base unchanged.
    G_GameWorld()->send_buddy_conn_list(
        reply.account_id,
        records,
        static_cast<int>(reply.count));
    return 0;
}

// IDA_EA: 0x84EA494
// IDA_NAME: _ZN27Inter_MonitorReplyBuddyListC2Ev
Inter_MonitorReplyBuddyList::Inter_MonitorReplyBuddyList() : ISigDispatcher() {}

// IDA_EA: 0x84EA4B0
// IDA_NAME: _ZN27Inter_MonitorReplyBuddyListD2Ev
// IDA_EA: 0x84EA4E0
// IDA_NAME: _ZN27Inter_MonitorReplyBuddyListD0Ev
Inter_MonitorReplyBuddyList::~Inter_MonitorReplyBuddyList() {}
