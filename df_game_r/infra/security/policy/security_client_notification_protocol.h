#ifndef OLDSRV_INFRA_SECURITY_POLICY_SECURITY_CLIENT_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_INFRA_SECURITY_POLICY_SECURITY_CLIENT_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace security_notification {

struct SecurityRewardRecord {
    uint16_t inventory_slot;
    int32_t item_template_id;
    int32_t item_count;
};

// NOTI381: u8 reward_type; u16 count;
//          count * {u16 inventory_slot, i32 item_template_id, i32 item_count}.
bool BuildSecurityRewardNotification(PacketGuard& destination,
                                     uint8_t reward_type,
                                     const SecurityRewardRecord* records,
                                     size_t record_count);

// NOTI740: u8 inspection_mode; u8 notice_kind;
//          u32 encoded_text_length; encoded_text_bytes[length].
// The byte string must already use the client's active code page.
bool BuildInspectionNoticeNotification(PacketGuard& destination,
                                       uint8_t inspection_mode,
                                       uint8_t notice_kind,
                                       const char* encoded_text,
                                       size_t encoded_text_length);

}  // namespace security_notification

#endif  // OLDSRV_INFRA_SECURITY_POLICY_SECURITY_CLIENT_NOTIFICATION_PROTOCOL_H_
