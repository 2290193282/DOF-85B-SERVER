#ifndef OLDSRV_OLD_DATA_PVF_DUNGEON_LINKED_DUNGEON_SCRIPT_H_
#define OLDSRV_OLD_DATA_PVF_DUNGEON_LINKED_DUNGEON_SCRIPT_H_

#include <stdint.h>

#include <string>

struct STDungeonScript;

// CLIENT_IDA_EVIDENCE: ImportDungeonScript @0x0212C0B0 dispatches the
// linked-dungeon token to consumer 0x021378EB.
struct LinkedDungeonNextEntry {
    int32_t dungeon_index;
    int32_t second_value;
    int32_t third_value;
};

// Consumers 0x021315A5/0x02138140 own the special and ignore-default-clear
// tags. Returns 1 when a supported tag is imported, 0 when the tag belongs to
// a different importer, and -1 when a supported tag is malformed.
int ImportLinkedDungeonTag(STDungeonScript* script,
                           const std::string& tag,
                           const char* filename);

#endif  // OLDSRV_OLD_DATA_PVF_DUNGEON_LINKED_DUNGEON_SCRIPT_H_
