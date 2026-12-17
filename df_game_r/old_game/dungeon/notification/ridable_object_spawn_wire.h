#ifndef OLDSRV_OLD_GAME_DUNGEON_NOTIFICATION_RIDABLE_OBJECT_SPAWN_WIRE_H_
#define OLDSRV_OLD_GAME_DUNGEON_NOTIFICATION_RIDABLE_OBJECT_SPAWN_WIRE_H_

#include <stdint.h>

namespace dungeon {
namespace notification {

enum RidableObjectSpawnKind {
    kRidableSpawnMonster = 0,
    kRidableSpawnPassiveObject = 1
};

// Shared 20-byte record for NOTI29's room-local randomized-object groups and
// NOTI296's standalone spawn. The target queue consumer @0x01097CE0 branches
// on word 4: 0 selects the monster constructor, 1 the passive-object path.
// This word belongs to PVF RidableObject+0x18, never the server reveal state.
struct RidableObjectSpawnFields {
    int32_t position_x;   // map-space pixel X (not the maze grid X)
    int32_t position_y;   // map-space pixel Y (not the maze grid Y)
    int32_t template_id;  // Monster.lst or PassiveObject.lst, selected by kind
    int32_t team;         // PVF team: character 0, monster 100, neutral 200
    int32_t object_kind;  // 0 monster / 1 passive object, independent of state
};

static_assert(sizeof(RidableObjectSpawnFields) == 20u,
              "CN randomized-object spawn record must remain five i32 words");

template <typename Packet>
bool WriteRidableObjectSpawnFields(Packet& packet,
                                   const RidableObjectSpawnFields& fields) {
    if (fields.object_kind != kRidableSpawnMonster &&
        fields.object_kind != kRidableSpawnPassiveObject) {
        return false;
    }
    return packet.put_int(fields.position_x) == 1 &&
           packet.put_int(fields.position_y) == 1 &&
           packet.put_int(fields.template_id) == 1 &&
           packet.put_int(fields.team) == 1 &&
           packet.put_int(fields.object_kind) == 1;
}

}  // namespace notification
}  // namespace dungeon

#endif
