#ifndef OLDSRV_OLD_DATA_PVF_DATA_HELL_DROP_RARITY_ROWS_H_
#define OLDSRV_OLD_DATA_PVF_DATA_HELL_DROP_RARITY_ROWS_H_

#include "common/config.h"

namespace WongWork {
namespace hell_drop {

enum { kRarityDecisionRowCount = 5 };
typedef int RarityDecisionRow[oldsrv::config::kEquipmentRarityCount];
typedef RarityDecisionRow RarityDecisionTable[kRarityDecisionRowCount];

// Keep the raw ELF32/i386 block at CMonsterDrop_Hell +0x30..+0xbb.
// This is an array type, not an extra member or a layout-changing container.
static_assert(sizeof(int) == 4u, "HELL rarity thresholds use native int32");
static_assert(oldsrv::config::kEquipmentRarityCount == 7,
              "HELL PVF rows contain seven original thresholds");
static_assert(sizeof(RarityDecisionRow) == 0x1cu,
              "HELL rarity row must retain the 28-byte storage stride");
static_assert(sizeof(RarityDecisionTable) == 0x8cu,
              "HELL raw rarity block must retain its 140-byte ELF32 ABI");


inline bool IsStoredRowIndex(int index) {
    return index >= 0 && index < kRarityDecisionRowCount;
}


inline bool IsScriptRowCount(int count) {
    // The loader fills rows 1..count; row zero remains a valid stored row.
    return count >= 0 && count < kRarityDecisionRowCount;
}


inline RarityDecisionRow* FindRow(RarityDecisionTable& rows, int index) {
    return IsStoredRowIndex(index) ? &rows[index] : 0;
}


inline const RarityDecisionRow* FindRow(
    const RarityDecisionTable& rows, int index) {
    return IsStoredRowIndex(index) ? &rows[index] : 0;
}


}  // namespace hell_drop
}  // namespace WongWork

#endif  // OLDSRV_OLD_DATA_PVF_DATA_HELL_DROP_RARITY_ROWS_H_
