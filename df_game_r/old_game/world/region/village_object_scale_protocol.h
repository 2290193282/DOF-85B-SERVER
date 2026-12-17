#ifndef OLDSRV_OLD_GAME_WORLD_REGION_VILLAGE_OBJECT_SCALE_PROTOCOL_H_
#define OLDSRV_OLD_GAME_WORLD_REGION_VILLAGE_OBJECT_SCALE_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;

namespace village_object_scale {

struct UseRequest {
    int32_t scale_percent;
};

// CMD606 C2S body: i32 scale_percent.  The target client only emits a
// strictly-positive value and ends the packet immediately after this field.
bool ReadUseRequest(PacketBuf& packet, UseRequest* request);

// CMD607 C2S has no business body.
bool ReadCancelRequest(PacketBuf& packet);

// CMD606/CMD607 S2C success is only the common u8 success(1) envelope.  The
// registered target handlers are immediate RETs and consume no business tail.
// Unsupported command ids and build failures leave destination unchanged.
bool BuildCommandSuccess(PacketBuf& destination, int command);

}  // namespace village_object_scale

#endif  // OLDSRV_OLD_GAME_WORLD_REGION_VILLAGE_OBJECT_SCALE_PROTOCOL_H_
