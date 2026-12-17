#ifndef OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_BURNING_UP_TO_SPECIFIC_LEVEL_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_BURNING_UP_TO_SPECIFIC_LEVEL_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

#include "infra/network/dispatcher/packet_dispatcher_msg_base.h"

class CUser;
class PacketBuf;
class PacketGuard;

namespace burning_up_to_specific_level {

enum {
    kCommandRequestBodySize = 20,
    kCommandSuccessBodySize = 8,
    kNotificationBodySize = 12,
    kRewardSlotCount = 9
};

// CLIENT_IDA_EVIDENCE: BurningUpToSpecificLevelUi_SendClaimCommand
// @0x004E4D00 writes one fixed 0x14-byte block.  The target code does not
// expose stable business meanings for the first sixteen bytes, so the server
// preserves the request as an opaque transport contract.
struct CommandRequest {
    uint8_t opaque_prefix[16];
    // Target sender writes the little-endian dword value 1 immediately before
    // serializing the fixed block.  This is a transport marker only; no level
    // or reward meaning is assigned to it.
    uint32_t trigger_marker;
};

// CLIENT_IDA_EVIDENCE: HandleBurningUpToSpecificLevelCommandResponse
// @0x004E4C90 reads this block only on the framework-success branch and then
// discards it.  No production code may synthesize these bytes without an
// authoritative reward transaction owner.
struct CommandSuccessResponse {
    uint8_t opaque_body[kCommandSuccessBodySize];
};

// CLIENT_IDA_EVIDENCE: HandleBurningUpToSpecificLevelNotification
// @0x004E5B20 reads exactly twelve bytes.  Byte 0 and byte 8 are consumed as
// flags.  BurningUpToSpecificLevelUi_ApplyNineSlotState @0x004E4F50 extracts
// nine consecutive two-bit UI states from bytes 4, 5 and the low two bits of
// byte 6.  The remaining bytes are deliberately opaque.
struct Notification {
    uint8_t state_flag;
    uint8_t opaque_01_03[3];
    uint8_t packed_slot_states[3];
    uint8_t opaque_07;
    uint8_t window_flag;
    uint8_t opaque_09_11[3];
};

bool ReadCommandRequest(PacketBuf& packet, CommandRequest* request);

// Standalone, failure-atomic codecs.  They intentionally have no gameplay
// producer while the reward-claim state and persistence transaction are
// unavailable.
bool BuildCommandSuccessResponse(
    PacketGuard& destination,
    const CommandSuccessResponse& response);
bool BuildNotification(PacketGuard& destination,
                       const Notification& notification);

}  // namespace burning_up_to_specific_level

// The DNF12 client registers CMD936, but the surviving CN PVF describes an
// expired 2015-01 Lv60 reward event and the restored official framework has no
// claim ledger or atomic reward-delivery owner.  This provider closes the
// exact inbound wire while rejecting every request without response or
// mutation.  It must not be replaced by a fixed-success ACK.
class Dispatcher_BurningUpToSpecificLevel
    : public IPacketDispatcher<MSG_BASE, ParamBase, static_cast<ch_state>(0)> {
public:
    Dispatcher_BurningUpToSpecificLevel();
    virtual ~Dispatcher_BurningUpToSpecificLevel();

    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

#if defined(__i386__)
static_assert(sizeof(Dispatcher_BurningUpToSpecificLevel) == 0x04u,
              "Burning Up fail-closed dispatcher must remain vptr-only");
#endif

#endif  // OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_BURNING_UP_TO_SPECIFIC_LEVEL_PROTOCOL_H_
