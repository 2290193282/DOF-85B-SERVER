#ifndef OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_INFO_CREATE_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_INFO_CREATE_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class InterfacePacketBuf;

namespace guild_notification {

enum { kMaximumGuildInfoSkills = 16 };

struct GuildInfoSkill {
    int32_t skill_id;
    uint8_t skill_level;
};

struct GuildInfo {
    const char* guild_name;
    size_t guild_name_length;
    uint8_t is_guild_master;
    uint8_t guild_level;
    uint8_t guild_flag;
    uint16_t guild_member_count;
    uint8_t guild_create_right;
    int32_t guild_info_value_a;
    uint8_t guild_info_flag_a;
    int32_t guild_experience;
    uint16_t guild_info_value_b;
    uint8_t guild_skill_count;
    GuildInfoSkill guild_skills[kMaximumGuildInfoSkills];
    const char* guild_extra_text;
    size_t guild_extra_text_length;
    uint8_t power_side;
    uint8_t guild_info_flag_b;
    int32_t guild_fund;
    const char* guild_tail_text;
    size_t guild_tail_text_length;
    const char* target_added_text;
    size_t target_added_text_length;
    uint8_t target_added_state_flag;
};

// NOTI70, including the DNF12-added LP string + u8 exact tail.
bool BuildGuildInfoNotification(InterfacePacketBuf& destination,
                                const GuildInfo& info);

// NOTI71: i32 guild_key + LP string guild_name.
bool BuildGuildCreateNotification(InterfacePacketBuf& destination,
                                  uint32_t guild_key,
                                  const char* guild_name,
                                  size_t guild_name_length);

}  // namespace guild_notification

#endif  // OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_INFO_CREATE_NOTIFICATION_PROTOCOL_H_

