#include "old_game/player/core/packet_dispatcher_update_contract_cube.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/cn_only_part3_wire.h"

#include "common/manager/global_tools.h"
#include "infra/log/format/log_manager.h"
#include "infra/log/format/trace.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/core/premium_runtime.h"
#include "old_game/player/core/premium_contract_policy.h"
#include "old_game/player/core/cube_contract_runtime.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace {

const char kReadSignature[] =
    "virtual int Dispatcher_UpdateContractOfCubeInfo::read(PacketBuf&, MSG_BASE&)";

}  // namespace

// IDA_EA: 0x826044E
// IDA_NAME: _ZN32MSG_UPDATE_CONTRACT_OF_CUBE_INFOC2Ev
// DEMANGLED: MSG_UPDATE_CONTRACT_OF_CUBE_INFO::MSG_UPDATE_CONTRACT_OF_CUBE_INFO(void)
MSG_UPDATE_CONTRACT_OF_CUBE_INFO::MSG_UPDATE_CONTRACT_OF_CUBE_INFO()
    : MSG_BASE(), enabled(0), premium_type(0) {}

// IDA_EA: 0x8260546
// IDA_NAME: _ZN26stUpdateContractOfCubeInfoC2Ev
// DEMANGLED: stUpdateContractOfCubeInfo::stUpdateContractOfCubeInfo(void)
stUpdateContractOfCubeInfo::stUpdateContractOfCubeInfo()
    : ParamBase(), error_code(0), enabled(0), premium_type(0) {}

// IDA_EA: 0x8260C62
// IDA_NAME: _ZN26stUpdateContractOfCubeInfoD2Ev
// IDA_EA: 0x8260C92
// IDA_NAME: _ZN26stUpdateContractOfCubeInfoD0Ev
// DEMANGLED: stUpdateContractOfCubeInfo::~stUpdateContractOfCubeInfo()
stUpdateContractOfCubeInfo::~stUpdateContractOfCubeInfo() {}

// IDA_EA: 0x825F868
// IDA_NAME: _ZN35Dispatcher_UpdateContractOfCubeInfo4readER9PacketBufR8MSG_BASE
// DEMANGLED: Dispatcher_UpdateContractOfCubeInfo::read(PacketBuf &,MSG_BASE &)
int Dispatcher_UpdateContractOfCubeInfo::read(PacketBuf& packet,
                                               MSG_BASE& message) {
    MSG_UPDATE_CONTRACT_OF_CUBE_INFO& request =
        static_cast<MSG_UPDATE_CONTRACT_OF_CUBE_INFO&>(message);
    if (packet.get_byte(request.enabled) != 1) {
        return LineFunc(2398, kReadSignature, 0, 0);
    }
    if (packet.get_byte(request.premium_type) != 1) {
        return LineFunc(2401, kReadSignature, 0, 0);
    }
    return packet.is_business_read_complete()
               ? 0
               : LineFunc(2402, kReadSignature, 0, 0);
}

// IDA_EA: 0x825F900
// IDA_NAME: _ZN35Dispatcher_UpdateContractOfCubeInfo7processEP5CUserR8MSG_BASER9ParamBase
// DEMANGLED: Dispatcher_UpdateContractOfCubeInfo::process(CUser *,MSG_BASE &,ParamBase &)
int Dispatcher_UpdateContractOfCubeInfo::process(CUser* user,
                                                  MSG_BASE& message,
                                                  ParamBase& param) {
    const MSG_UPDATE_CONTRACT_OF_CUBE_INFO& request =
        static_cast<const MSG_UPDATE_CONTRACT_OF_CUBE_INFO&>(message);
    stUpdateContractOfCubeInfo& result =
        static_cast<stUpdateContractOfCubeInfo&>(param);
    result.enabled = request.enabled;
    result.premium_type = request.premium_type;
    result.error_code = check_error(user, message);
    LogManager::logFormat(1, __FILE__, "CubeContract", __LINE__,
                          "[CUBE_CONTRACT] stage=cmd536 char=%d enabled=%u "
                          "type=%u error=%d state=%d",
                          user ? user->getCurCharacNo() : -1,
                          static_cast<unsigned>(request.enabled),
                          static_cast<unsigned>(request.premium_type),
                          result.error_code,
                          user ? user->get_state() : -1);
    if (result.error_code == 0) {
        user->setConctractOfCubePremiumInfo(result.enabled != 0,
                                             result.premium_type);
        cube_contract::OnSelectionChanged(
            user, result.enabled != 0, result.premium_type);
        user->history_log().SelectCubeForPremiumService(result.premium_type);
    }
    return 0;
}

// IDA_EA: 0x825F9AE
// IDA_NAME: _ZN35Dispatcher_UpdateContractOfCubeInfo4sendEP5CUserR9ParamBase
// DEMANGLED: Dispatcher_UpdateContractOfCubeInfo::send(CUser *,ParamBase &)
void Dispatcher_UpdateContractOfCubeInfo::send(CUser* user, ParamBase& param) {
    const stUpdateContractOfCubeInfo& result =
        static_cast<const stUpdateContractOfCubeInfo&>(param);
    uint8_t wire_error = 0u;
    if (result.error_code != 0 &&
        !cn_only_part3_wire::MapPositiveCommandError(
            result.error_code, wire_error)) {
        cMyTrace trace("CMD536CNWire", __LINE__, 5);
        trace("[CMD536 CN wire reject] out-of-range error(%d)",
              result.error_code);
        return;
    }
    PacketGuard packet;
    packet.put_header(1, ENUM_CMDPACKET_UPDATE_CONTRACT_OF_CUBE_INFO);
    // ABACA sub_C40660 reads enabled/type only on success.  On failure the
    // second byte is the ordinary command error and there is no feature tail.
    if (!cn_only_part3_wire::PutCubeContractResult(
            packet, wire_error, result.enabled, result.premium_type) ||
        packet.finalize(true) == 0 || !packet.is_finallized() ||
        packet.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        cMyTrace trace("CMD536CNWire", __LINE__, 5);
        trace("[CMD536 CN wire reject] packet build failed error(%d)",
              result.error_code);
        return;
    }
    user->Send(packet);
}

// IDA_EA: 0x825FA8E
// IDA_NAME: _ZN35Dispatcher_UpdateContractOfCubeInfo11check_errorEP5CUserR8MSG_BASE
// DEMANGLED: Dispatcher_UpdateContractOfCubeInfo::check_error(CUser *,MSG_BASE &)
int Dispatcher_UpdateContractOfCubeInfo::check_error(CUser* user,
                                                      MSG_BASE& message) {
    const MSG_UPDATE_CONTRACT_OF_CUBE_INFO& request =
        static_cast<const MSG_UPDATE_CONTRACT_OF_CUBE_INFO&>(message);
    if (!user || request.enabled > 1u ||
        (request.enabled == 1u &&
         cube_contract::MaterialForWireType(request.premium_type) == 0))
        return 23;
    return user->isAffectedPremium(static_cast<ENUM_PREMIUM_TYPE>(
               premium_contract::kCubeContractPremiumType)) ? 0 : 8;
}

// IDA_EA: 0x82609A4
// IDA_NAME: _ZN35Dispatcher_UpdateContractOfCubeInfoD2Ev
// IDA_EA: 0x82609D4
// IDA_NAME: _ZN35Dispatcher_UpdateContractOfCubeInfoD0Ev
// DEMANGLED: Dispatcher_UpdateContractOfCubeInfo::~Dispatcher_UpdateContractOfCubeInfo()
Dispatcher_UpdateContractOfCubeInfo::~Dispatcher_UpdateContractOfCubeInfo() {}

// IDA_EA: 0x8597EFA
// IDA_NAME: _ZN35Dispatcher_UpdateContractOfCubeInfoC2Ev
// DEMANGLED: Dispatcher_UpdateContractOfCubeInfo::Dispatcher_UpdateContractOfCubeInfo(void)
Dispatcher_UpdateContractOfCubeInfo::Dispatcher_UpdateContractOfCubeInfo()
    : IPacketDispatcher<MSG_UPDATE_CONTRACT_OF_CUBE_INFO,
                        stUpdateContractOfCubeInfo,
                        static_cast<ch_state>(0)>() {}
