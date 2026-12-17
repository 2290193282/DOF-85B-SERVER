#ifndef OLDSRV_OLD_GAME_ECONOMY_EQUIPMENT_EQUIPMENT_EMBLEM_STATE_H_
#define OLDSRV_OLD_GAME_ECONOMY_EQUIPMENT_EQUIPMENT_EMBLEM_STATE_H_

#include <stdint.h>

class CItem;
struct Inven_Item;

namespace equipment_emblem_state {

enum { kMaximumSocketCount = 2 };

// E1 CN etc/chn_equipmentsockettypelist.etc is the authoritative mapping.
uint8_t SocketCountForEquipmentType(int equipment_type);
uint16_t SocketMaskForEquipmentType(int equipment_type,
                                    uint8_t socket_index);

bool IsEligibleOpeningTarget(const CItem* prototype);
bool IsCompatibleEmblem(const CItem* prototype, uint16_t socket_mask);
bool HasLegacyCompactOrRawState(const Inven_Item& item);

// The compact list immediately following chronicle_random_value feeds the
// clean client's CEquipItem vfunc+0x238 vector.  Eligible ordinary equipment
// owns that list for equipment-emblem sockets; RandomOption's later raw block
// remains independent and is never changed by this projection.
bool UsesEquipmentEmblemCompactWire(const Inven_Item& item);
bool ProjectCompactWireValues(const Inven_Item& item,
                              uint8_t* value_count,
                              int32_t values[kMaximumSocketCount]);

}  // namespace equipment_emblem_state

#endif  // OLDSRV_OLD_GAME_ECONOMY_EQUIPMENT_EQUIPMENT_EMBLEM_STATE_H_
