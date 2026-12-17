#include "old_game/social/party/gold_skill_packet_dispatcher.h"

#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "old_game/player/core/cuser.h"
#include "old_game/social/party/card_selection_gold_skill_protocol.h"

#include <stdint.h>

namespace {

const uint8_t kGoldSkillOwnerUnavailableError = 1u;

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

Dispatcher_UseGoldSkill::Dispatcher_UseGoldSkill()
    : IPacketDispatcher<MSG_BASE, ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_UseGoldSkill::~Dispatcher_UseGoldSkill() {}

int Dispatcher_UseGoldSkill::dispatch_sig(CUser* user, PacketBuf& packet) {
    card_selection_gold_skill_protocol::GoldSkillRequest request;
    (void)card_selection_gold_skill_protocol::ReadGoldSkillRequest(
        packet, &request);

    // A valid 14-byte request is not authorization to mutate dungeon state.
    // The capability stays closed until an official transaction/persistence
    // owner is recovered, but the registered client command receives a valid
    // common failure response instead of falling through an empty slot.
    if (user) {
        PacketBuf storage;
        if (card_selection_gold_skill_protocol::BuildGoldSkillFailureResponse(
                storage, kGoldSkillOwnerUnavailableError)) {
            PacketGuard response(&storage);
            (void)user->Send(response);
        }
    }
    return 0;
}

int Dispatcher_UseGoldSkill::read(PacketBuf& packet, MSG_BASE& message) {
    return ReadUnused(packet, message);
}

int Dispatcher_UseGoldSkill::process(CUser* user,
                                     MSG_BASE& message,
                                     ParamBase& param) {
    return ProcessUnused(user, message, param);
}
