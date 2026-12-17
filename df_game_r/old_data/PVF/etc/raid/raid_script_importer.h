#ifndef OLDSRV_OLD_DATA_PVF_ETC_RAID_RAID_SCRIPT_IMPORTER_H_
#define OLDSRV_OLD_DATA_PVF_ETC_RAID_RAID_SCRIPT_IMPORTER_H_

#include "old_data/PVF/etc/raid/raid_script.h"

namespace raid {

// CLIENT_IDA_EVIDENCE: RaidManager_GetOrLoadRaidScript @0x006954F0 publishes
// only after ImportRaidScript succeeds. ImportRaidStatusBoard @0x00546270 and
// RaidStatusBoard_LoadAndBindAnton @0x00545820 prove the second document and
// its dungeon-index binding. The server publishes neither document alone.
bool ImportRaidDefinition(RaidDefinition* destination,
                          const RaidListEntry& list_entry,
                          const char* status_board_filename);

}  // namespace raid

#endif  // OLDSRV_OLD_DATA_PVF_ETC_RAID_RAID_SCRIPT_IMPORTER_H_
