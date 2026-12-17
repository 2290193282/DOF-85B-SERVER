#ifndef OLDSRV_DATAMANAGER_MAZE_SCRIPT_H_
#define OLDSRV_DATAMANAGER_MAZE_SCRIPT_H_

#include <stddef.h>
#include <stdint.h>

#include <utility>
#include <vector>

#include "old_data/PVF/dungeon/grid_script.h"

enum DungeonClearConditionType {
    DUNGEON_CLEAR_CONDITION_DESTROY_OBJECT = 0,
    DUNGEON_CLEAR_CONDITION_CLEAR_MAP = 1,
    DUNGEON_CLEAR_CONDITION_HUNT_MONSTER = 2,
    DUNGEON_CLEAR_CONDITION_HUNT_APC = 3,
    DUNGEON_CLEAR_CONDITION_HUNT_BOSS = 4,
    DUNGEON_CLEAR_CONDITION_LIMIT_TIME = 5
};

// PVF map/dungeon clear-condition record.  DNF12 permits the left operand to
// be either one int32 or the literal "list" followed by owned int32 IDs.
// IDA_EA: 0x88F29D2, 0x88F29F4, 0x88F7CD0.
struct DungeonClearCondition {
    DungeonClearCondition();
    DungeonClearCondition(const DungeonClearCondition& rhs);
    ~DungeonClearCondition();

    DungeonClearCondition& operator=(const DungeonClearCondition& rhs);
    DungeonClearCondition* clear();

    int32_t condition_type;                               // +0x00
    int32_t left_operand;                                 // +0x04
    int32_t right_operand;                                // +0x08
    uint8_t left_operand_is_list;                         // +0x0c
    uint8_t reserved_0d[3];                               // +0x0d
    std::vector<int32_t> left_operand_ids;                 // +0x10
};

// IDA_EA: 0x830E468, 0x830E47C, 0x8312844.
struct RidableObject {
    RidableObject();
    ~RidableObject();

    RidableObject* clear();

    int32_t value_00;
    int32_t value_04;
    int32_t value_08;
    int32_t value_0c;
    int32_t value_10;
    int32_t value_14;
    // CLIENT_EA: DNF12 ImportDungeonScript tag id 0x514 dispatches to
    // 0x02130B9C.  The parser resolves the STRING payload and stores a full
    // int32 at client RidableObject+0x18; only "passive object" maps to 1.
    int32_t passive_object_type;
};

// IDA_EA: 0x836A18A, 0x8376D52, 0x83A47F8, 0x88F2A08, 0x88F2A50.
struct RidableScript {
    RidableScript();
    RidableScript(const RidableScript& rhs);
    ~RidableScript();

    RidableScript& operator=(const RidableScript& rhs);
    RidableScript* clear();

    int32_t value_00;
    uint8_t value_04;
    // Existing alignment padding; objects+0x08 and sizeof remain unchanged.
    uint8_t minimap_icon_enabled;
    std::vector<RidableObject> objects;
};

// IDA_EA: 0x822ADC2, 0x8376D8A, 0x8376F00, 0x83A4832,
// 0x88F2A76, 0x88F2B4A, 0x88F2C2A.
struct MazeScript {
    MazeScript();
    MazeScript(const MazeScript& rhs);
    ~MazeScript();

    MazeScript& operator=(const MazeScript& rhs);
    MazeScript* clear();
    GridScript& getGrid(int x, int y);
    const GridScript& getGridR(int x, int y) const;

    int32_t grid_width;
    int32_t grid_height;
    std::vector<GridScript> grids;
    std::vector<std::pair<int, int> > values_14;
    std::vector<std::pair<int, int> > values_20;
    int32_t value_2c;
    int32_t value_30;
    int32_t value_34;
    // CLIENT_EA: DNF12 ImportDungeonScript handler 0x02130418 appends one
    // parsed RidableScript per [randomized object creation] block through
    // sub_2127B40 (client element stride 0x20).  DNF12 material can carry two
    // groups in one Maze, so a singular owner would silently erase the first.
    std::vector<RidableScript> ridable_groups;
    uint8_t reserved_44[8];
    int32_t value_4c;
    int32_t value_50;
    int32_t value_54;
    std::vector<DungeonClearCondition> clear_conditions;
    int32_t maze_index;
    int32_t value_68;
    int32_t value_6c;
    uint8_t value_70;
    // CLIENT_EA: tag id 0xE36/case 3638 dispatches to 0x02138126.
    // The client MazeScript reset defaults +0x91 to one and the handler
    // replaces it with (payload != 0).  This semantic projection consumes
    // the existing server padding and therefore does not grow MazeScript.
    uint8_t minimap_boss_icon_visible;
    uint8_t reserved_72[2];
};

#if defined(__SIZEOF_POINTER__) && __SIZEOF_POINTER__ == 4
static_assert(sizeof(DungeonClearCondition) == 0x1c,
              "DungeonClearCondition DNF12 ABI size mismatch");
static_assert(offsetof(DungeonClearCondition, left_operand_ids) == 0x10,
              "DungeonClearCondition list owner offset mismatch");
static_assert(sizeof(RidableObject) == 0x1c,
              "RidableObject DNF12 ABI size must stay 0x1C");
static_assert(offsetof(RidableObject, passive_object_type) == 0x18,
              "RidableObject passive-object type offset mismatch");
static_assert(sizeof(RidableScript) == 0x14,
              "RidableScript IDA ABI size must stay 0x14");
static_assert(sizeof(MazeScript) == 0x74,
              "MazeScript IDA ABI size must stay 0x74");
static_assert(offsetof(MazeScript, ridable_groups) == 0x38,
              "MazeScript ridable-group vector offset mismatch");
static_assert(offsetof(MazeScript, value_4c) == 0x4c,
              "MazeScript post-ridable offset mismatch");
static_assert(offsetof(MazeScript, maze_index) == 0x64,
              "MazeScript maze index must stay at +0x64");
static_assert(offsetof(MazeScript, minimap_boss_icon_visible) == 0x71,
              "MazeScript minimap boss-icon offset mismatch");
#endif

#endif  // OLDSRV_DATAMANAGER_MAZE_SCRIPT_H_
