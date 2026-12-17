#ifndef OLDSRV_OLD_GAME_PLAYER_CORE_INFORM_NOTICE_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PLAYER_CORE_INFORM_NOTICE_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace inform_notice_protocol {

// NOTI417 and NOTI441 share the target wire body:
//   u8 index_count; index_count * u8 flag_index.
bool BuildInformNoticeNotification(PacketGuard& destination,
                                   const uint8_t* flag_indexes,
                                   size_t flag_index_count);

bool BuildCharacterInformNoticeNotification(PacketGuard& destination,
                                            const uint8_t* flag_indexes,
                                            size_t flag_index_count);

}  // namespace inform_notice_protocol

#endif  // OLDSRV_OLD_GAME_PLAYER_CORE_INFORM_NOTICE_NOTIFICATION_PROTOCOL_H_
