#ifndef OLDSRV_OLD_GAME_ECONOMY_MALL_CERASHOP_PURCHASE_REQUEST_H_
#define OLDSRV_OLD_GAME_ECONOMY_MALL_CERASHOP_PURCHASE_REQUEST_H_

#include <stdint.h>

#include <string>
#include <vector>

class PacketBuf;

namespace cerashop {

// The two counted option lists have different wire widths; their values remain
// transport records until the resolved goods family selects a business path.
struct CeraShopPurchaseOptionValue {
    uint32_t option_value;
    uint8_t selected_value;
};

struct CeraShopPurchaseSelectionValue {
    uint32_t selection_value;
    uint16_t first_value;
    uint16_t second_value;
};

// CMD64 target-CN field A is a payment discriminator, not a generic catalog
// group.  The client writer emits 1 only for avatar-gift-certificate rows;
// ordinary avatar and community/package rows emit 0.  Field C is overloaded:
// with A=1 it is the certificate duration tier (1/2/3), while with A=0 and
// group 0 it is the 1-based [avatar type select] PVF row.  Non-avatar groups
// retain the raw byte as metadata and never enter avatar price resolution.
enum CeraShopCategoryEncodedFlag {
    kCeraShopOrdinaryPayment = 0,
    kCeraShopAvatarGiftCertificatePayment = 1
};

struct CeraShopPurchaseEntry {
    uint8_t category_encoded_flag;
    uint8_t entry_option_value;
    uint8_t category_value;
    uint32_t resolved_product_value;
    std::vector<CeraShopPurchaseOptionValue> option_values;
    std::vector<CeraShopPurchaseSelectionValue> selection_values;
    uint32_t auxiliary_product_id;
    uint16_t auxiliary_mapped_value;
};

struct CeraShopPurchaseRequest {
    uint8_t purchase_mode;
    // Raw CP936 bytes.  The u32 byte length and trailing-NUL policy belong to
    // the packet reader; character validation belongs to the runtime adapter.
    std::string mode_target_cp936;
    uint8_t serialized_item_count;
    uint8_t global_option_present;
    std::vector<CeraShopPurchaseEntry> entries;
};

// Reads exactly one CMD BUY_CERASHOP_ITEM request body.  It performs no user,
// PVF, billing, inventory or database operation.  On failure the PacketBuf
// cursor is restored and the output object is left unchanged.
bool ReadCeraShopPurchaseRequest(PacketBuf& packet,
                                 CeraShopPurchaseRequest* request);

}  // namespace cerashop

#endif  // OLDSRV_OLD_GAME_ECONOMY_MALL_CERASHOP_PURCHASE_REQUEST_H_
