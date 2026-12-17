#ifndef OLDSRV_OLD_GAME_ECONOMY_SHOP_BLIND_PURCHASE_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ECONOMY_SHOP_BLIND_PURCHASE_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace blind_purchase_protocol {

enum {
    kBlindPurchaseHeaderPrefixBytes = 20,
    kBlindPurchaseRecordBytes = 16,
};

struct BlindPurchaseRecord {
    uint8_t encoded[kBlindPurchaseRecordBytes];
};

struct BlindPurchaseNotification {
    // The client stores these first 20 bytes as two i64 values plus one u32.
    // No official source proves more specific business names.
    uint8_t encoded_header_prefix[kBlindPurchaseHeaderPrefixBytes];
    const BlindPurchaseRecord* records;
    size_t record_count;
};

bool BuildBlindPurchaseNotification(
    PacketGuard& destination,
    const BlindPurchaseNotification& notification);

}  // namespace blind_purchase_protocol

#endif  // OLDSRV_OLD_GAME_ECONOMY_SHOP_BLIND_PURCHASE_NOTIFICATION_PROTOCOL_H_
