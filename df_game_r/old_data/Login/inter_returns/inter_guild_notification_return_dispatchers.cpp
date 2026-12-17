#include "old_data/Login/inter_returns/inter_guild_notification_return_dispatchers.h"

#include <cstring>
#include <stdint.h>

#include "common/manager/global_tools.h"
#include "infra/log/format/trace.h"
#include "old_game/economy/mail/mailbox_wire_contract.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"

namespace {

uint32_t ReadU32(const char* payload, int offset) {
    uint32_t value = 0;
    std::memcpy(&value, payload + offset, sizeof(value));
    return value;
}

bool IsTargetUser(CUser* user, const char* payload, int source_line,
                  const char* function_name) {
    const int actual = user->get_charac_no(-1);
    const int expected = static_cast<int>(ReadU32(payload, 10));
    if (actual == expected) return true;
    LogManager::logFormat(1, "InterDispatcher.cpp", function_name, source_line,
                          "GUILD/MEMBER Inter return: pUser->get_charac_no(%d) != recv->m_uCharID(%d)",
                          actual, expected);
    return false;
}

}  // namespace

// IDA_EA: 0x84D28CA
// IDA_NAME: _ZN22Inter_ReplyGuildLetter12dispatch_sigEP5CUserPci
int Inter_ReplyGuildLetter::dispatch_sig(CUser* user,
                                         char* payload,
                                         int payload_size) {
    // The guild reply reads a u32 character id at +10 and the CMD94 error at
    // +18.  Reject a truncated inter-server frame before either read.
    if (!user || !payload || payload_size < 19 || !user->get_state() ||
        !IsTargetUser(user, payload, 0x3340,
            "virtual int Inter_ReplyGuildLetter::dispatch_sig(CUser*, char*, int)")) return 0;
    PacketGuard reply;
    const unsigned char error_code =
        static_cast<unsigned char>(payload[18]);
    if (reply.put_header(ENUM_PACKETCLASS_CMDPACKET,
                         ENUM_CMDPACKET_MAILBOX_SEND) != 1 ||
        !mailbox_wire::PutMailboxSendResult(reply, error_code) ||
        reply.finalize(true) == 0 || !reply.is_finallized()) {
        return LineFunc(
            0x3345,
            "virtual int Inter_ReplyGuildLetter::dispatch_sig(CUser*, char*, int)",
            error_code,
            static_cast<unsigned int>(user->get_acc_id()));
    }
    if (user->Send(reply) != 1) {
        return LineFunc(
            0x3346,
            "virtual int Inter_ReplyGuildLetter::dispatch_sig(CUser*, char*, int)",
            error_code,
            static_cast<unsigned int>(user->get_acc_id()));
    }
    return 0;
}
// IDA_EA: 0x84ED94C / 0x84F9432 / 0x84F9462
Inter_ReplyGuildLetter::Inter_ReplyGuildLetter() : ISigDispatcher() {}
Inter_ReplyGuildLetter::~Inter_ReplyGuildLetter() {}
