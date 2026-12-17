#include "old_data/Login/packet_dispatch/guild_attendance_dispatcher.h"

#include "common/manager/global_data.h"
#include "common/manager/global_tools.h"
#include "old_game/social/guild/guild_server_proxy_abi.h"
#include "old_game/social/guild/guild_attendance_protocol.h"
#include "old_game/activity/schedule/event_packets.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/dispatcher/packet_dispatcher_msg_template.tpp"

namespace {

const char kGuildAttendanceReadSignature[] =
    "virtual int Dispatcher_GuildAttendanceInfo::read(PacketBuf&, MSG_BASE&)";

}  // namespace

// This is the sole concrete owner of the old MSG_GUILD_ATTENDANCE dispatcher
// template/vtable, and the target PacketDispatcher registry reaches it.
// IDA_EA: 0x82511F4
// IDA_NAME: _ZN17IPacketDispatcherI20MSG_GUILD_ATTENDANCE9ParamBaseL8ch_state0EE17dispatch_templateEP5CUserR9PacketBuf
// DEMANGLED: IPacketDispatcher<MSG_GUILD_ATTENDANCE,ParamBase,(ch_state)0>::dispatch_template(CUser *,PacketBuf &)
// IDA_EA: 0x8251344
// IDA_NAME: _ZN17IPacketDispatcherI20MSG_GUILD_ATTENDANCE9ParamBaseL8ch_state0EE12dispatch_sigEP5CUserR9PacketBuf
// DEMANGLED: IPacketDispatcher<MSG_GUILD_ATTENDANCE,ParamBase,(ch_state)0>::dispatch_sig(CUser *,PacketBuf &)
// IDA_EA: 0x825134E
// IDA_NAME: _ZN17IPacketDispatcherI20MSG_GUILD_ATTENDANCE9ParamBaseL8ch_state0EE11check_stateEP5CUserR9PacketBuf
// DEMANGLED: IPacketDispatcher<MSG_GUILD_ATTENDANCE,ParamBase,(ch_state)0>::check_state(CUser *,PacketBuf &)
// IDA_EA: 0x825C424
// IDA_NAME: _ZN17IPacketDispatcherI20MSG_GUILD_ATTENDANCE9ParamBaseL8ch_state0EED2Ev
// DEMANGLED: IPacketDispatcher<MSG_GUILD_ATTENDANCE,ParamBase,(ch_state)0>::~IPacketDispatcher()
// IDA_EA: 0x825C454
// IDA_NAME: _ZN17IPacketDispatcherI20MSG_GUILD_ATTENDANCE9ParamBaseL8ch_state0EED0Ev
// DEMANGLED: IPacketDispatcher<MSG_GUILD_ATTENDANCE,ParamBase,(ch_state)0>::~IPacketDispatcher()
// IDA_EA: 0x82513E0
// IDA_NAME: _ZN17IPacketDispatcherI20MSG_GUILD_ATTENDANCE9ParamBaseL8ch_state0EE4sendEP5CUserRS1_
// DEMANGLED: IPacketDispatcher<MSG_GUILD_ATTENDANCE,ParamBase,(ch_state)0>::send(CUser *,ParamBase&)
// IDA_EA: 0x8598AE6
// IDA_NAME: _ZN17IPacketDispatcherI20MSG_GUILD_ATTENDANCE9ParamBaseL8ch_state0EEC2Ev
// DEMANGLED: IPacketDispatcher<MSG_GUILD_ATTENDANCE,ParamBase,(ch_state)0>::IPacketDispatcher(void)
template class IPacketDispatcher<MSG_GUILD_ATTENDANCE,
                                 ParamBase,
                                 static_cast<ch_state>(0)>;

// IDA_EA: 0x8597522
// IDA_NAME: _ZN30Dispatcher_GuildAttendanceInfoC2Ev
// DEMANGLED: Dispatcher_GuildAttendanceInfo::Dispatcher_GuildAttendanceInfo(void)
Dispatcher_GuildAttendanceInfo::Dispatcher_GuildAttendanceInfo()
    : IPacketDispatcher<MSG_GUILD_ATTENDANCE,
                        ParamBase,
                        static_cast<ch_state>(0)>() {}

// IDA_EA: 0x8245022
// IDA_NAME: _ZN30Dispatcher_GuildAttendanceInfoD2Ev
// DEMANGLED: Dispatcher_GuildAttendanceInfo::~Dispatcher_GuildAttendanceInfo()
// IDA_EA: 0x8245052
// IDA_NAME: _ZN30Dispatcher_GuildAttendanceInfoD0Ev
// DEMANGLED: Dispatcher_GuildAttendanceInfo::~Dispatcher_GuildAttendanceInfo()
Dispatcher_GuildAttendanceInfo::~Dispatcher_GuildAttendanceInfo() {}

// IDA_EA: 0x81D543C
// IDA_NAME: _ZN30Dispatcher_GuildAttendanceInfo4readER9PacketBufR8MSG_BASE
// DEMANGLED: Dispatcher_GuildAttendanceInfo::read(PacketBuf &,MSG_BASE &)
int Dispatcher_GuildAttendanceInfo::read(PacketBuf& packet, MSG_BASE& message) {
    MSG_GUILD_ATTENDANCE& request =
        static_cast<MSG_GUILD_ATTENDANCE&>(message);
    if (ReadGuildAttendanceRequest(packet, &request.selector)) {
        return 0;
    }
    return LineFunc(13785, kGuildAttendanceReadSignature, 0, 0);
}

// IDA_EA: 0x81D5492
// IDA_NAME: _ZN30Dispatcher_GuildAttendanceInfo7processEP5CUserR8MSG_BASER9ParamBase
// DEMANGLED: Dispatcher_GuildAttendanceInfo::process(CUser *,MSG_BASE &,ParamBase &)
int Dispatcher_GuildAttendanceInfo::process(CUser* user,
                                            MSG_BASE& message,
                                            ParamBase& param) {
    (void)param;
    if (!user || user->get_state() <= 2 || user->getCurCharacNo() <= 0 ||
        user->get_charac_guildkey() <= 0 ||
        !GlobalData::s_guild_proxy_mgr) {
        return 0;
    }

    const MSG_GUILD_ATTENDANCE& request =
        static_cast<const MSG_GUILD_ATTENDANCE&>(message);
    CGuildServerProxy* const guild_proxy =
        GlobalData::s_guild_proxy_mgr->GetServerProxy(
            static_cast<ENUM_SERVER_GROUP>(user->GetServerGroup()));
    if (!guild_proxy) {
        return 0;
    }
    CNetwork100000_100000* const tcp_handler = guild_proxy->GetTcpHandler();
    if (!tcp_handler || tcp_handler->get_socket() < 0) {
        return 0;
    }

    Packet_Guild_Attendance_Info packet;
    packet.guild_key = static_cast<uint32_t>(user->get_charac_guildkey());
    packet.requester_charac_no =
        static_cast<uint32_t>(user->getCurCharacNo());
    packet.selector = request.selector;
    if (guild_proxy->SendTcpPacket(
            reinterpret_cast<char*>(&packet),
            static_cast<int>(sizeof(packet))) <= 0) {
        // Transport failure is not a service result.  Do not synthesize a
        // client success, local database action, reward, or retry state here.
        return 0;
    }
    return 0;
}
