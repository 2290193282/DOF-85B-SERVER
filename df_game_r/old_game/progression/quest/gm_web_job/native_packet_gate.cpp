#include "old_game/progression/quest/gm_web_job/native_packet_gate.h"
#include "infra/network/packet/PacketEnum.h"

namespace gm_web_job {


bool IsFrozenTransportCommand(uint16_t command) {
  switch (command) {
    case ENUM_CMDPACKET_CHECK_CONNECTION:
    case ENUM_CMDPACKET_LOGIN:
    case ENUM_CMDPACKET_SET_UDP_IP_PORT:
    case ENUM_CMDPACKET_EXIT:
    case ENUM_CMDPACKET_SELECT_CHARACTER:
    case ENUM_CMDPACKET_RETURN_SELECT_CHARACTER:
    case ENUM_CMDPACKET_PI:
    case ENUM_CMDPACKET_PIV:
    case ENUM_CMDPACKET_PID:
    case ENUM_CMDPACKET_SECURITY_STATUS:
    case ENUM_CMDPACKET_ANTIBOT_DELAY_LOG:
    case ENUM_CMDPACKET_ANTIBOT:
    case ENUM_CMDPACKET_DPROTO:
    case ENUM_CMDPACKET_DPROTO_CALLBACK:
      return true;
    default:
      return false;
  }
}


}  // namespace gm_web_job
