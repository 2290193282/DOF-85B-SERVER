#ifndef OLDSRV_OLD_DATA_PVF_ETC_RAID_RAID_SCRIPT_VALIDATION_H_
#define OLDSRV_OLD_DATA_PVF_ETC_RAID_RAID_SCRIPT_VALIDATION_H_

#include "old_data/PVF/etc/raid/raid_script.h"

namespace raid {

// These validators enforce only target PVF and client-importer facts. They do
// not authorize packet registration, inventory mutation or reward delivery.
bool ValidateRaidPvfPath(const std::string& path);
bool ValidateRaidListEntry(const RaidListEntry& entry);
bool ValidateRaidScript(const RaidScript& script);
bool ValidateRaidStatusBoard(const RaidStatusBoard& board);
bool ValidateRaidDefinition(const RaidDefinition& definition);

}  // namespace raid

#endif  // OLDSRV_OLD_DATA_PVF_ETC_RAID_RAID_SCRIPT_VALIDATION_H_
