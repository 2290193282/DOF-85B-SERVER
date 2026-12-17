#ifndef OLDSRV_OLD_GAME_ECONOMY_SHOP_NPC_FAVORABLE_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ECONOMY_SHOP_NPC_FAVORABLE_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketBuf;

namespace npc_favorable_notification_protocol {

struct NpcFavorEntry {
    uint16_t npc_id;
    uint16_t favor_value;
};

struct NpcMoodEntry {
    uint16_t npc_id;
    uint8_t mood_value;
};

bool BuildNpcFavorNotification(PacketBuf& packet,
                               const NpcFavorEntry* entries,
                               size_t entry_count);
bool BuildNpcMoodNotification(PacketBuf& packet,
                              const NpcMoodEntry* entries,
                              size_t entry_count);

bool AppendNpcMoodEntryBody(PacketBuf& packet, const NpcMoodEntry& entry);

}  // namespace npc_favorable_notification_protocol

#endif
