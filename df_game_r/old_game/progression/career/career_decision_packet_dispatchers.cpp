#include "old_game/progression/career/career_decision_packet_dispatchers.h"

#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "old_game/player/core/cuser.h"
#include "old_game/progression/career/class_growth_protocol.h"
#include "old_game/progression/career/job_level_decision_protocol.h"
#include "old_game/progression/career/level_decision_protocol.h"

#include <stdint.h>

namespace {

const uint8_t kFeatureOwnerUnavailableError = 1u;

template <typename FailureBuilder>
void SendUnavailable(CUser* user, FailureBuilder build_failure) {
    if (!user) {
        return;
    }
    PacketBuf storage;
    PacketGuard response(&storage);
    if (build_failure(response, kFeatureOwnerUnavailableError)) {
        (void)user->Send(response);
    }
}

bool BuildHelpLevelUpFailure(PacketGuard& response, uint8_t error_code) {
    return class_growth_protocol::BuildHelpLevelUpFailureResponse(
        response, error_code);
}

bool BuildEventChangeClassFailure(PacketGuard& response,
                                  uint8_t error_code) {
    return class_growth_protocol::BuildEventChangeClassFailureResponse(
        response, error_code);
}

bool BuildLevelDecisionFailure(PacketGuard& response, uint8_t error_code) {
    return level_decision_protocol::BuildLevelDecisionFailureResponse(
        response, error_code);
}

bool BuildJobLevelDecisionSelectFailure(PacketGuard& response,
                                        uint8_t error_code) {
    return job_level_decision_protocol::
        BuildJobLevelDecisionSelectFailureResponse(response, error_code);
}

bool BuildJobLevelDecisionInfoFailure(PacketGuard& response,
                                      uint8_t error_code) {
    return job_level_decision_protocol::
        BuildJobLevelDecisionInfoFailureResponse(response, error_code);
}

bool BuildJobLevelDecisionChangeFailure(PacketGuard& response,
                                        uint8_t error_code) {
    return job_level_decision_protocol::
        BuildJobLevelDecisionChangeFailureResponse(response, error_code);
}

int ReadUnused(PacketBuf& packet, MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

int ProcessUnused(CUser* user, MSG_BASE& message, ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}

}  // namespace

Dispatcher_HelpLevelUp::Dispatcher_HelpLevelUp()
    : IPacketDispatcher<MSG_BASE, ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_HelpLevelUp::~Dispatcher_HelpLevelUp() {}

int Dispatcher_HelpLevelUp::dispatch_sig(CUser* user, PacketBuf& packet) {
    // The target request is empty.  Decode it exactly even though both valid
    // and malformed requests stay fail-closed: this prevents accepting a
    // future/forged tail as an older command shape.
    // Both an exact empty request and a malformed request receive the same
    // owner-unavailable failure.  Neither path is allowed to query or mutate
    // an event reward state because no durable claim owner exists.
    (void)class_growth_protocol::ReadHelpLevelUpRequest(packet);
    SendUnavailable(user, BuildHelpLevelUpFailure);
    return 0;
}

int Dispatcher_HelpLevelUp::read(PacketBuf& packet, MSG_BASE& message) {
    return ReadUnused(packet, message);
}

int Dispatcher_HelpLevelUp::process(CUser* user,
                                    MSG_BASE& message,
                                    ParamBase& param) {
    return ProcessUnused(user, message, param);
}

Dispatcher_EventChangeClass::Dispatcher_EventChangeClass()
    : IPacketDispatcher<MSG_BASE, ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_EventChangeClass::~Dispatcher_EventChangeClass() {}

int Dispatcher_EventChangeClass::dispatch_sig(CUser* user,
                                               PacketBuf& packet) {
    // A class change is never inferred from the client UI request.  Until the
    // official eligibility and DB transaction owner is restored, this exact
    // empty-body command remains state-free and fail-closed.
    (void)class_growth_protocol::ReadEventChangeClassRequest(packet);
    SendUnavailable(user, BuildEventChangeClassFailure);
    return 0;
}

int Dispatcher_EventChangeClass::read(PacketBuf& packet,
                                      MSG_BASE& message) {
    return ReadUnused(packet, message);
}

int Dispatcher_EventChangeClass::process(CUser* user,
                                         MSG_BASE& message,
                                         ParamBase& param) {
    return ProcessUnused(user, message, param);
}

Dispatcher_LevelDecision::Dispatcher_LevelDecision()
    : IPacketDispatcher<MSG_BASE, ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_LevelDecision::~Dispatcher_LevelDecision() {}

int Dispatcher_LevelDecision::dispatch_sig(CUser* user, PacketBuf& packet) {
    level_decision_protocol::LevelDecisionRequest request = {};
    (void)level_decision_protocol::ReadLevelDecisionRequest(packet, &request);
    SendUnavailable(user, BuildLevelDecisionFailure);
    return 0;
}

int Dispatcher_LevelDecision::read(PacketBuf& packet, MSG_BASE& message) {
    return ReadUnused(packet, message);
}

int Dispatcher_LevelDecision::process(CUser* user,
                                      MSG_BASE& message,
                                      ParamBase& param) {
    return ProcessUnused(user, message, param);
}

Dispatcher_JobLevelDecisionSelect::Dispatcher_JobLevelDecisionSelect()
    : IPacketDispatcher<MSG_BASE, ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_JobLevelDecisionSelect::~Dispatcher_JobLevelDecisionSelect() {}

int Dispatcher_JobLevelDecisionSelect::dispatch_sig(CUser* user,
                                                     PacketBuf& packet) {
    job_level_decision_protocol::JobLevelDecisionSelectRequest request = {};
    (void)job_level_decision_protocol::ReadJobLevelDecisionSelectRequest(
        packet, &request);
    SendUnavailable(user, BuildJobLevelDecisionSelectFailure);
    return 0;
}

int Dispatcher_JobLevelDecisionSelect::read(PacketBuf& packet,
                                            MSG_BASE& message) {
    return ReadUnused(packet, message);
}

int Dispatcher_JobLevelDecisionSelect::process(CUser* user,
                                               MSG_BASE& message,
                                               ParamBase& param) {
    return ProcessUnused(user, message, param);
}

Dispatcher_JobLevelDecisionInfo::Dispatcher_JobLevelDecisionInfo()
    : IPacketDispatcher<MSG_BASE, ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_JobLevelDecisionInfo::~Dispatcher_JobLevelDecisionInfo() {}

int Dispatcher_JobLevelDecisionInfo::dispatch_sig(CUser* user,
                                                   PacketBuf& packet) {
    (void)job_level_decision_protocol::ReadJobLevelDecisionInfoRequest(packet);
    SendUnavailable(user, BuildJobLevelDecisionInfoFailure);
    return 0;
}

int Dispatcher_JobLevelDecisionInfo::read(PacketBuf& packet,
                                          MSG_BASE& message) {
    return ReadUnused(packet, message);
}

int Dispatcher_JobLevelDecisionInfo::process(CUser* user,
                                             MSG_BASE& message,
                                             ParamBase& param) {
    return ProcessUnused(user, message, param);
}

Dispatcher_JobLevelDecisionChange::Dispatcher_JobLevelDecisionChange()
    : IPacketDispatcher<MSG_BASE, ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_JobLevelDecisionChange::~Dispatcher_JobLevelDecisionChange() {}

int Dispatcher_JobLevelDecisionChange::dispatch_sig(CUser* user,
                                                     PacketBuf& packet) {
    job_level_decision_protocol::JobLevelDecisionChangeRequest request = {};
    (void)job_level_decision_protocol::ReadJobLevelDecisionChangeRequest(
        packet, &request);
    SendUnavailable(user, BuildJobLevelDecisionChangeFailure);
    return 0;
}

int Dispatcher_JobLevelDecisionChange::read(PacketBuf& packet,
                                            MSG_BASE& message) {
    return ReadUnused(packet, message);
}

int Dispatcher_JobLevelDecisionChange::process(CUser* user,
                                               MSG_BASE& message,
                                               ParamBase& param) {
    return ProcessUnused(user, message, param);
}
