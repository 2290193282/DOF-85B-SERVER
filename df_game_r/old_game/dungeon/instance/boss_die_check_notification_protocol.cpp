#include "old_game/dungeon/instance/boss_die_check_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace dungeon {
namespace {

static_assert(ENUM_NOTIPACKET_BOSS_DIE_CHECK == 115,
              "BOSS_DIE_CHECK notification id changed");

bool FinalizeAndCommit(PacketGuard& destination, PacketGuard& scratch) {
    if (!destination.get() || !scratch.get() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }

    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool Begin(PacketGuard& scratch) {
    return scratch.get() &&
           scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                              ENUM_NOTIPACKET_BOSS_DIE_CHECK) == 1;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: HandleNotiBossDieCheck @ 0x00B35900 reads accepted
// first.  The zero branch reads exactly one u8 result_code and returns.
bool BuildBossDieCheckFailureNotification(PacketGuard& destination,
                                          uint8_t result_code) {
    if (!destination.get() || result_code == 0u) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!Begin(scratch) || scratch.put_byte(0) != 1 ||
        scratch.put_byte(static_cast<int>(result_code)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiBossDieCheck @ 0x00B35900 reads accepted
// first.  The nonzero branch then reads u8 map_order_depleted and u16
// monster_unique_id; no later packet read occurs.
bool BuildBossDieCheckSuccessNotification(
    PacketGuard& destination,
    uint8_t map_order_depleted,
    uint16_t acknowledged_monster_unique_id) {
    if (!destination.get() || map_order_depleted > 1u) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!Begin(scratch) || scratch.put_byte(1) != 1 ||
        scratch.put_byte(static_cast<int>(map_order_depleted)) != 1 ||
        scratch.put_short(
            static_cast<int>(acknowledged_monster_unique_id)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace dungeon
