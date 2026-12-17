#ifndef DF_GAME_R_OLD_GAME_PVP_BATTLEFIELD_WAR_ROOM_PACKET_TRANSACTION_H_
#define DF_GAME_R_OLD_GAME_PVP_BATTLEFIELD_WAR_ROOM_PACKET_TRANSACTION_H_

namespace war_room_packet_transaction {

// Production packet/state boundary shared with the focused fault-injection
// harness.  The commit callback is unreachable unless both the complete wire
// writer and the finalizer report success.
template <typename Writer, typename Finalizer, typename Committer>
bool PrepareFinalizeCommit(Writer writer,
                           Finalizer finalizer,
                           Committer committer) {
    if (!writer()) return false;
    if (!finalizer()) return false;
    committer();
    return true;
}

}  // namespace war_room_packet_transaction

#endif  // DF_GAME_R_OLD_GAME_PVP_BATTLEFIELD_WAR_ROOM_PACKET_TRANSACTION_H_
