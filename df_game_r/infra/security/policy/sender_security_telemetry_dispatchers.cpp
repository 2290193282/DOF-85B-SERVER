#include "infra/security/policy/sender_security_telemetry_dispatchers.h"

#include <stdint.h>

#include "infra/log/format/trace.h"
#include "infra/network/packet/PacketHeader.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/security/policy/hack_analyzer_public_abi.h"
#include "infra/security/policy/hades_public_abi.h"
#include "infra/security/policy/packet_dispatcher_guard.h"
#include "infra/security/policy/security_telemetry_command_protocol.h"
#include "old_game/player/core/cuser.h"
#include "old_game/pvp/arena/pvp_room.h"

namespace {

const char kLogFile[] = "sender_security_telemetry_cn.cpp";
const char kAddHackTypeSignature[] =
    "virtual int Dispatcher_AddHackTypeCount::dispatch_sig(CUser*, PacketBuf&)";
const char kAbnormalFunctionSignature[] =
    "virtual int Dispatcher_AbnormalFunctionCall::dispatch_sig(CUser*, PacketBuf&)";
const char kReportClientHackSignature[] =
    "virtual int Dispatcher_ReportClientHack::dispatch_sig(CUser*, PacketBuf&)";
const char kReportPvpLagSignature[] =
    "virtual int Dispatcher_ReportPvPLag::dispatch_sig(CUser*, PacketBuf&)";
const char kVerifyPvpLagSignature[] =
    "virtual int Dispatcher_VerifyPvPLagUser::dispatch_sig(CUser*, PacketBuf&)";
const char kSecurityStatusSignature[] =
    "virtual int Dispatcher_SecurityStatus::dispatch_sig(CUser*, PacketBuf&)";

const int kPvpSeatCount = 8;

bool IsCurrentCommandFrame(PacketBuf& packet, uint16_t command_id) {
    if (packet.get_index() != PacketBuf::PACKET_INDEX_BEGIN ||
        packet.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    const CS_Header* const header =
        reinterpret_cast<const CS_Header*>(packet.get_packet(0));
    return header && security_telemetry_command_protocol::
                         IsCompleteCurrentCommandFrame(
                             packet,
                             header->cmd,
                             header->type,
                             header->length,
                             command_id);
}

unsigned int CurrentCharacNo(CUser* user) {
    return user->getCurCharacR()
               ? static_cast<unsigned int>(user->getCurCharacNo())
               : 0u;
}

int RejectMalformed(const char* signature) {
    return LineFunc(__LINE__, signature, 0, 0);
}

CUser* FindPvpLagTarget(PvP_Room* room,
                        CUser* reporter,
                        uint16_t target_uid) {
    if (!room || !reporter) {
        return 0;
    }
    for (int seat = 0; seat < kPvpSeatCount; ++seat) {
        CUser* const candidate = room->get_user_seat(seat);
        if (!candidate || candidate == reporter || room->IsPvpObserver(seat)) {
            continue;
        }
        if (static_cast<uint16_t>(candidate->get_unique_id()) == target_uid) {
            return candidate;
        }
    }
    return 0;
}

}  // namespace

Dispatcher_AddHackTypeCount::Dispatcher_AddHackTypeCount() {}
Dispatcher_AddHackTypeCount::~Dispatcher_AddHackTypeCount() {}

int Dispatcher_AddHackTypeCount::dispatch_sig(CUser* user,
                                                   PacketBuf& packet) {
    security_telemetry_command_protocol::HackTypeCountRequest request = {};
    if (!IsCurrentCommandFrame(packet, ENUM_CMDPACKET_ADD_HACKTYPE_CNT) ||
        !security_telemetry_command_protocol::ReadHackTypeCount(
            packet, &request)) {
        return RejectMalformed(kAddHackTypeSignature);
    }

    LogManager::logFormat(
        1, kLogFile, kAddHackTypeSignature, 0,
        "[SECURITY_CN][CMD253] account=%u charac=%u hack_type=%u count=%u state=%d",
        static_cast<unsigned int>(user->get_acc_id()),
        CurrentCharacNo(user),
        static_cast<unsigned int>(request.hack_type),
        static_cast<unsigned int>(request.count), user->get_state());

    if (user->get_state() <= 1 || !user->getCurCharacR()) {
        return 0;
    }

    // The current client can report the full u16 type domain.  The old
    // CHackAnalyzer counter arrays are indexed by (type - 101), so preserve
    // the raw type in the Hades/database telemetry owner instead.
    user->getHades()->AddHackTypeCnt(request.hack_type,
                                    request.count, 0, 0);
    reinterpret_cast<WongWork::CHackAnalyzer*>(
        static_cast<uintptr_t>(user->get_acc_id()))->ReqDBSaveHackInfo(
        CurrentCharacNo(user), request.hack_type, 0,
        static_cast<int>(request.count));
    return 0;
}

int Dispatcher_AddHackTypeCount::read(PacketBuf& packet,
                                          MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

int Dispatcher_AddHackTypeCount::process(CUser* user,
                                             MSG_BASE& message,
                                             ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}

Dispatcher_AbnormalFunctionCall::Dispatcher_AbnormalFunctionCall() {}
Dispatcher_AbnormalFunctionCall::~Dispatcher_AbnormalFunctionCall() {}

int Dispatcher_AbnormalFunctionCall::dispatch_sig(CUser* user,
                                                       PacketBuf& packet) {
    security_telemetry_command_protocol::AbnormalFunctionRequest request = {};
    if (!IsCurrentCommandFrame(packet,
                               ENUM_CMDPACKET_ABNORMAL_FUNCTION_CALL) ||
        !security_telemetry_command_protocol::ReadAbnormalFunction(
            packet, &request)) {
        return RejectMalformed(kAbnormalFunctionSignature);
    }
    LogManager::logFormat(
        1, kLogFile, kAbnormalFunctionSignature, 0,
        "[SECURITY_CN][CMD396] account=%u charac=%u code=%u value=%u state=%d",
        static_cast<unsigned int>(user->get_acc_id()),
        CurrentCharacNo(user),
        request.code, request.value, user->get_state());
    return 0;
}

int Dispatcher_AbnormalFunctionCall::read(PacketBuf& packet,
                                              MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

int Dispatcher_AbnormalFunctionCall::process(CUser* user,
                                                 MSG_BASE& message,
                                                 ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}

Dispatcher_ReportClientHack::Dispatcher_ReportClientHack() {}
Dispatcher_ReportClientHack::~Dispatcher_ReportClientHack() {}

int Dispatcher_ReportClientHack::dispatch_sig(CUser* user,
                                                   PacketBuf& packet) {
    security_telemetry_command_protocol::ClientHackReportRequest request = {};
    if (!IsCurrentCommandFrame(packet, ENUM_CMDPACKET_REPORT_CLIENT_HACK) ||
        !security_telemetry_command_protocol::ReadClientHackReport(
            packet, &request)) {
        return RejectMalformed(kReportClientHackSignature);
    }
    LogManager::logFormat(
        1, kLogFile, kReportClientHackSignature, 0,
        "[SECURITY_CN][CMD474] account=%u charac=%u kind=%u value=%u has_elapsed=%u elapsed=%u state=%d",
        static_cast<unsigned int>(user->get_acc_id()),
        CurrentCharacNo(user),
        static_cast<unsigned int>(request.kind), request.value,
        request.has_elapsed_seconds ? 1u : 0u, request.elapsed_seconds,
        user->get_state());
    return 0;
}

int Dispatcher_ReportClientHack::read(PacketBuf& packet,
                                          MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

int Dispatcher_ReportClientHack::process(CUser* user,
                                             MSG_BASE& message,
                                             ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}

Dispatcher_ReportPvPLag::Dispatcher_ReportPvPLag() {}
Dispatcher_ReportPvPLag::~Dispatcher_ReportPvPLag() {}

int Dispatcher_ReportPvPLag::dispatch_sig(CUser* user,
                                               PacketBuf& packet) {
    security_telemetry_command_protocol::PvpLagRequest request = {};
    if (!IsCurrentCommandFrame(packet, ENUM_CMDPACKET_REPORT_PVP_LAG) ||
        !security_telemetry_command_protocol::ReadPvpLag(packet, &request)) {
        return RejectMalformed(kReportPvpLagSignature);
    }

    PvP_Room* const room = user->GetPVPRoom();
    const int reporter_seat = room ? room->get_user_seat(user) : -1;
    CUser* const target =
            reporter_seat >= 0 && reporter_seat < kPvpSeatCount &&
                !room->IsPvpObserver(reporter_seat)
            ? FindPvpLagTarget(room, user, request.target_uid)
            : 0;
    LogManager::logFormat(
        1, kLogFile, kReportPvpLagSignature, 0,
        "[SECURITY_CN][CMD481] reporter_account=%u reporter_uid=%u target_uid=%u average_lag=%u room=%d target_found=%d",
        static_cast<unsigned int>(user->get_acc_id()),
        static_cast<unsigned int>(
            static_cast<uint16_t>(user->get_unique_id())),
        static_cast<unsigned int>(request.target_uid), request.average_lag,
        room ? room->get_index() : -1, target ? 1 : 0);

    // The current-CN sender is reached from the periodic PVP tick and can report
    // every remote seat on each roughly ten-second cycle.  The original
    // server-side threshold/consensus decision that selected a target for
    // NOTI417 is not present in the 0627 source (its CMD481/482 slots are
    // unregistered).  Treat this packet as telemetry only: emitting NOTI417
    // for every sample would create a client prompt storm and invent policy.
    return 0;
}

int Dispatcher_ReportPvPLag::read(PacketBuf& packet,
                                      MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

int Dispatcher_ReportPvPLag::process(CUser* user,
                                         MSG_BASE& message,
                                         ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}

Dispatcher_VerifyPvPLagUser::Dispatcher_VerifyPvPLagUser() {}
Dispatcher_VerifyPvPLagUser::~Dispatcher_VerifyPvPLagUser() {}

int Dispatcher_VerifyPvPLagUser::dispatch_sig(CUser* user,
                                                    PacketBuf& packet) {
    if (!IsCurrentCommandFrame(packet,
                               ENUM_CMDPACKET_VERIFY_PVP_LAG_USER) ||
        !security_telemetry_command_protocol::
             ReadEmptyPvpLagVerification(packet)) {
        return RejectMalformed(kVerifyPvpLagSignature);
    }

    PvP_Room* const room = user->GetPVPRoom();
    LogManager::logFormat(
        1, kLogFile, kVerifyPvpLagSignature, 0,
        "[SECURITY_CN][CMD482] target_account=%u target_uid=%u room=%d state=%d",
        static_cast<unsigned int>(user->get_acc_id()),
        static_cast<unsigned int>(
            static_cast<uint16_t>(user->get_unique_id())),
        room ? room->get_index() : -1, user->get_state());

    // The client proves that NOTI418 causes this empty report, but the old
    // server has no authoritative challenge-selection/correlation owner.
    // Preserve the exact packet as telemetry without fabricating a successful
    // correlation or a punishment notification.
    return 0;
}

int Dispatcher_VerifyPvPLagUser::read(PacketBuf& packet,
                                          MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

int Dispatcher_VerifyPvPLagUser::process(CUser* user,
                                             MSG_BASE& message,
                                             ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}

Dispatcher_SecurityStatus::Dispatcher_SecurityStatus() {}
Dispatcher_SecurityStatus::~Dispatcher_SecurityStatus() {}

int Dispatcher_SecurityStatus::dispatch_sig(CUser* user,
                                                PacketBuf& packet) {
    security_telemetry_command_protocol::SecurityStatusRequest request = {};
    if (!IsCurrentCommandFrame(packet, ENUM_CMDPACKET_SECURITY_STATUS) ||
        !security_telemetry_command_protocol::ReadSecurityStatus(
            packet, &request)) {
        return RejectMalformed(kSecurityStatusSignature);
    }

    // ABACA current-CN direct writers use two i32 values for actions
    // 0..8/12/13/15/17/19 and three for action 14.  This dispatcher records
    // the report only; it neither acknowledges nor invents punishment state.
    LogManager::logFormat(
        1, kLogFile, kSecurityStatusSignature, 0,
        "[SECURITY_CN][CMD594] account=%u charac=%u action=%u value=%u detail=%u count=%u state=%d",
        static_cast<unsigned int>(user->get_acc_id()),
        CurrentCharacNo(user),
        request.action, request.value, request.detail,
        static_cast<unsigned int>(request.value_count), user->get_state());
    return 0;
}

int Dispatcher_SecurityStatus::read(PacketBuf& packet,
                                        MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

int Dispatcher_SecurityStatus::process(CUser* user,
                                           MSG_BASE& message,
                                           ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}
