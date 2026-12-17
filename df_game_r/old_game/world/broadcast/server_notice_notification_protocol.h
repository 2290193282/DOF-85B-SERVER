#ifndef OLDSRV_OLD_GAME_WORLD_BROADCAST_SERVER_NOTICE_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_WORLD_BROADCAST_SERVER_NOTICE_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace server_notice_notification_protocol {

struct NoticeRewardRecord {
    int32_t item_id;
    int32_t add_info;
};

// NOTI501 kinds 0..3: u8 kind; LP CP936 text.
bool BuildServerNoticeTextNotification(PacketGuard& destination,
                                       uint8_t kind,
                                       const char* text_cp936,
                                       size_t text_length);

// NOTI501 kind 4: u8 kind=4; u8 count; count * {i32 item_id;i32 add_info}.
bool BuildServerNoticeRewardNotification(PacketGuard& destination,
                                         const NoticeRewardRecord* records,
                                         size_t record_count);

}  // namespace server_notice_notification_protocol

#endif  // OLDSRV_OLD_GAME_WORLD_BROADCAST_SERVER_NOTICE_NOTIFICATION_PROTOCOL_H_
