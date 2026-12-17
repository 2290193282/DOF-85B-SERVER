#ifndef OLDSRV_OLD_DATA_LOGIN_SECURITY_SECURITY_CARD_RETRANSFER_PROTOCOL_H_
#define OLDSRV_OLD_DATA_LOGIN_SECURITY_SECURITY_CARD_RETRANSFER_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketBuf;
class PacketGuard;

namespace security_card {

enum { kMaximumRetransferResponseParameterBytes = 65 };

// The sole target-client CMD199 sender immediately finalizes after
// BeginCommand(199); therefore its C2S body must be exactly empty.
bool ReadRetransferRequest(PacketBuf& packet);

// Target-client CMD199 success response:
//   u8 is_success=1
//   u32 encrypted_account_id_length + bytes
//   u32 encrypted_server_key_length + bytes
// The registered handler reads no third string.
bool BuildRetransferSuccessResponse(PacketGuard& destination,
                                    const char* encrypted_account_id,
                                    size_t encrypted_account_id_length,
                                    const char* encrypted_server_key,
                                    size_t encrypted_server_key_length);

// Target-client CMD199 failure response:
//   u8 is_success=0; u8 error_code
bool BuildRetransferFailureResponse(PacketGuard& destination,
                                    uint8_t error_code);

}  // namespace security_card

#endif  // OLDSRV_OLD_DATA_LOGIN_SECURITY_SECURITY_CARD_RETRANSFER_PROTOCOL_H_
