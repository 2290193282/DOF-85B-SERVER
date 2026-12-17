#ifndef OLDSRV_DEATH_TOWER_ENTRY_H_
#define OLDSRV_DEATH_TOWER_ENTRY_H_
namespace WongWork { class CDeathTower; }
namespace death_tower_entry {
// 0 means started; otherwise the established CMD16 business error number.
// Catch the legacy ENUM_ERROR at its owner, without altering the shared
// packet exception policy or any CDeathTower object layout.
int TryStart(WongWork::CDeathTower& tower, int dungeon_index,
             char difficulty, int dungeon_mode);
}
#endif
