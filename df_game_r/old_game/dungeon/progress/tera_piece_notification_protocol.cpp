#include "old_game/dungeon/progress/tera_piece_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace tera_piece_notification_protocol {
namespace {

static_assert(ENUM_NOTIPACKET_TERA_PIECE_RANK_INFO == 866,
              "TERA_PIECE_RANK_INFO notification id changed");
static_assert(ENUM_NOTIPACKET_TERA_PIECE_CLEAR_INFO == 867,
              "TERA_PIECE_CLEAR_INFO notification id changed");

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

}  // namespace

// CLIENT_IDA_EVIDENCE: HandleNotiTeraPieceRankInfo @ 0x00B48390 reads a
// fixed 36-byte body.  It pairs column_0[n], column_1[n], column_2[n] for
// n=0..2 when populating the presentation model.
bool BuildTeraPieceRankInfoNotification(PacketGuard& destination,
                                        const TeraPieceRankInfo& info) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    bool built = scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                                    ENUM_NOTIPACKET_TERA_PIECE_RANK_INFO) == 1;
    for (int index = 0; built && index < kTeraPieceRankEntryCount; ++index) {
        built = scratch.put_int(static_cast<int>(info.column_0[index])) == 1;
    }
    for (int index = 0; built && index < kTeraPieceRankEntryCount; ++index) {
        built = scratch.put_int(static_cast<int>(info.column_1[index])) == 1;
    }
    for (int index = 0; built && index < kTeraPieceRankEntryCount; ++index) {
        built = scratch.put_int(static_cast<int>(info.column_2[index])) == 1;
    }
    if (!built) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiTeraPieceClearInfo @ 0x00B4C110 reads one
// i32 and performs no later packet read.
bool BuildTeraPieceClearInfoNotification(PacketGuard& destination,
                                         int32_t clear_value) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_TERA_PIECE_CLEAR_INFO) != 1 ||
        scratch.put_int(static_cast<int>(clear_value)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace tera_piece_notification_protocol
