#ifndef OLDSRV_INFRA_NETWORK_DISPATCHER_CURRENT_CN_COMMAND_RESPONSE_H_
#define OLDSRV_INFRA_NETWORK_DISPATCHER_CURRENT_CN_COMMAND_RESPONSE_H_

#include <limits.h>
#include <stdint.h>

namespace oldsrv {
namespace current_cn_command_response {

// The current ABACA command dispatcher owns a single-byte result code in the
// common failure envelope.  Keep narrowing explicit: a future producer must
// fail closed instead of silently publishing the low byte of a wider code.
inline bool TryEncodeErrorCode(int error_code, uint8_t* wire_error_code) {
    if (!wire_error_code || error_code <= 0 || error_code > UCHAR_MAX) {
        return false;
    }
    *wire_error_code = static_cast<uint8_t>(error_code);
    return true;
}

template <typename User, typename Command>
bool SendError(User* user, Command command, int error_code) {
    uint8_t wire_error_code = 0u;
    return user && TryEncodeErrorCode(error_code, &wire_error_code) &&
           user->SendCmdErrorPacket(command, wire_error_code);
}

template <typename User, typename Command>
bool SendOk(User* user, Command command) {
    return user && user->SendCmdOkPacket(command);
}

}  // namespace current_cn_command_response
}  // namespace oldsrv

#endif  // OLDSRV_INFRA_NETWORK_DISPATCHER_CURRENT_CN_COMMAND_RESPONSE_H_
