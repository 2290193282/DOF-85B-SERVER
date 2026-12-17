#ifndef OLDSRV_OLD_DATA_PVF_MAP_DATAMANAGER_DUNGEON_RUNTIME_H_
#define OLDSRV_OLD_DATA_PVF_MAP_DATAMANAGER_DUNGEON_RUNTIME_H_

#include <stdint.h>

#include <vector>

class CUser;

namespace dungeon_runtime {

// ABI-safe projection of one DungeonInCountInfo.etc row.  The registry is
// owned by map_runtime.cpp; no CDungeon/STDungeonScript layout is extended.
struct InCountRecord {
    int channel_type;
    int dungeon_index;
    int maximum_count;
    int reset_value;
};

// Typed 0828 [map move monster] row recovered from the IDA 9.1 client
// ImportDungeonScript owner.  The client groups repeated keys and accumulates
// the record+0x18 value, but no post-import client selector was found.  Server projection
// therefore admits a group only when every non-accumulator field is identical
// and materializes that common projection exactly once.
struct MapMoveMonster {
    int group;
    int monster_id;
    int level;
    int enabled;
    int spawn_mode;
    int position_x;
    int position_y;
    int value_18;
    int aggregate_value;
    int specific_drop_count;
    int random_drop_count;
    int value_24;
    int rank;
    int special_class;
    int tail_value;
};

// Ordered PVF registry queries.  The limited list contains only rows whose
// dungeon script declares the recovered Golden-Commerce mechanism.
bool GetInCountRecords(std::vector<InCountRecord>* records);
bool GetLimitedInCountRecords(std::vector<InCountRecord>* records);
// CN carrier family only; exact four PVF paths, not every unowned count row.
bool GetCarrierInCountRecords(std::vector<InCountRecord>* records);
bool IsCarrierDungeon(int dungeon_index);
// Persistent per-character daily entries: carrier family plus GothLoli Party.
// Separate from the legacy dungeon8 bit field and account-shared quotas.
bool IsGothLoliDungeon(int dungeon_index);
bool GetDailyEntryQuotaRecords(std::vector<InCountRecord>* records);
bool GetLostLandInCountRecord(InCountRecord* record);
bool IsLostLandDungeon(int dungeon_index);
int GetInCountMaximum(int dungeon_index);
bool IsLimitedInCountDungeon(int dungeon_index);

// Recovered DGN metadata/selection queries.
bool IsPowerWarDungeon(int dungeon_index);
bool IsGoldenCommerceDungeon(int dungeon_index);
bool IsMoveMapEvenEnemyDungeon(int dungeon_index);
bool GetFixedDifficulty(int dungeon_index, int* difficulty);
bool GetMapMoveMonsterProjection(int dungeon_index,
                                 int group,
                                 MapMoveMonster* projection);

// Character-owned limited-entry state.  The implementation is a mutex-
// protected sidecar keyed by CUser/character identity and persists through
// the existing fixed-size SIG_LOAD/UPDATE_DIMENSION payload.
void BeginInCountLoad(CUser* user, uint32_t charac_no);
bool ApplyInCountLoad(CUser* user,
                      uint32_t charac_no,
                      uint8_t packed,
                      bool reset_for_today);
bool IsInCountLoaded(CUser* user);
bool GetRemainingInCount(CUser* user,
                         int dungeon_index,
                         int* maximum,
                         int* remaining);
bool TryConsumeInCount(CUser* user, int dungeon_index);
void ResetDailyInCount(CUser* user);
void MarkDailyResetPending(CUser* user);
bool IsInCountDirty(CUser* user);
bool PackInCountForSave(CUser* user, uint8_t* packed);
void MarkInCountSaved(CUser* user, uint8_t packed);
void ResetInCountUser(CUser* user);

}  // namespace dungeon_runtime

#endif  // OLDSRV_OLD_DATA_PVF_MAP_DATAMANAGER_DUNGEON_RUNTIME_H_
