#ifndef OLDSRV_OLD_GAME_INVENTORY_ITEM_TIMEOUT_RUNTIME_H_
#define OLDSRV_OLD_GAME_INVENTORY_ITEM_TIMEOUT_RUNTIME_H_

#include <stdint.h>

struct Inven_Item;

// IDA_EA: 0x867CF8D
// IDA_NAME: _Z17_checkTimeoutItemRK10Inven_Item
// DEMANGLED: _checkTimeoutItem(Inven_Item const&)
int _checkTimeoutItem(const Inven_Item& item);

// Inven_Item::avatar_select_ stores the existing ordinary-item expiration
// day, relative to 1151683200; no locale/calendar conversion is involved.
bool DecodeItemPeriodDateTime32(uint16_t period_day, int32_t* expiration);

// CN full-item readers use the i32 after the Third-Chronicle list as an
// absolute expiration time. Preserve the legacy value for other item kinds;
// project an already-created ordinary timed equipment instance's stored day.
bool ProjectEquipmentExpirationTimeForWire(const Inven_Item& item,
                                          int32_t* expiration);

#endif  // OLDSRV_OLD_GAME_INVENTORY_ITEM_TIMEOUT_RUNTIME_H_
