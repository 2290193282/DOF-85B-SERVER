#include "old_game/appearance/pet/creature.h"
#include "old_game/appearance/pet/creature_packet_wire.h"

#include "old_game/player/core/cuser.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"

namespace user_creature {

// IDA_EA: 0x83406FE
// IDA_NAME: _ZN13user_creature17CPacketRespondent26MakeNotipacketDiedCreatureEv
// DEMANGLED: user_creature::CPacketRespondent::MakeNotipacketDiedCreature(void)
int CPacketRespondent::MakeNotipacketDiedCreature() {
    send_on_destroy_ = false;
    if (!get() || !user_) {
        return 0;
    }
    clear();

    PacketGuard draft;
    if (!draft.get() ||
        draft.put_header(0, ENUM_NOTIPACKET_DIED_CREATURE) != 1 ||
        packet_wire::PutOwnerIdentity(
            draft, user_->get_unique_id()) != 1 ||
        packet_wire::FinalizeCreaturePacket(draft) != 1) {
        return 0;
    }
    get()->copy(*draft.get());
    send_on_destroy_ = true;
    return 1;
}

// IDA_EA: 0x8338536
// IDA_NAME: _ZN13user_creature9CCreature3DieEP5CUser
// DEMANGLED: user_creature::CCreature::Die(CUser *)
int CCreature::Die(CUser* user) {
    CPacketRespondent packet(user, 0, 0);
    packet.MakeNotipacketDiedCreature();
    packet.SendAll();
    return 1;
}

}  // namespace user_creature
