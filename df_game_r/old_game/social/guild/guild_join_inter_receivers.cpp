#include "old_game/social/guild/guild_join_inter_receivers.h"

#include "old_game/social/guild/guild_join_protocol.h"
#include "old_game/social/guild/guild_server_proxy_abi.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"


// IDA_EA: 0x84E3790
// IDA_NAME: _ZN20Inter_CheckJoinGuild12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_CheckJoinGuild::dispatch_sig(CUser *,char *,int)
int Inter_CheckJoinGuild::dispatch_sig(CUser* user,
                                       char* payload,
                                       int payload_size) {
    if (!user || user->get_state() <= 2) {
        return 0;
    }

    PacketGuard packet;
    if (!oldsrv::guild_join_protocol::BuildCheckJoinGuildResponse(
            packet, payload, payload_size) ||
        user->Send(packet) != 1) {
        return 0;
    }
    return 0;
}

// IDA_EA: 0x84EE9EC
// IDA_NAME: _ZN20Inter_CheckJoinGuildC2Ev
// DEMANGLED: Inter_CheckJoinGuild::Inter_CheckJoinGuild(void)
Inter_CheckJoinGuild::Inter_CheckJoinGuild() {
}

// IDA_EA: 0x84F6768
// IDA_NAME: _ZN20Inter_CheckJoinGuildD2Ev
// DEMANGLED: Inter_CheckJoinGuild::~Inter_CheckJoinGuild()
// IDA_EA: 0x84F6798
// IDA_NAME: _ZN20Inter_CheckJoinGuildD0Ev
// DEMANGLED: Inter_CheckJoinGuild::~Inter_CheckJoinGuild()
Inter_CheckJoinGuild::~Inter_CheckJoinGuild() {
}

// IDA_EA: 0x84E3ACE
// IDA_NAME: _ZN19Inter_JoinGuildInfo12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_JoinGuildInfo::dispatch_sig(CUser *,char *,int)
int Inter_JoinGuildInfo::dispatch_sig(CUser* user,
                                      char* payload,
                                      int payload_size) {
    if (!user || user->get_state() <= 2) {
        return 0;
    }

    PacketGuard packet;
    if (!oldsrv::guild_join_protocol::BuildJoinGuildInfoNotification(
            packet, payload, payload_size) ||
        user->Send(packet) != 1) {
        return 0;
    }
    return 0;
}

// IDA_EA: 0x84EEA24
// IDA_NAME: _ZN19Inter_JoinGuildInfoC2Ev
// DEMANGLED: Inter_JoinGuildInfo::Inter_JoinGuildInfo(void)
Inter_JoinGuildInfo::Inter_JoinGuildInfo() {
}

// IDA_EA: 0x84F66CC
// IDA_NAME: _ZN19Inter_JoinGuildInfoD2Ev
// DEMANGLED: Inter_JoinGuildInfo::~Inter_JoinGuildInfo()
// IDA_EA: 0x84F66FC
// IDA_NAME: _ZN19Inter_JoinGuildInfoD0Ev
// DEMANGLED: Inter_JoinGuildInfo::~Inter_JoinGuildInfo()
Inter_JoinGuildInfo::~Inter_JoinGuildInfo() {
}

// IDA_EA: 0x84E3C60
// IDA_NAME: _ZN19Inter_GuildJoinList12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_GuildJoinList::dispatch_sig(CUser *,char *,int)
int Inter_GuildJoinList::dispatch_sig(CUser* user,
                                      char* payload,
                                      int payload_size) {
    if (!user || user->get_state() <= 2) {
        return 0;
    }

    PacketGuard packet;
    if (!oldsrv::guild_join_protocol::BuildGuildJoinListResponse(
            packet, payload, payload_size) ||
        user->Send(packet) != 1) {
        return 0;
    }
    return 0;
}

// IDA_EA: 0x84EEA5C
// IDA_NAME: _ZN19Inter_GuildJoinListC2Ev
// DEMANGLED: Inter_GuildJoinList::Inter_GuildJoinList(void)
Inter_GuildJoinList::Inter_GuildJoinList() {
}

// IDA_EA: 0x84F667E
// IDA_NAME: _ZN19Inter_GuildJoinListD2Ev
// DEMANGLED: Inter_GuildJoinList::~Inter_GuildJoinList()
// IDA_EA: 0x84F66AE
// IDA_NAME: _ZN19Inter_GuildJoinListD0Ev
// DEMANGLED: Inter_GuildJoinList::~Inter_GuildJoinList()
Inter_GuildJoinList::~Inter_GuildJoinList() {
}

// IDA_EA: 0x84E3924
// IDA_NAME: _ZN22Inter_RequestJoinGuild12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_RequestJoinGuild::dispatch_sig(CUser *,char *,int)
int Inter_RequestJoinGuild::dispatch_sig(CUser* user,
                                         char* payload,
                                         int payload_size) {
    if (!user || user->get_state() <= 2) {
        return 0;
    }

    PacketGuard packet;
    if (!oldsrv::guild_join_protocol::BuildRequestJoinGuildResponse(
            packet, payload, payload_size) ||
        user->Send(packet) != 1) {
        return 0;
    }
    return 0;
}

// IDA_EA: 0x84EEA08
// IDA_NAME: _ZN22Inter_RequestJoinGuildC2Ev
// DEMANGLED: Inter_RequestJoinGuild::Inter_RequestJoinGuild(void)
Inter_RequestJoinGuild::Inter_RequestJoinGuild() {}

// IDA_EA: 0x84F671A
// IDA_NAME: _ZN22Inter_RequestJoinGuildD2Ev
// DEMANGLED: Inter_RequestJoinGuild::~Inter_RequestJoinGuild()
// IDA_EA: 0x84F674A
// IDA_NAME: _ZN22Inter_RequestJoinGuildD0Ev
// DEMANGLED: Inter_RequestJoinGuild::~Inter_RequestJoinGuild()
Inter_RequestJoinGuild::~Inter_RequestJoinGuild() {}

// IDA_EA: 0x84E34BA
// IDA_NAME: _ZN24Inter_AddGuildFundResult12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_AddGuildFundResult::dispatch_sig(CUser *,char *,int)
int Inter_AddGuildFundResult::dispatch_sig(CUser* user,
                                           char* payload,
                                           int payload_size) {
    if (user->get_state() <= 2 ||
        payload_size < static_cast<int>(sizeof(Packet_Add_Guild_Fund_Result))) {
        return 0;
    }

    const Packet_Add_Guild_Fund_Result& result =
        *reinterpret_cast<const Packet_Add_Guild_Fund_Result*>(payload);
    if (result.charac_no != static_cast<unsigned int>(user->getCurCharacNo())) {
        return 0;
    }
    if (result.result_code != 0) {
        user->getCurCharacInvenW()->gain_money(
            result.refund_amount,
            static_cast<eMoneyAddReason>(29),
            true,
            0);
        user->SendCmdErrorPacket(ENUM_CMDPACKET_DONATE_GUILD_FUND,
                                 result.result_code);
    } else {
        user->SendCmdOkPacket(ENUM_CMDPACKET_DONATE_GUILD_FUND);
    }
    return 0;
}

// IDA_EA: 0x84EE9B4
// IDA_NAME: _ZN24Inter_AddGuildFundResultC2Ev
// DEMANGLED: Inter_AddGuildFundResult::Inter_AddGuildFundResult(void)
Inter_AddGuildFundResult::Inter_AddGuildFundResult() {}

// IDA_EA: 0x84F6804
// IDA_NAME: _ZN24Inter_AddGuildFundResultD2Ev
// DEMANGLED: Inter_AddGuildFundResult::~Inter_AddGuildFundResult()
// IDA_EA: 0x84F6834
// IDA_NAME: _ZN24Inter_AddGuildFundResultD0Ev
// DEMANGLED: Inter_AddGuildFundResult::~Inter_AddGuildFundResult()
Inter_AddGuildFundResult::~Inter_AddGuildFundResult() {}
