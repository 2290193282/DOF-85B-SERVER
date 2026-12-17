#ifndef OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_DEFINITION_CATALOG_H_
#define OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_DEFINITION_CATALOG_H_

#include <stddef.h>
#include <stdint.h>

#include "old_data/PVF/etc/raid/raid_script.h"

namespace raid {

// Loads the authoritative Raid list, every referenced Raid script and the
// target status board as one startup transaction.  The catalog is immutable
// after publication; callers never receive pointers into its owned storage.
bool LoadRaidDefinitionCatalog(const char* raid_list_filename,
                               const char* status_board_filename);

// Produces an owned copy so a future consumer cannot retain a pointer across
// catalog lifetime boundaries.  Allocation failure leaves destination
// unchanged and is reported as false.
bool CopyRaidDefinition(int32_t raid_config_index,
                        RaidDefinition* destination);

size_t GetRaidDefinitionCount();

}  // namespace raid

#endif  // OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_DEFINITION_CATALOG_H_
