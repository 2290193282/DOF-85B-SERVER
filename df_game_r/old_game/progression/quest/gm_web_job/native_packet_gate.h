#ifndef CN12_GM_WEB_NATIVE_PACKET_GATE_H_
#define CN12_GM_WEB_NATIVE_PACKET_GATE_H_

#include <stdint.h>

namespace gm_web_job {

// These commands retain their normal field/state/integrity handlers. DPROTO
// is a transport envelope; its decoded inner command is checked again.
bool IsFrozenTransportCommand(uint16_t command);

}  // namespace gm_web_job
#endif
