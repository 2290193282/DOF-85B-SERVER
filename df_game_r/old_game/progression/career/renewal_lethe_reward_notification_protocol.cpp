#include "old_game/progression/career/renewal_lethe_reward_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace renewal_lethe_reward_protocol {

static_assert(ENUM_NOTIPACKET_RENEWAL_LETHE_REWARD == 277,
              "RENEWAL_LETHE_REWARD notification id changed");

// CLIENT_IDA_EVIDENCE: handler 0x00B2EF50 performs no packet read and only
// displays the renewal-Lethe reward presentation when its UI object exists.
bool BuildRenewalLetheRewardNotification(PacketGuard& destination) {
    if (!destination.get()) return false;
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_RENEWAL_LETHE_REWARD) != 1 ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace renewal_lethe_reward_protocol
