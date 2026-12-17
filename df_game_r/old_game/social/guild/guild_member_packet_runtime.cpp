#include "old_game/social/guild/guild_member_packet_runtime.h"

#include <cstddef>
#include <cstring>

#include "common/manager/global_data.h"
#include "infra/network/packet/packet_guard.h"
#include "common/manager/system_time.h"

namespace {

bool GetBoundedStringLength(const char* value,
                            size_t capacity,
                            int& length) {
    const void* const terminator = std::memchr(value, 0, capacity);
    if (terminator == 0) {
        return false;
    }
    length = static_cast<int>(
        static_cast<const char*>(terminator) - value);
    return true;
}

bool PutGuildMemberBody(PacketGuard& packet,
                        const ST_Guild_Mem_Info& member,
                        int current_second) {
    int character_name_length = 0;
    int member_message_length = 0;
    if (!GetBoundedStringLength(member.character_name,
                                sizeof(member.character_name),
                                character_name_length) ||
        !GetBoundedStringLength(member.member_message,
                                sizeof(member.member_message),
                                member_message_length)) {
        return false;
    }

    const uint32_t logout_elapsed =
        member.logout_time &&
                member.logout_time <= static_cast<uint32_t>(current_second)
            ? static_cast<uint32_t>(current_second) - member.logout_time
            : 0u;

    return packet.put_int(character_name_length) != 0 &&
           packet.put_str(member.character_name, character_name_length) != 0 &&
           packet.put_int(member_message_length) != 0 &&
           packet.put_str(member.member_message, member_message_length) != 0 &&
           packet.put_short(member.level) != 0 &&
           packet.put_byte(member.job) != 0 &&
           packet.put_byte(member.guild_member_grade) != 0 &&
           packet.put_byte(member.channel_no) != 0 &&
           packet.put_byte(member.state) != 0 &&
           packet.put_byte(member.block_flag) != 0 &&
           packet.put_byte(member.master_grade) != 0 &&
           packet.put_int(static_cast<int>(logout_elapsed)) != 0;
}

}  // namespace

// IDA_EA: 0x84CA37A
// IDA_NAME: _ZN19FunctionGuildMember26MakePacketGuildMembersInfoER11PacketGuardiP17ST_Guild_Mem_Info
// DEMANGLED: FunctionGuildMember::MakePacketGuildMembersInfo(PacketGuard &,int,ST_Guild_Mem_Info *)
bool FunctionGuildMember::MakePacketGuildMembersInfo(PacketGuard& packet,
                                                     int count,
                                                     ST_Guild_Mem_Info* members) {
    (void)packet;
    (void)count;
    (void)members;

    // Preserve the historical symbol for ABI compatibility, but never emit
    // an 0828 member row: ST_Guild_Mem_Info has no member_charac_no and cannot
    // satisfy the DNF12 client contract.  Rejection happens before any write.
    return false;
}

bool FunctionGuildMember::MakePacketGuildMembersInfoWithIdentity(
    PacketGuard& packet,
    int count,
    const GuildMemberRecordWithIdentity* members) {
    if (count < 0 || count > 0xff || (count != 0 && members == 0) ||
        packet.put_byte(count) == 0) {
        return false;
    }

    CSystemTime* const system_time = GlobalData::system_time();
    if (system_time == 0) {
        return false;
    }
    const int current_second = system_time->getCurSec();
    while (count-- != 0) {
        if (members->member_charac_no == 0u ||
            packet.put_int(static_cast<int>(members->member_charac_no)) == 0 ||
            !PutGuildMemberBody(packet, members->member, current_second)) {
            return false;
        }
        ++members;
    }
    return true;
}
