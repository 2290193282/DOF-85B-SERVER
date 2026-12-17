#ifndef OLDSRV_NETWORK_PHOENIX_OBSERVATION_DISPATCHER_H_
#define OLDSRV_NETWORK_PHOENIX_OBSERVATION_DISPATCHER_H_

#include <stddef.h>
#include <stdint.h>

#include "infra/network/dispatcher/packet_dispatcher_msg_base.h"
#include "infra/network/packet/PacketHeader.h"

class CUser;
class PacketBuf;

// Observation sidecar. These entries intentionally use the canonical packet
// names but do not extend PacketEnum or PacketIntegrity and do not expose any
// payload projection.
struct PhoenixObservationEvent {
    const char* category;
    const char* direction;
    uint16_t opcode;
    const char* official_name;
    uint32_t payload_length;
    bool success;
    bool failure;
    const char* failure_code;
    const char* outcome;
};

typedef void (*PhoenixObservationLogger)(const PhoenixObservationEvent& event);

bool ObservePhoenixCmdFrame(uint16_t expected_opcode, const char* frame,
                            size_t frame_length,
                            PhoenixObservationLogger logger);
bool ObservePhoenixNotiFrame(const char* frame, size_t frame_length,
                             PhoenixObservationLogger logger);
void LogPhoenixObservation(const PhoenixObservationEvent& event);

// Target-registered CMD888 request: opaque[16] + i32 reward choice.  Only the
// two values emitted by the recovered client writers are accepted.  The
// opaque prefix is preserved without assigning business meaning.
struct PhoenixWeaponRewardRequest {
    uint8_t opaque_prefix[16];
    int32_t reward_choice;
};

// Target-registered CMD889/CMD890 request: opaque[16] + i32 byte length +
// fixed char[32].  Bytes after the required NUL remain opaque.
struct PhoenixWeaponRewardMailRequest {
    uint8_t opaque_prefix[16];
    uint32_t character_name_length;
    char character_name_slot[32];
};

bool ReadPhoenixWeaponRewardRequest(
    PacketBuf& packet,
    PhoenixWeaponRewardRequest* request);
bool ReadPhoenixWeaponRewardMailRequest(
    PacketBuf& packet,
    PhoenixWeaponRewardMailRequest* request);

// These providers deliberately own only target-proven transport validation.
// A valid request is observed and then rejected without response, mutation,
// mail, reward, SQL, or persistence work because no authoritative business
// owner or target failure-code contract has been recovered.
class Dispatcher_PhoenixWeaponEventReward
    : public IPacketDispatcher<MSG_BASE, ParamBase, static_cast<ch_state>(0)> {
public:
    Dispatcher_PhoenixWeaponEventReward();
    virtual ~Dispatcher_PhoenixWeaponEventReward();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

class Dispatcher_PhoenixWeaponEventRewardMailCheckCharacter
    : public IPacketDispatcher<MSG_BASE, ParamBase, static_cast<ch_state>(0)> {
public:
    Dispatcher_PhoenixWeaponEventRewardMailCheckCharacter();
    virtual ~Dispatcher_PhoenixWeaponEventRewardMailCheckCharacter();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

class Dispatcher_PhoenixWeaponEventRewardMail
    : public IPacketDispatcher<MSG_BASE, ParamBase, static_cast<ch_state>(0)> {
public:
    Dispatcher_PhoenixWeaponEventRewardMail();
    virtual ~Dispatcher_PhoenixWeaponEventRewardMail();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

#if defined(__i386__)
static_assert(sizeof(Dispatcher_PhoenixWeaponEventReward) == 0x04u &&
                  sizeof(Dispatcher_PhoenixWeaponEventRewardMailCheckCharacter) ==
                      0x04u &&
                  sizeof(Dispatcher_PhoenixWeaponEventRewardMail) == 0x04u,
              "Phoenix fail-closed dispatchers must remain vptr-only");
#endif

#endif  // OLDSRV_NETWORK_PHOENIX_OBSERVATION_DISPATCHER_H_
