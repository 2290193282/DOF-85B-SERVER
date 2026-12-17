#include "old_game/player/session/packet_dispatcher_return_select_character.h"

#include "infra/log/format/trace.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/core/session_transition_protocol.h"

// IDA_EA: 0x81FD25C
// IDA_NAME: _ZN34DisPatcher_ReturnToSelectCharacter12dispatch_sigEP5CUserR9PacketBuf
// DEMANGLED: DisPatcher_ReturnToSelectCharacter::dispatch_sig(CUser *,PacketBuf &)
int DisPatcher_ReturnToSelectCharacter::dispatch_sig(CUser* user,
                                                      PacketBuf& packet) {
    if (!session_transition_protocol::ReadReturnSelectCharacterRequest(packet)) {
        LogManager::logFormat(
            1,
            "packet_dispatcher_return_select_character.cpp",
            "virtual int DisPatcher_ReturnToSelectCharacter::dispatch_sig(CUser*, PacketBuf&)",
            0,
            "CMD7 malformed request: expected empty body");
        return 0;
    }

    // The target rejection body {0,19} is proven for both authoritative
    // transition guards.  Malformed frames above are dropped without guessing
    // a protocol error code.
    if (!user) {
        return 0;
    }

    PacketGuard response;
    if (user->get_state() <= 2 || user->getCurCharacVill() == 7u) {
        if (session_transition_protocol::BuildCommandFailure(
                response, ENUM_CMDPACKET_RETURN_SELECT_CHARACTER, 19u)) {
            user->Send(response);
        }
        return 0;
    }

    // Prepare the complete success envelope before ReturnToSelectCharacList
    // performs its irreversible persistence, world-removal, and state commit.
    // A codec/finalization failure therefore leaves the live session untouched
    // and makes the empty CMD7 request safely retryable.
    if (!session_transition_protocol::BuildCommandSuccess(
            response, ENUM_CMDPACKET_RETURN_SELECT_CHARACTER)) {
        return 0;
    }

    user->ReturnToSelectCharacList(false);
    if (user->get_state() != 2) {
        PacketGuard rejected;
        if (session_transition_protocol::BuildCommandFailure(
                rejected, ENUM_CMDPACKET_RETURN_SELECT_CHARACTER, 19u)) {
            user->Send(rejected);
        }
        return 0;
    }

    // CUser::Send preserves the existing hard-send-failure contract: the
    // transport path disconnects the now-transitioned session on a negative
    // send result instead of attempting to roll irreversible cleanup back.
    user->Send(response);
    return 0;
}

// IDA_EA: 0x8233490
// IDA_NAME: _ZN34DisPatcher_ReturnToSelectCharacter4readER9PacketBufR8MSG_BASE
// DEMANGLED: DisPatcher_ReturnToSelectCharacter::read(PacketBuf &,MSG_BASE &)
int DisPatcher_ReturnToSelectCharacter::read(PacketBuf& packet,
                                              MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

// IDA_EA: 0x823349A
// IDA_NAME: _ZN34DisPatcher_ReturnToSelectCharacter7processEP5CUserR8MSG_BASER9ParamBase
// DEMANGLED: DisPatcher_ReturnToSelectCharacter::process(CUser *,MSG_BASE &,ParamBase &)
int DisPatcher_ReturnToSelectCharacter::process(CUser* user,
                                                 MSG_BASE& message,
                                                 ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}

// IDA_EA: 0x8243726 / 0x8243756
DisPatcher_ReturnToSelectCharacter::~DisPatcher_ReturnToSelectCharacter() {}

// IDA_EA: 0x85959E0
DisPatcher_ReturnToSelectCharacter::DisPatcher_ReturnToSelectCharacter()
    : IPacketDispatcher<MSG_BASE, ParamBase, static_cast<ch_state>(0)>() {}
