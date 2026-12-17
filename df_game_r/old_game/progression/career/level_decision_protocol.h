#ifndef OLDSRV_OLD_GAME_PROGRESSION_CAREER_LEVEL_DECISION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PROGRESSION_CAREER_LEVEL_DECISION_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;
class PacketGuard;

namespace level_decision_protocol {

enum {
    kLevelDecisionRequestBodySize = 24,
    kLevelDecisionResponseBodySize = 12,
};

// The clean client sends this object as one uninterpreted 24-byte block.
// Preserve it byte-for-byte until an authoritative gameplay owner establishes
// the individual fields.
struct LevelDecisionRequest {
    uint8_t opaque_body[kLevelDecisionRequestBodySize];
};

// The registered response handler reads one exact 12-byte block after the
// common success byte.  Some members drive client-side branches, but their
// server-side meaning is not proven and therefore remains opaque here.
struct LevelDecisionResponse {
    uint8_t opaque_body[kLevelDecisionResponseBodySize];
};

bool ReadLevelDecisionRequest(PacketBuf& source,
                              LevelDecisionRequest* request);

bool BuildLevelDecisionSuccessResponse(
    PacketGuard& destination,
    const LevelDecisionResponse& response);

bool BuildLevelDecisionFailureResponse(PacketGuard& destination,
                                       uint8_t error_code);

}  // namespace level_decision_protocol

#endif  // OLDSRV_OLD_GAME_PROGRESSION_CAREER_LEVEL_DECISION_PROTOCOL_H_
