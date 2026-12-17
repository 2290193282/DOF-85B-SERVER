#ifndef OLDSRV_OLD_GAME_ECONOMY_INVENTORY_ITEM_ALERT_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ECONOMY_INVENTORY_ITEM_ALERT_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace item_alert {

// Registered target NOTI370 body: one u8 value whose business semantics are
// not used by the client handler. Failure leaves destination unchanged.
bool BuildCheckPickUpRandomOptionItemNotification(PacketGuard& destination,
                                                   uint8_t opaque_status);

// Registered target NOTI430 and NOTI455 have no packet-specific body.
bool BuildEventItemMailAlarmTooltipNotification(PacketGuard& destination);
bool BuildMultiboxFailCountOverNotification(PacketGuard& destination);

}  // namespace item_alert

#endif  // OLDSRV_OLD_GAME_ECONOMY_INVENTORY_ITEM_ALERT_NOTIFICATION_PROTOCOL_H_
