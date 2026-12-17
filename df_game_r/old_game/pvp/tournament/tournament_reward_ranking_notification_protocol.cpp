#include "old_game/pvp/tournament/tournament_reward_ranking_notification_protocol.h"

#include <limits.h>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace tournament {
namespace {

static_assert(ENUM_NOTIPACKET_TOURNAMENT_REWARD_CHARACTER_RANKING == 688,
              "TOURNAMENT_REWARD_CHARACTER_RANKING notification id changed");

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

bool IsRecordValid(const RewardCharacterRankingRecord& record) {
    return record.character_name_length <=
               static_cast<size_t>(kMaximumTournamentCharacterNameBytes) &&
           record.character_name_length <= static_cast<size_t>(INT_MAX) &&
           (record.character_name_length == 0u ||
            record.character_name_cp936 != 0);
}

}  // namespace

// CLIENT_IDA_EVIDENCE: HandleTournamentRewardCharacterRankingNotification
// @ 0x00B338D0 reads u8 count, then the declared record fields in order.  The
// twelve i32 values are consumed by a fixed loop; no later packet read occurs.
bool BuildTournamentRewardCharacterRankingNotification(
    PacketGuard& destination,
    const RewardCharacterRankingRecord* records,
    size_t record_count) {
    if (!destination.get() ||
        record_count > kMaximumTournamentRewardRankingRecords ||
        (record_count != 0u && !records)) {
        return false;
    }
    for (size_t index = 0u; index < record_count; ++index) {
        if (!IsRecordValid(records[index])) {
            return false;
        }
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_TOURNAMENT_REWARD_CHARACTER_RANKING) != 1 ||
        scratch.put_byte(static_cast<int>(record_count)) != 1) {
        return false;
    }
    for (size_t index = 0u; index < record_count; ++index) {
        const RewardCharacterRankingRecord& record = records[index];
        if (scratch.put_byte(static_cast<int>(record.ranking_slot)) != 1 ||
            scratch.put_int(
                static_cast<int>(record.character_name_length)) != 1 ||
            (record.character_name_length != 0u &&
             scratch.put_binary(
                 record.character_name_cp936,
                 static_cast<int>(record.character_name_length)) != 1) ||
            scratch.put_byte(static_cast<int>(record.opaque_value_0)) != 1 ||
            scratch.put_byte(static_cast<int>(record.opaque_value_1)) != 1 ||
            scratch.put_byte(static_cast<int>(record.opaque_value_2)) != 1 ||
            scratch.put_byte(static_cast<int>(record.opaque_value_3)) != 1) {
            return false;
        }
        for (size_t value = 0u;
             value < static_cast<size_t>(kTournamentRewardValueCount);
             ++value) {
            if (scratch.put_int(record.reward_values[value]) != 1) {
                return false;
            }
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace tournament
