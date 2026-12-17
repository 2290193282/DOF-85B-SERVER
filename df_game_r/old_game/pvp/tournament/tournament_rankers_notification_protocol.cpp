#include "old_game/pvp/tournament/tournament_rankers_notification_protocol.h"

#include <limits.h>
#include <string.h>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace tournament_rankers_notification_protocol {

static_assert(ENUM_NOTIPACKET_TOURNAMENT_RANKERS == 690,
              "TOURNAMENT_RANKERS notification id changed");

// CLIENT_IDA_EVIDENCE: handler 0x00B33E50 executes exactly three iterations;
// each consumes u8 rank state and one LP encoded character name.
bool BuildTournamentRankersNotification(
    PacketGuard& destination,
    const TournamentRankerRecord records[kTournamentRankerCount]) {
    if (!destination.get() || !records) return false;
    for (size_t index = 0u; index < kTournamentRankerCount; ++index) {
        if (records[index].character_name_length > 255u ||
            records[index].character_name_length >
                static_cast<size_t>(INT_MAX) ||
            (records[index].character_name_length != 0u &&
             !records[index].character_name_cp936) ||
            (records[index].character_name_length != 0u &&
             memchr(records[index].character_name_cp936,
                    '\0', records[index].character_name_length) != 0)) {
            return false;
        }
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_TOURNAMENT_RANKERS) != 1) {
        return false;
    }
    for (size_t index = 0u; index < kTournamentRankerCount; ++index) {
        const TournamentRankerRecord& record = records[index];
        if (scratch.put_byte(static_cast<int>(record.rank_state)) != 1 ||
            scratch.put_int(
                static_cast<int>(record.character_name_length)) != 1 ||
            (record.character_name_length != 0u &&
             scratch.put_binary(record.character_name_cp936,
                                static_cast<int>(
                                    record.character_name_length)) != 1)) {
            return false;
        }
    }
    if (scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace tournament_rankers_notification_protocol
