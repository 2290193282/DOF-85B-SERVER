#include "old_game/player/core/packet_dispatcher_mercenary_return.h"

#include "common/manager/global_tools.h"
#include "infra/log/format/trace.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/dispatcher/packet_dispatcher_msg_template.tpp"
#include "infra/network/packet/packet_guard.h"
#include "old_game/player/core/mercenary_packet_protocol.h"

// This semantic C/userinfo owner emits the original state-0 generic triplet.
// PacketDispatcher registers the concrete Dispatcher_Mercenary_Return below.
// IDA_EA: 0x824D69C
// IDA_NAME: _ZN17IPacketDispatcherI18MsgMercenaryReturn25SendMercenaryReturnResultL8ch_state0EE17dispatch_templateEP5CUserR9PacketBuf
// DEMANGLED: IPacketDispatcher<MsgMercenaryReturn,SendMercenaryReturnResult,(ch_state)0>::dispatch_template(CUser *,PacketBuf &)
// IDA_EA: 0x824D7EC
// IDA_NAME: _ZN17IPacketDispatcherI18MsgMercenaryReturn25SendMercenaryReturnResultL8ch_state0EE12dispatch_sigEP5CUserR9PacketBuf
// DEMANGLED: IPacketDispatcher<MsgMercenaryReturn,SendMercenaryReturnResult,(ch_state)0>::dispatch_sig(CUser *,PacketBuf &)
// IDA_EA: 0x824D7F6
// IDA_NAME: _ZN17IPacketDispatcherI18MsgMercenaryReturn25SendMercenaryReturnResultL8ch_state0EE11check_stateEP5CUserR9PacketBuf
// DEMANGLED: IPacketDispatcher<MsgMercenaryReturn,SendMercenaryReturnResult,(ch_state)0>::check_state(CUser *,PacketBuf &)
// IDA_EA: 0x825BB9C
// IDA_NAME: _ZN17IPacketDispatcherI18MsgMercenaryReturn25SendMercenaryReturnResultL8ch_state0EED2Ev
// DEMANGLED: IPacketDispatcher<MsgMercenaryReturn,SendMercenaryReturnResult,(ch_state)0>::~IPacketDispatcher()
// IDA_EA: 0x825BBCC
// IDA_NAME: _ZN17IPacketDispatcherI18MsgMercenaryReturn25SendMercenaryReturnResultL8ch_state0EED0Ev
// DEMANGLED: IPacketDispatcher<MsgMercenaryReturn,SendMercenaryReturnResult,(ch_state)0>::~IPacketDispatcher()
// IDA_EA: 0x825D642
// IDA_NAME: _ZN17IPacketDispatcherI18MsgMercenaryReturn25SendMercenaryReturnResultL8ch_state0EE4sendEP5CUserR9ParamBase
// DEMANGLED: IPacketDispatcher<MsgMercenaryReturn,SendMercenaryReturnResult,(ch_state)0>::send(CUser *,ParamBase &)
// IDA_EA: 0x8598E2E
// IDA_NAME: _ZN17IPacketDispatcherI18MsgMercenaryReturn25SendMercenaryReturnResultL8ch_state0EEC2Ev
// DEMANGLED: IPacketDispatcher<MsgMercenaryReturn,SendMercenaryReturnResult,(ch_state)0>::IPacketDispatcher(void)
template class IPacketDispatcher<MsgMercenaryReturn,
                                 SendMercenaryReturnResult,
                                 static_cast<ch_state>(0)>;

// IDA_EA: 0x824D624
// IDA_NAME: _ZN25SendMercenaryReturnResultC2Ev
// DEMANGLED: SendMercenaryReturnResult::SendMercenaryReturnResult(void)
SendMercenaryReturnResult::SendMercenaryReturnResult()
    : ParamBase(),
      reward_result() {}

// IDA_EA: 0x824D64E
// IDA_NAME: _ZN25SendMercenaryReturnResultD2Ev
// DEMANGLED: SendMercenaryReturnResult::~SendMercenaryReturnResult()
// IDA_EA: 0x824D67E
// IDA_NAME: _ZN25SendMercenaryReturnResultD0Ev
// DEMANGLED: SendMercenaryReturnResult::~SendMercenaryReturnResult()
SendMercenaryReturnResult::~SendMercenaryReturnResult() {}

// IDA_EA: 0x859799E
// IDA_NAME: _ZN27Dispatcher_Mercenary_ReturnC2Ev
// DEMANGLED: Dispatcher_Mercenary_Return::Dispatcher_Mercenary_Return(void)
Dispatcher_Mercenary_Return::Dispatcher_Mercenary_Return()
    : IPacketDispatcher<MsgMercenaryReturn,
                        SendMercenaryReturnResult,
                        static_cast<ch_state>(0)>() {}

// IDA_EA: 0x824474C
// IDA_NAME: _ZN27Dispatcher_Mercenary_ReturnD2Ev
// DEMANGLED: Dispatcher_Mercenary_Return::~Dispatcher_Mercenary_Return()
// IDA_EA: 0x824477C
// IDA_NAME: _ZN27Dispatcher_Mercenary_ReturnD0Ev
// DEMANGLED: Dispatcher_Mercenary_Return::~Dispatcher_Mercenary_Return()
Dispatcher_Mercenary_Return::~Dispatcher_Mercenary_Return() {}

// IDA_EA: 0x81DD904
// IDA_NAME: _ZN27Dispatcher_Mercenary_Return4readER9PacketBufR8MSG_BASE
// DEMANGLED: Dispatcher_Mercenary_Return::read(PacketBuf &,MSG_BASE &)
int Dispatcher_Mercenary_Return::read(PacketBuf& packet, MSG_BASE& message) {
    MsgMercenaryReturn& input = static_cast<MsgMercenaryReturn&>(message);
    mercenary_packet_protocol::ReturnRequest request;
    if (mercenary_packet_protocol::ReadReturnRequest(packet, &request)) {
        input.reason = static_cast<char>(request.reason);
        input.charac_no = request.charac_no;
        return 0;
    }
    return LineFunc(20104,
                    "virtual int Dispatcher_Mercenary_Return::read(PacketBuf&, MSG_BASE&)",
                    0,
                    0);
}

// IDA_EA: 0x81DD99C
// IDA_NAME: _ZN27Dispatcher_Mercenary_Return7processEP5CUserR8MSG_BASER9ParamBase
// DEMANGLED: Dispatcher_Mercenary_Return::process(CUser *,MSG_BASE &,ParamBase &)
int Dispatcher_Mercenary_Return::process(CUser* user,
                                         MSG_BASE& message,
                                         ParamBase& param) {
    if (!user) {
        return -1;
    }
    if (user->get_state() != 3) {
        return -1;
    }

    const MsgMercenaryReturn& input =
        static_cast<const MsgMercenaryReturn&>(message);
    SendMercenaryReturnResult& result =
        static_cast<SendMercenaryReturnResult&>(param);
    result.return_result = static_cast<uint8_t>(
        user->Return_Mercenary_Charac(input.charac_no, result.reward_result));
    result.reason = input.reason;
    result.charac_no = input.charac_no;
    LogManager::logFormat(
        1, __FILE__, "Dispatcher_Mercenary_Return::process", 0,
        "[MERCENARY_RETURN] current_charac=%d target_charac=%u reason=%u result=%u base_gold=%d bonus_gold=%d item_reward=%u",
        user->getCurCharacNo(), input.charac_no,
        static_cast<unsigned int>(static_cast<uint8_t>(input.reason)),
        static_cast<unsigned int>(result.return_result),
        result.reward_result.first_dword, result.reward_result.second_dword,
        static_cast<unsigned int>(result.reward_result.success_flag));
    return 0;
}

// IDA_EA: 0x81DDA1C
// IDA_NAME: _ZN27Dispatcher_Mercenary_Return4sendEP5CUserR9ParamBase
// DEMANGLED: Dispatcher_Mercenary_Return::send(CUser *,ParamBase &)
void Dispatcher_Mercenary_Return::send(CUser* user, ParamBase& param) {
    const SendMercenaryReturnResult& result =
        static_cast<const SendMercenaryReturnResult&>(param);
    PacketGuard packet;
    bool built = false;
    if (result.return_result != 0) {
        mercenary_packet_protocol::ReturnSuccessBody body;
        body.reason = static_cast<uint8_t>(result.reason);
        body.charac_no = result.charac_no;
        body.reward_value0 = result.reward_result.first_dword;
        body.reward_value1 = result.reward_result.second_dword;
        body.reward_success = result.reward_result.success_flag;
        built = mercenary_packet_protocol::BuildReturnSuccessResponse(packet,
                                                                      body);
    } else {
        // Preserve the official owner result-to-error mapping until a target
        // runtime failure capture proves a different business error code.
        built = mercenary_packet_protocol::BuildReturnFailureResponse(
            packet, static_cast<uint8_t>(result.reason));
    }
    if (built) {
        user->Send(packet);
    }
}
