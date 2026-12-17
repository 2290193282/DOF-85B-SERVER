#include "old_game/social/guild/guild_double_check_inter_receivers.h"

#include "old_game/social/guild/guild_create_wire.h"
#include "old_game/social/guild/guild_create_transaction.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"

namespace {

bool SendGuildDuplicateCheckResult(CUser* user,
                                   int command_id,
                                   bool success,
                                   unsigned char error_code) {
    if (!user) {
        return false;
    }
    PacketGuard packet;
    if (!oldsrv::guild_create_wire::PutCommandStatus(
            packet, command_id, success, error_code) ||
        !oldsrv::guild_create_wire::Finalize(packet)) {
        return false;
    }
    return user->Send(packet) == 1;
}

}  // namespace


// IDA_EA: 0x84EDAB8
// IDA_NAME: _ZN28Inter_DBCheckDoubleGuildNameC2Ev
// DEMANGLED: Inter_DBCheckDoubleGuildName::Inter_DBCheckDoubleGuildName(void)
Inter_DBCheckDoubleGuildName::Inter_DBCheckDoubleGuildName() {
}

// IDA_EA: 0x84F9174
// IDA_NAME: _ZN28Inter_DBCheckDoubleGuildNameD2Ev
// DEMANGLED: Inter_DBCheckDoubleGuildName::~Inter_DBCheckDoubleGuildName()
// IDA_EA: 0x84F91A4
// IDA_NAME: _ZN28Inter_DBCheckDoubleGuildNameD0Ev
// DEMANGLED: Inter_DBCheckDoubleGuildName::~Inter_DBCheckDoubleGuildName()
Inter_DBCheckDoubleGuildName::~Inter_DBCheckDoubleGuildName() {
}

// IDA_EA: 0x84D347E
// IDA_NAME: _ZN28Inter_DBCheckDoubleGuildName12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_DBCheckDoubleGuildName::dispatch_sig(CUser *,char *,int)
int Inter_DBCheckDoubleGuildName::dispatch_sig(CUser* user,
                                               char* payload,
                                               int payload_size) {
    if (!user) {
        return 0;
    }
    const bool session_ready =
        user->get_state() > 2 && user->getCurCharacR();
    const bool matches_pending_candidate =
        oldsrv::guild_create_transaction::ConsumeDuplicateCheck(
            user,
            oldsrv::guild_create_transaction::
                GUILD_CREATE_DUPLICATE_CHECK_NAME,
            session_ready ? user->getCreateGuildName() : 0);
    if (!payload || payload_size != 1 || !session_ready ||
        !matches_pending_candidate) {
        return 0;
    }

    const unsigned char result =
        *reinterpret_cast<const unsigned char*>(payload);
    if (result == 2u) {
        SendGuildDuplicateCheckResult(
            user, ENUM_CMDPACKET_CHECK_GUILD_NAME_DOUBLE, false, 107u);
        return 0;
    }
    if (result != 1u ||
        !SendGuildDuplicateCheckResult(
            user, ENUM_CMDPACKET_CHECK_GUILD_NAME_DOUBLE, true, 0u)) {
        return 0;
    }
    user->setGuildCreateFlag(2);
    return 0;
}

// IDA_EA: 0x84EDAD4
// IDA_NAME: _ZN31Inter_DBCheckDoubleGuildAddressC2Ev
// DEMANGLED: Inter_DBCheckDoubleGuildAddress::Inter_DBCheckDoubleGuildAddress(void)
Inter_DBCheckDoubleGuildAddress::Inter_DBCheckDoubleGuildAddress() {
}

// IDA_EA: 0x84F9126
// IDA_NAME: _ZN31Inter_DBCheckDoubleGuildAddressD2Ev
// DEMANGLED: Inter_DBCheckDoubleGuildAddress::~Inter_DBCheckDoubleGuildAddress()
// IDA_EA: 0x84F9156
// IDA_NAME: _ZN31Inter_DBCheckDoubleGuildAddressD0Ev
// DEMANGLED: Inter_DBCheckDoubleGuildAddress::~Inter_DBCheckDoubleGuildAddress()
Inter_DBCheckDoubleGuildAddress::~Inter_DBCheckDoubleGuildAddress() {
}

// IDA_EA: 0x84D358E
// IDA_NAME: _ZN31Inter_DBCheckDoubleGuildAddress12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_DBCheckDoubleGuildAddress::dispatch_sig(CUser *,char *,int)
int Inter_DBCheckDoubleGuildAddress::dispatch_sig(CUser* user,
                                                  char* payload,
                                                  int payload_size) {
    if (!user) {
        return 0;
    }
    const bool session_ready =
        user->get_state() > 2 && user->getCurCharacR();
    const bool matches_pending_candidate =
        oldsrv::guild_create_transaction::ConsumeDuplicateCheck(
            user,
            oldsrv::guild_create_transaction::
                GUILD_CREATE_DUPLICATE_CHECK_ADDRESS,
            session_ready ? user->getCreateGuildAddr() : 0);
    if (!payload || payload_size != 1 || !session_ready ||
        !matches_pending_candidate) {
        return 0;
    }

    const unsigned char result =
        *reinterpret_cast<const unsigned char*>(payload);
    if (result == 2u) {
        SendGuildDuplicateCheckResult(
            user,
            ENUM_CMDPACKET_CHECK_GUILD_ADDREASS_DOUBLE,
            false,
            111u);
        return 0;
    }
    if (result != 1u ||
        !SendGuildDuplicateCheckResult(
            user,
            ENUM_CMDPACKET_CHECK_GUILD_ADDREASS_DOUBLE,
            true,
            0u)) {
        return 0;
    }
    user->setGuildCreateFlag(4);
    return 0;
}
