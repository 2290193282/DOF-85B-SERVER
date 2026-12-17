#ifndef OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_AUTHORITY_RESPONSE_WIRE_H_
#define OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_AUTHORITY_RESPONSE_WIRE_H_

#include <stddef.h>
#include <stdint.h>

namespace guild_authority_wire {

inline int BoundedStringLength(const char* text, int capacity) {
    if (!text || capacity < 0)
        return -1;

    int length = 0;
    while (length < capacity && text[length] != '\0')
        ++length;
    return length;
}

inline bool IsSupportedMemberGrade(uint8_t grade) {
    return grade == 0u || grade == 2u || grade == 3u || grade == 4u;
}

template <typename Packet>
bool PutLengthPrefixedString(Packet& packet,
                             const char* text,
                             int length) {
    if (length < 0 || (length > 0 && !text))
        return false;
    if (packet.put_int(length) != 1)
        return false;
    return length == 0 || packet.put_str(text, length) == 1;
}

template <typename Packet>
bool FinalizePacket(Packet& packet) {
    // InterfacePacketBuf::finalize preserves the original i386 return ABI.
    // Its legacy error paths may therefore leave a non-zero EAX value without
    // setting PacketBuf::finalized_.  Require both signals before a caller is
    // allowed to send or commit an audit side effect.
    return packet.finalize(true) != 0 && packet.is_finallized();
}

// CMD125 success has no command-specific body.  Failure has the common
// response prefix only: u8 success=0,u8 error_code.
template <typename Packet>
bool WriteGuildMemberNamingResponse(Packet& packet,
                                    int command_id,
                                    uint32_t result) {
    if (result > 0xffu || packet.put_header(1, command_id) != 1)
        return false;
    if (result == 0u) {
        if (packet.put_byte(1) != 1)
            return false;
    } else if (packet.put_byte(0) != 1 ||
               packet.put_byte(static_cast<uint8_t>(result)) != 1) {
        return false;
    }
    return FinalizePacket(packet);
}

// CMD126 success body recovered from HandleCmdSetSubGuildMasterResponse:
// u8 monitor_result_echo(0), lp target_name, u8 new_member_grade.
// Failure has no command-specific body after the common error prefix.
template <typename Packet>
bool WriteSetSubGuildMasterResponse(Packet& packet,
                                    int command_id,
                                    uint32_t result,
                                    const char* target_name,
                                    int target_name_length,
                                    uint8_t new_member_grade) {
    if (result > 0xffu)
        return false;
    if (result == 0u &&
        (target_name_length <= 0 || target_name_length >= 30 ||
         !target_name || !IsSupportedMemberGrade(new_member_grade))) {
        return false;
    }
    if (packet.put_header(1, command_id) != 1)
        return false;
    if (result != 0u) {
        return packet.put_byte(0) == 1 &&
               packet.put_byte(static_cast<uint8_t>(result)) == 1 &&
               FinalizePacket(packet);
    }

    return packet.put_byte(1) == 1 &&
           packet.put_byte(0) == 1 &&
           PutLengthPrefixedString(packet,
                                   target_name,
                                   target_name_length) &&
           packet.put_byte(new_member_grade) == 1 &&
           FinalizePacket(packet);
}

}  // namespace guild_authority_wire

#endif  // OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_AUTHORITY_RESPONSE_WIRE_H_
