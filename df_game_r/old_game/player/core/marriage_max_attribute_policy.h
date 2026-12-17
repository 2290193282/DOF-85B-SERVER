#ifndef OLDSRV_MARRIAGE_MAX_ATTRIBUTE_POLICY_H_
#define OLDSRV_MARRIAGE_MAX_ATTRIBUTE_POLICY_H_

#include <stdint.h>

#include "old_data/db/core/i_dispatcher.h"


namespace marriage_max_attributes {

enum {
    kCommandId = 949,
    kNotificationId = 929,
    kWireVersion = 1,
    kRequestBodySize = 16,
    kResponseBodySize = 24
};

const uint32_t kWireMagic = 0x31414d43u;  // CMA1, little endian.

struct Request {
    uint32_t magic;
    uint32_t version;
    uint32_t hooks_ready;
    uint32_t sequence;
};

// Call once during the single-threaded RDAR startup phase. Both PVF files
// must supply the exact native maximum lists before this cache is published.
bool LoadConfiguration();
bool IsConfigurationReady();
uint16_t MaximumRingGrade();
uint32_t MaximumRoomPoints();

// Small-file read only; missing, malformed, oversized and read errors are off.
// Production uses only /home/neople/game/cfg/marriage_max_attributes.cfg.
bool ReadEnabledToggleFile(const char* filename);
bool ReadRequest(PacketBuf& packet, Request* request);
bool BuildResponse(PacketBuf& packet, const Request& request,
                   bool toggle_enabled);

}  // namespace marriage_max_attributes


// IDispatcher's first virtual slot is the actual PacketDispatcher entry.
// Every outcome returns zero: bad extension input is ignored, not a reason
// to disconnect or mutate character/account/marriage data.
class Dispatcher_MarriageMaxAttributePolicy : public IDispatcher {
public:
    Dispatcher_MarriageMaxAttributePolicy();
    virtual ~Dispatcher_MarriageMaxAttributePolicy();
    virtual int dispatch_template(CUser* user, PacketBuf& packet);
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
};

#if defined(__i386__)
static_assert(sizeof(Dispatcher_MarriageMaxAttributePolicy) == 4u,
              "Extension dispatcher must keep a four-byte i386 owner");
#endif


#endif  // OLDSRV_MARRIAGE_MAX_ATTRIBUTE_POLICY_H_
