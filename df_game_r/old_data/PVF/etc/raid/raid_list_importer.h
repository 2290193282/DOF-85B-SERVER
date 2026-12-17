#ifndef OLDSRV_OLD_DATA_PVF_ETC_RAID_RAID_LIST_IMPORTER_H_
#define OLDSRV_OLD_DATA_PVF_ETC_RAID_RAID_LIST_IMPORTER_H_

#include "old_data/PVF/etc/raid/raid_script.h"

namespace raid {

// CLIENT_IDA_EVIDENCE: RaidManager_Constructor @0x00694620 opens
// `Etc/Raid/Raid.lst`; RaidManager_GetOrLoadRaidScript @0x006954F0 resolves
// an ID to its script path. The destination is replaced only after the whole
// list passes validation.
bool ImportRaidList(std::vector<RaidListEntry>* entries,
                    const char* filename);

}  // namespace raid

#endif  // OLDSRV_OLD_DATA_PVF_ETC_RAID_RAID_LIST_IMPORTER_H_
