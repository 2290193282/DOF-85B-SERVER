#include "old_game/social/guild/guild_info_create_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/interface_packet_buf.h"
#include "infra/network/packet/packet_buf.h"

namespace guild_notification {
namespace {

enum {
    kGuildNameMaximumEncodedLength = 49,
    kGuildExtraTextMaximumEncodedLength = 255,
    kGuildTailTextMaximumEncodedLength = 1023,
    kTargetAddedTextMaximumEncodedLength = 16,
};

bool IsValidText(const char* text, size_t length, size_t maximum_length) {
    return length <= maximum_length && (length == 0u || text != 0);
}

bool PutText(PacketBuf& candidate, const char* text, size_t length) {
    if (length > static_cast<size_t>(0x7FFFFFFF)) {
        return false;
    }
    const int encoded_length = static_cast<int>(length);
    return candidate.put_int(encoded_length) == 1 &&
           (encoded_length == 0 ||
            candidate.put_str(text, encoded_length) == 1);
}

bool FinalizeAndPublish(InterfacePacketBuf& destination,
                        PacketBuf& candidate) {
    PacketBuf* const destination_packet = destination.get();
    if (!destination_packet || !candidate.finalize(true) ||
        !candidate.is_finallized() ||
        candidate.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    (void)destination_packet->clear();
    destination_packet->copy(candidate);
    return destination_packet->is_finallized() &&
           destination_packet->getLastError() ==
               PacketBuf::PACKETBUF_ERROR_NONE &&
           destination_packet->get_len() == candidate.get_len();
}

}  // namespace

bool BuildGuildInfoNotification(InterfacePacketBuf& destination,
                                const GuildInfo& info) {
    if (info.guild_skill_count > kMaximumGuildInfoSkills ||
        !IsValidText(info.guild_name, info.guild_name_length,
                     kGuildNameMaximumEncodedLength) ||
        !IsValidText(info.guild_extra_text, info.guild_extra_text_length,
                     kGuildExtraTextMaximumEncodedLength) ||
        !IsValidText(info.guild_tail_text, info.guild_tail_text_length,
                     kGuildTailTextMaximumEncodedLength) ||
        !IsValidText(info.target_added_text, info.target_added_text_length,
                     kTargetAddedTextMaximumEncodedLength)) {
        return false;
    }

    PacketBuf candidate;
    if (candidate.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                             ENUM_NOTIPACKET_GUILD_INFO) != 1 ||
        !PutText(candidate, info.guild_name, info.guild_name_length) ||
        candidate.put_byte(info.is_guild_master) != 1 ||
        candidate.put_byte(info.guild_level) != 1 ||
        candidate.put_byte(info.guild_flag) != 1 ||
        candidate.put_short(info.guild_member_count) != 1 ||
        candidate.put_byte(info.guild_create_right) != 1 ||
        candidate.put_int(info.guild_info_value_a) != 1 ||
        candidate.put_byte(info.guild_info_flag_a) != 1 ||
        candidate.put_int(info.guild_experience) != 1 ||
        candidate.put_short(info.guild_info_value_b) != 1 ||
        candidate.put_byte(info.guild_skill_count) != 1) {
        return false;
    }
    for (uint8_t index = 0; index < info.guild_skill_count; ++index) {
        if (candidate.put_int(info.guild_skills[index].skill_id) != 1 ||
            candidate.put_byte(info.guild_skills[index].skill_level) != 1) {
            return false;
        }
    }
    if (!PutText(candidate, info.guild_extra_text,
                 info.guild_extra_text_length) ||
        candidate.put_byte(info.power_side) != 1 ||
        candidate.put_byte(info.guild_info_flag_b) != 1 ||
        candidate.put_int(info.guild_fund) != 1 ||
        !PutText(candidate, info.guild_tail_text,
                 info.guild_tail_text_length) ||
        !PutText(candidate, info.target_added_text,
                 info.target_added_text_length) ||
        candidate.put_byte(info.target_added_state_flag) != 1) {
        return false;
    }
    return FinalizeAndPublish(destination, candidate);
}

bool BuildGuildCreateNotification(InterfacePacketBuf& destination,
                                  uint32_t guild_key,
                                  const char* guild_name,
                                  size_t guild_name_length) {
    if (!IsValidText(guild_name, guild_name_length,
                     kGuildNameMaximumEncodedLength)) {
        return false;
    }
    PacketBuf candidate;
    if (candidate.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                             ENUM_NOTIPACKET_GUILD_CREATE) != 1 ||
        candidate.put_int(static_cast<int32_t>(guild_key)) != 1 ||
        !PutText(candidate, guild_name, guild_name_length)) {
        return false;
    }
    return FinalizeAndPublish(destination, candidate);
}

}  // namespace guild_notification

