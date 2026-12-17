#ifndef OLDSRV_OLD_DATA_PVF_DUNGEON_DUNGEON_EXP_BONUS_MONSTER_H_
#define OLDSRV_OLD_DATA_PVF_DUNGEON_DUNGEON_EXP_BONUS_MONSTER_H_

#include <stdint.h>

#include <string>

struct STDungeonScript;

// Semantic server projection of one DNF12 [dungeon exp bonus monster]
// record.  The client uses a 0x1c container-backed implementation record;
// only these two material int32 values exist in the physical DGN contract.
struct DungeonExpBonusMonster {
    DungeonExpBonusMonster();

    int32_t monster_id;
    int32_t exp_bonus;
};

// Returns 1 when the supported tag was imported, 0 for another importer,
// and -1 for malformed, duplicate or incomplete supported input.
int ImportDungeonExpBonusMonsterTag(STDungeonScript* script,
                                    const std::string& tag);

static_assert(sizeof(DungeonExpBonusMonster) == 0x08,
              "DungeonExpBonusMonster semantic ABI size mismatch");

#endif  // OLDSRV_OLD_DATA_PVF_DUNGEON_DUNGEON_EXP_BONUS_MONSTER_H_
