#ifndef OLDSRV_DATAMANAGER_WORLD_DROP_SCRIPT_H_
#define OLDSRV_DATAMANAGER_WORLD_DROP_SCRIPT_H_
#include <map>
#include <vector>

struct WorldDropInfo;

// IDA_EA: 0x89022BE
// IDA_NAME: _Z15ImportWorldDropP13WorldDropInfoPKc
// DEMANGLED: ImportWorldDrop(WorldDropInfo *,char const*)
int ImportWorldDrop(WorldDropInfo* world_drop_info, const char* filename);

// CN12 migration data remains owned by the existing WorldDrop loader and
// generator.  A rule is keyed by an explicit dungeon, never by player level.
struct WorldDropDungeonMaterialRule {
    int region_index;
    int item_id;
    int missing_slot_weight;
};
struct WorldDropDungeonMaterialTable {
    std::vector<int> legacy_item_ids;
    std::map<int, WorldDropDungeonMaterialRule> dungeons;
};
int ImportWorldDropDungeonMaterials(WorldDropDungeonMaterialTable* table,
                                   const char* filename);

#endif  // OLDSRV_DATAMANAGER_WORLD_DROP_SCRIPT_H_
