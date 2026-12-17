#include "old_game/player/core/packet_dispatcher_human_certify.h"

#include "common/manager/global_tools.h"
#include "infra/network/packet/packet_guard.h"
#include "old_data/Login/security/human_certify_protocol.h"
#include "old_game/player/core/cuser.h"

// IDA_EA: 0x8596230
// IDA_NAME: _ZN23Dispatcher_HumanCertifyC2Ev
// DEMANGLED: Dispatcher_HumanCertify::Dispatcher_HumanCertify(void)
Dispatcher_HumanCertify::Dispatcher_HumanCertify()
    : IPacketDispatcher<MSG_BASE, ParamBase, static_cast<ch_state>(0)>() {}

// IDA_EA: 0x8242886
// IDA_NAME: _ZN23Dispatcher_HumanCertifyD2Ev
// DEMANGLED: Dispatcher_HumanCertify::~Dispatcher_HumanCertify()
// IDA_EA: 0x82428B6
// IDA_NAME: _ZN23Dispatcher_HumanCertifyD0Ev
// DEMANGLED: Dispatcher_HumanCertify::~Dispatcher_HumanCertify()
Dispatcher_HumanCertify::~Dispatcher_HumanCertify() {}

// IDA_EA: 0x82064D6
// IDA_NAME: _ZN23Dispatcher_HumanCertify12dispatch_sigEP5CUserR9PacketBuf
// DEMANGLED: Dispatcher_HumanCertify::dispatch_sig(CUser *,PacketBuf &)
int Dispatcher_HumanCertify::dispatch_sig(CUser* user, PacketBuf& packet) {
    static const char kDispatchSignature[] =
        "virtual int Dispatcher_HumanCertify::dispatch_sig(CUser*, PacketBuf&)";

    if (user->get_state() <= 2) {
        return LineFunc(40967, kDispatchSignature, 0, 0);
    }

    // DNF12 has two active CMD142 request grammars:
    //   text   = u32 byte_length + code-page bytes + u16 verification_data
    //   choice = u8 selected_count + selected_count * u8 selected_value
    // The client no longer sends the 0828 answer-mode discriminator.  Until
    // the authoritative challenge-context owner and choice verifier are
    // restored, parsing either grammar here could reinterpret attacker input
    // as the other grammar.  Reject atomically: do not consume a partial body,
    // release deferred mail, reset counters, or persist an answer result.  The
    // exact target failure envelope makes the rejection observable without
    // ever granting certification.
    (void)packet;
    user->setHumanCertified(false);
    PacketGuard response;
    if (!human_certify::BuildReplyFailureResponse(
            response, human_certify::kUnavailableError)) {
        return LineFunc(40995, kDispatchSignature, 0, 0);
    }
    user->Send(response);
    return 0;
}

// IDA_EA: 0x82338C6
// IDA_NAME: _ZN23Dispatcher_HumanCertify4readER9PacketBufR8MSG_BASE
// DEMANGLED: Dispatcher_HumanCertify::read(PacketBuf &,MSG_BASE &)
int Dispatcher_HumanCertify::read(PacketBuf& packet, MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

// IDA_EA: 0x82338D0
// IDA_NAME: _ZN23Dispatcher_HumanCertify7processEP5CUserR8MSG_BASER9ParamBase
// DEMANGLED: Dispatcher_HumanCertify::process(CUser *,MSG_BASE &,ParamBase &)
int Dispatcher_HumanCertify::process(CUser* user,
                                     MSG_BASE& message,
                                     ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}
