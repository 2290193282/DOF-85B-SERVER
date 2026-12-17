#ifndef OLDSRV_OLD_GAME_ECONOMY_MALL_AVATAR_GIFT_CERTIFICATE_TRANSACTION_H_
#define OLDSRV_OLD_GAME_ECONOMY_MALL_AVATAR_GIFT_CERTIFICATE_TRANSACTION_H_

#include <stdint.h>

class CInventory;
class CUser;

namespace avatar_gift_certificate {

int GiftTypeToCertificateItemId(int gift_type);
int ResolveGiftType(int avatar_grade, uint8_t duration_tier);
bool IsCertificatePrototype(int item_id, int expected_gift_type);
int FindCertificateSlot(const CInventory& inventory,
                        int certificate_item_id,
                        const int* reserved_per_slot,
                        int reserved_slot_count);

// Atomically publishes one main-inventory certificate debit together with
// one avatar-inventory grant, then emits the target CMD64 success body and
// the two slot updates.  False means no live inventory state was changed.
bool CompletePurchase(CUser* user,
                      uint32_t goods_no,
                      int avatar_item_id,
                      int usable_period,
                      uint8_t avatar_option,
                      uint8_t duration_tier,
                      int certificate_item_id,
                      int certificate_slot,
                      int item_order,
                      int item_count,
                      const char* agency_no);

}  // namespace avatar_gift_certificate

#endif  // OLDSRV_OLD_GAME_ECONOMY_MALL_AVATAR_GIFT_CERTIFICATE_TRANSACTION_H_
