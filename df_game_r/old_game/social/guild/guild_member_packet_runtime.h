#ifndef OLDSRV_OLD_GAME_GROUP_GUILD_MEMBER_PACKET_RUNTIME_H_
#define OLDSRV_OLD_GAME_GROUP_GUILD_MEMBER_PACKET_RUNTIME_H_

#include <stdint.h>

class PacketGuard;

// Monitor guild-member records have no padding in the restored wire ABI.  The
// opaque middle string is emitted verbatim as the second client string.
#pragma pack(push, 1)
struct ST_Guild_Mem_Info {
    uint8_t job;                 // +0x00
    uint8_t guild_member_grade;  // +0x01
    uint16_t level;              // +0x02
    char character_name[30];     // +0x04
    char member_message[21];     // +0x22
    uint8_t channel_no;          // +0x37
    uint8_t state;               // +0x38
    uint8_t block_flag;          // +0x39
    uint8_t master_grade;        // +0x3a
    uint32_t logout_time;        // +0x3b
};

// DNF12 adds member_charac_no to the client member-list record.  The restored
// Guild/Monitor record remains the 0x3f-byte prefix above; an upgraded
// Guild/Monitor provider appends the existing d_guild.guild_member.charac_no
// value so old field offsets stay stable across the service boundary.
struct GuildMemberRecordWithIdentity {
    ST_Guild_Mem_Info member;    // +0x00, legacy Monitor prefix
    uint32_t member_charac_no;   // +0x3f, existing DB identity
};
#pragma pack(pop)

static_assert(sizeof(ST_Guild_Mem_Info) == 0x3fu,
               "ST_Guild_Mem_Info must retain the old 63-byte Monitor ABI");
static_assert(sizeof(GuildMemberRecordWithIdentity) == 0x43u,
              "guild member record with identity must be 67 bytes");

class FunctionGuildMember {
public:
    // Historical ABI symbol retained for binary compatibility only.  A 0x3f
    // member row cannot represent the DNF12 member_charac_no field, so this
    // entry point always fails before writing to the client packet.
    // IDA_EA: 0x84CA37A
    // IDA_NAME: _ZN19FunctionGuildMember26MakePacketGuildMembersInfoER11PacketGuardiP17ST_Guild_Mem_Info
    static bool MakePacketGuildMembersInfo(PacketGuard& packet,
                                           int count,
                                           ST_Guild_Mem_Info* members);

    // Target-client serializer.  All DNF12 member-list responses use this
    // overload so the required u32 identity cannot be omitted.
    static bool MakePacketGuildMembersInfoWithIdentity(
        PacketGuard& packet,
        int count,
        const GuildMemberRecordWithIdentity* members);
};

#endif  // OLDSRV_OLD_GAME_GROUP_GUILD_MEMBER_PACKET_RUNTIME_H_
