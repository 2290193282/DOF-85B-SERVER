#ifndef OLDSRV_OLD_GAME_PVP_BATTLEFIELD_ASSAULT_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PVP_BATTLEFIELD_ASSAULT_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketBuf;

namespace assault_notification_protocol {

enum {
    kMaximumAssaultParticipants = 8,
    kMaximumAssaultIconMembers = 8,
    kMaximumAssaultAreaViewers = 10,
};

struct AssaultParticipantEntry {
    uint8_t slot_index;
    uint8_t team;
    uint16_t unique_id;
};

struct AssaultIconMemberEntry {
    uint16_t unique_id;
    uint8_t direction;
};

struct AssaultIconRecord {
    int32_t assault_place_id;
    uint8_t visible;
    uint16_t position_x;
    uint16_t position_y;
    uint32_t assault_start_second;
    uint16_t member_count;
    AssaultIconMemberEntry members[kMaximumAssaultIconMembers];
};

bool BuildMoveAssaultPlaceNotification(
    PacketBuf& packet,
    int32_t assault_place_id,
    uint8_t village,
    uint8_t area,
    uint16_t request_user_unique_id,
    uint16_t assaulted_user_unique_id,
    const AssaultParticipantEntry* participants,
    size_t participant_count,
    const uint16_t* area_viewer_unique_ids,
    size_t area_viewer_count);

bool BuildCompleteLoadAssaultNotification(PacketBuf& packet,
                                          uint16_t user_unique_id);
bool BuildStartAssaultNotification(PacketBuf& packet,
                                   uint16_t request_user_unique_id,
                                   uint16_t assaulted_user_unique_id);
bool BuildDieAssaultPlayerNotification(PacketBuf& packet,
                                       uint16_t user_unique_id);
bool BuildRevivalAssaultPlayerNotification(PacketBuf& packet,
                                           uint16_t user_unique_id);

bool AppendAssaultIconRecordBody(PacketBuf& packet,
                                 const AssaultIconRecord& record);
bool BuildViewAssaultIconNotification(PacketBuf& packet,
                                      const AssaultIconRecord* records,
                                      size_t record_count);

bool BuildLeaveAssaultPlaceNotification(PacketBuf& packet,
                                        uint16_t user_unique_id);
bool BuildChangeAssaultHpNotification(PacketBuf& packet,
                                      uint16_t user_unique_id,
                                      int32_t hp);
bool BuildCloseAssaultNotification(PacketBuf& packet,
                                   uint8_t hp_value);
bool BuildAssaultTeleportNotification(PacketBuf& packet,
                                      uint16_t user_unique_id,
                                      uint16_t position_x,
                                      uint16_t position_y,
                                      uint8_t direction);
bool BuildGiveAssaultAlarmNotification(PacketBuf& packet);

}  // namespace assault_notification_protocol

#endif  // OLDSRV_OLD_GAME_PVP_BATTLEFIELD_ASSAULT_NOTIFICATION_PROTOCOL_H_
