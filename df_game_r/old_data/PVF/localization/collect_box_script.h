#ifndef OLDSRV_OLD_DATA_PVF_LOCALIZATION_COLLECT_BOX_SCRIPT_H_
#define OLDSRV_OLD_DATA_PVF_LOCALIZATION_COLLECT_BOX_SCRIPT_H_

#include <stdint.h>

namespace collect_box_script {

enum { kMaximumBeadCount = 15 };

// Loads every CN Collect Box Info block and validates its referenced buff
// types.  The catalog is published only when the complete input is valid.
bool LoadConfig();
bool IsReady();

bool HasBox(uint8_t box_id);
uint8_t DefaultBoxId();
unsigned int BoxCount();
uint8_t BoxIdAt(unsigned int index);
unsigned int BeadCapacity(uint8_t box_id);
uint32_t BaseExpiry(uint8_t box_id);
uint32_t MaximumExpiry(uint8_t box_id);
// Current catalog window: only for creating a new finite expiry.
bool IsRawExpiry(uint8_t box_id, uint32_t expiry_at);
// Existing state/journal: preserves legitimate old positive time32 values.
bool IsStoredExpiry(uint8_t box_id, uint32_t expiry_at);

bool IsBead(uint8_t box_id, uint32_t item_id);
bool IsExtension(uint8_t box_id, uint32_t item_id,
                 uint32_t* extension_days,
                 bool* unlimited);

uint32_t RemainingSeconds(uint8_t box_id, uint32_t expiry_at, uint32_t now);

}  // namespace collect_box_script

#endif  // OLDSRV_OLD_DATA_PVF_LOCALIZATION_COLLECT_BOX_SCRIPT_H_
