#ifndef OLDSRV_OLD_GAME_PROGRESSION_SKILL_SP_RETURN_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PROGRESSION_SKILL_SP_RETURN_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketBuf;

namespace sp_return_notification_protocol {

struct SpReturnEntry {
    uint16_t skill_id;
    uint16_t skill_level_or_type;
    uint32_t value_a;
    uint32_t value_b;
};

// NOTI122 body:
// u8 tree, i32 returned_sfp, i32 returned_sp, u16 count,
// then count * {u16 skill_id,u16 skill_level_or_type,u32 value_a,u32 value_b}.
bool BuildSpReturnInfoNotification(PacketBuf& destination,
                                   uint8_t skill_tree_index,
                                   int32_t returned_sfp,
                                   int32_t returned_sp,
                                   const SpReturnEntry* entries,
                                   size_t entry_count);

}  // namespace sp_return_notification_protocol

#endif  // OLDSRV_OLD_GAME_PROGRESSION_SKILL_SP_RETURN_NOTIFICATION_PROTOCOL_H_
