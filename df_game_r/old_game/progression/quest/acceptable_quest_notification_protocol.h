#ifndef OLDSRV_OLD_GAME_PROGRESSION_QUEST_ACCEPTABLE_QUEST_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PROGRESSION_QUEST_ACCEPTABLE_QUEST_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketBuf;

namespace acceptable_quest_notification {

// Builds the complete ENUM_NOTIPACKET_ACCEPTABLE_QUEST_LIST body:
//   u8 character_level;
//   u16 quest_count;
//   repeat quest_count { u16 quest_id; }
// Invalid views, unrepresentable counts and write/finalize failures leave the
// destination packet unchanged.
bool BuildAcceptableQuestListNotification(PacketBuf& destination,
                                          uint8_t character_level,
                                          const uint16_t* quest_ids,
                                          size_t quest_count);

}  // namespace acceptable_quest_notification

#endif  // OLDSRV_OLD_GAME_PROGRESSION_QUEST_ACCEPTABLE_QUEST_NOTIFICATION_PROTOCOL_H_
