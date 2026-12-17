#ifndef OLDSRV_OLD_GAME_DUNGEON_INSTANCE_DUNGEON_EVENT_STORY_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_DUNGEON_INSTANCE_DUNGEON_EVENT_STORY_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;

namespace dungeon_event_story {

bool BuildDungeonEventStoryPauseNotification(PacketBuf& destination,
                                              uint16_t user_unique_id,
                                              uint8_t pause_state,
                                              uint8_t story_type);

}  // namespace dungeon_event_story

#endif  // OLDSRV_OLD_GAME_DUNGEON_INSTANCE_DUNGEON_EVENT_STORY_NOTIFICATION_PROTOCOL_H_
