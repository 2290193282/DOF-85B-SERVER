#include "old_game/activity/schedule/marble_dice_packet_dispatchers.h"

#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "old_game/activity/schedule/marble_dice_protocol.h"
#include "old_game/player/core/cuser.h"

#include <stdint.h>

namespace {

const uint16_t kMarbleDiceOwnerUnavailableError = 1u;

typedef bool (*FailureBuilder)(PacketGuard&, uint16_t);

void SendOwnerUnavailable(CUser* user, FailureBuilder build_failure) {
    if (!user || !build_failure) {
        return;
    }

    PacketBuf storage;
    PacketGuard response(&storage);
    if (build_failure(response, kMarbleDiceOwnerUnavailableError)) {
        (void)user->Send(response);
    }
}

int ReadUnused(PacketBuf& packet, MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

int ProcessUnused(CUser* user, MSG_BASE& message, ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}

}  // namespace

Dispatcher_MarbleDiceInfo::Dispatcher_MarbleDiceInfo()
    : IPacketDispatcher<MSG_BASE, ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_MarbleDiceInfo::~Dispatcher_MarbleDiceInfo() {}

int Dispatcher_MarbleDiceInfo::dispatch_sig(CUser* user,
                                             PacketBuf& packet) {
    // CLIENT_IDA_EVIDENCE: sender 0x0095D380 emits an empty CMD880 request.
    // Decode the exact tail even though both valid and malformed requests are
    // rejected while the event owner is unavailable.
    (void)activity::marble_dice::ReadInfoRequest(packet);
    SendOwnerUnavailable(
        user, activity::marble_dice::BuildInfoFailureResponse);
    return 0;
}

int Dispatcher_MarbleDiceInfo::read(PacketBuf& packet,
                                    MSG_BASE& message) {
    return ReadUnused(packet, message);
}

int Dispatcher_MarbleDiceInfo::process(CUser* user,
                                       MSG_BASE& message,
                                       ParamBase& param) {
    return ProcessUnused(user, message, param);
}

Dispatcher_MarbleDiceThrow::Dispatcher_MarbleDiceThrow()
    : IPacketDispatcher<MSG_BASE, ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_MarbleDiceThrow::~Dispatcher_MarbleDiceThrow() {}

int Dispatcher_MarbleDiceThrow::dispatch_sig(CUser* user,
                                              PacketBuf& packet) {
    // CLIENT_IDA_EVIDENCE: sender 0x0095A450 emits exactly fourteen bytes.
    activity::marble_dice::ThrowRequest request = {};
    (void)activity::marble_dice::ReadThrowRequest(packet, &request);
    SendOwnerUnavailable(
        user, activity::marble_dice::BuildThrowFailureResponse);
    return 0;
}

int Dispatcher_MarbleDiceThrow::read(PacketBuf& packet,
                                     MSG_BASE& message) {
    return ReadUnused(packet, message);
}

int Dispatcher_MarbleDiceThrow::process(CUser* user,
                                        MSG_BASE& message,
                                        ParamBase& param) {
    return ProcessUnused(user, message, param);
}

Dispatcher_MarbleDiceExit::Dispatcher_MarbleDiceExit()
    : IPacketDispatcher<MSG_BASE, ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_MarbleDiceExit::~Dispatcher_MarbleDiceExit() {}

int Dispatcher_MarbleDiceExit::dispatch_sig(CUser* user,
                                             PacketBuf& packet) {
    // CLIENT_IDA_EVIDENCE: sender 0x0095A8A0 emits an empty CMD882 request.
    (void)activity::marble_dice::ReadExitRequest(packet);
    SendOwnerUnavailable(
        user, activity::marble_dice::BuildExitFailureResponse);
    return 0;
}

int Dispatcher_MarbleDiceExit::read(PacketBuf& packet,
                                    MSG_BASE& message) {
    return ReadUnused(packet, message);
}

int Dispatcher_MarbleDiceExit::process(CUser* user,
                                       MSG_BASE& message,
                                       ParamBase& param) {
    return ProcessUnused(user, message, param);
}
