#include "common/types/compiler_symbol.h"
#ifndef OLDSRV_DATAMANAGER_ETC_PARAMETER_SCRIPT_H_
#define OLDSRV_DATAMANAGER_ETC_PARAMETER_SCRIPT_H_

#include <stddef.h>
#include <stdint.h>

#include <map>
#include <set>
#include <string>
#include <vector>

#include "old_data/PVF/etc/etc_parameter_script.h"


// Legacy partial header: remaining B/C boundary functions have not yet been
// migrated.  Canonical typed ETC parsers are declared by the B header above.
// IDA_EA: 0x89113EC, 0x88FDB69, 0x8919127.
// IDA_EA: 0x890A427.
// IDA unit: 99_misc_global/Global etc-parameter RDAR import boundaries used
// by 12_pvf_datamanager_scripts/CDataManager::init.
struct PVPMAP_DATA;

// Every SecurityReward.etc group is two item/count pairs.  The 0828 file only
// populated the GoblinPad group; DNF12 CN adds complete SecurityCard and OTP
// groups, with OTP using both reward slots.  Naming the four integers as two
// rewards avoids misclassifying the second pair as a period/unknown field.
struct SecurityRewardItem {
    int32_t item_id;
    int32_t item_count;
};

struct SecurityRewardGroup {
    SecurityRewardItem rewards[2];
};

struct SecurityReward {
    SecurityRewardGroup goblin_pad;
    SecurityRewardGroup security_card;
    SecurityRewardGroup otp;
};

static_assert(sizeof(SecurityRewardItem) == 0x08u,
              "SecurityReward item/count pair must stay 0x08");
static_assert(sizeof(SecurityRewardGroup) == 0x10u,
              "SecurityReward group must stay 0x10");
static_assert(sizeof(SecurityReward) == 0x30u,
              "SecurityReward DNF12 ABI size must stay 0x30");
static_assert(offsetof(SecurityReward, security_card) == 0x10u,
              "SecurityCard reward group offset must stay 0x10");
static_assert(offsetof(SecurityReward, otp) == 0x20u,
              "OTP reward group offset must stay 0x20");

enum {
    // stQuestShop owns the full DNF12 level domain.  The current CN regional
    // PVF explicitly supplies levels 0..99; the remaining formal slots are
    // initialized to zero rather than left as stale reload data.
    kGoldLimitByLevelCapacity = 201,
    kGoldLimitByLevelPvfRowCount = 100
};

int ImportSecurityReward(SecurityReward* reward);
int importGoldLimitByLevel(unsigned int* gold_limit_by_level);
int importQuestPieceScript(const char* filename, std::map<int, int>& table);
int loadPvpMapBasicDataScript(const char* filename,
                              std::vector<PVPMAP_DATA>* pvp_map_data)
    __asm__(DNF_COMPILER_SYMBOL("_Z25loadPvpMapBasicDataScriptPKcPSt6vectorI11PVPMAP_DATASaIS2_EE"));

#endif  // OLDSRV_DATAMANAGER_ETC_PARAMETER_SCRIPT_H_
