#include "old_game/progression/career/expert_job_store_dispatchers.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "old_game/player/core/cuser.h"
#include "old_game/progression/career/expert_job_store_protocol.h"
#include "old_game/progression/career/disjoint_machine_protocol.h"
#include "old_game/progression/career/expert_job_disjointer.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "infra/log/format/log_manager.h"

namespace {

const uint8_t kExpertJobStoreOwnerUnavailableError = 19u;

bool IsTownUser(CUser* user) {
    return user && user->get_state() == 3 && user->getCurCharacR() &&
           !user->isLocked4DataLoad() && !user->CheckInTrade();
}

void SendStoreError(CUser* user, ENUM_CMDPACKET command, int error) {
    if (user && error) user->SendCmdErrorPacket(command,
                                              static_cast<uint8_t>(error));
}

bool SendOwnerUnavailable(CUser* user, ENUM_CMDPACKET command) {
    if (!user) {
        return false;
    }
    PacketGuard response;
    if (!response.get() ||
        !expert_job::BuildExpertJobStoreCommandFailure(
            response,
            static_cast<int>(command),
            kExpertJobStoreOwnerUnavailableError)) {
        return false;
    }
    return user->Send(response) != 0;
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

Dispatcher_CreateExpertJobStore::Dispatcher_CreateExpertJobStore()
    : IPacketDispatcher<MSG_BASE, ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_CreateExpertJobStore::~Dispatcher_CreateExpertJobStore() {}

int Dispatcher_CreateExpertJobStore::dispatch_sig(CUser* user,
                                                   PacketBuf& packet) {
    expert_job::CreateExpertJobStoreRequest request;
    if (!expert_job::ReadCreateExpertJobStoreRequest(packet, &request)) {
        return 0;
    }
    int error = 19;
    if (IsTownUser(user) && request.store_type == 0 &&
        user->GetCurCharacExpertJobType() == 3 &&
        !user->GetCurCharacExpertJob() && !user->GetParty() &&
        GlobalData::s_ExpertJobMgr) {
        expert_job::CExpertJob* job = GlobalData::s_ExpertJobMgr->AcquireExpertJob(
            static_cast<ENUM_EXPERT_JOB_TYPE>(3));
        if (job) {
            user->SetCurCharacExpertJob(job);
            error = static_cast<expert_job::CDisjointer*>(job)->OnCreateDisjointStore(
                user, request.title_cp936.c_str(), request.cost,
                request.position_x, request.position_y, true);
            if (error) {
                user->SetCurCharacExpertJob(0);
                GlobalData::s_ExpertJobMgr->FreeExpertJob(job);
            }
        }
    }
    LogManager::logFormat(1, __FILE__, __FUNCTION__, __LINE__,
        "[EXPERT_STORE][CREATE] charac=%d type=%u result=%d",
        user ? user->getCurCharacNo() : 0, request.store_type, error);
    SendStoreError(user, ENUM_CMDPACKET_CREATE_EXPERT_JOB_STORE, error);
    return 0;
}

int Dispatcher_CreateExpertJobStore::read(PacketBuf& packet,
                                           MSG_BASE& message) {
    return ReadUnused(packet, message);
}

int Dispatcher_CreateExpertJobStore::process(CUser* user,
                                              MSG_BASE& message,
                                              ParamBase& param) {
    return ProcessUnused(user, message, param);
}

Dispatcher_EnterExpertJobStore::Dispatcher_EnterExpertJobStore()
    : IPacketDispatcher<MSG_BASE, ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_EnterExpertJobStore::~Dispatcher_EnterExpertJobStore() {}

int Dispatcher_EnterExpertJobStore::dispatch_sig(CUser* user,
                                                  PacketBuf& packet) {
    expert_job::EnterExpertJobStoreRequest request;
    if (!expert_job::ReadEnterExpertJobStoreRequest(packet, &request)) {
        return 0;
    }
    int error = 19;
    GameWorld* world = G_GameWorld();
    CUser* owner = world ? world->find_from_world(request.store_unique_id) : 0;
    if (IsTownUser(user) && IsTownUser(owner) &&
        owner->getCurCharacVill() == user->getCurCharacVill() &&
        owner->get_area(false) == user->get_area(false) &&
        (!user->GetCurCharacExpertJob() || user == owner)) {
        expert_job::CExpertJob* job = owner->GetCurCharacExpertJob();
        if (job && job->GetType() == 3 && owner->GetCurCharacExpertJobType() == 3 &&
            static_cast<expert_job::CDisjointer*>(job)->isMine(owner)) {
            error = static_cast<expert_job::CDisjointer*>(job)
                        ->OnEnterDisjointStore(user, true);
        }
    }
    SendStoreError(user, ENUM_CMDPACKET_ENTER_EXPERT_JOB_STORE, error);
    return 0;
}

int Dispatcher_EnterExpertJobStore::read(PacketBuf& packet,
                                          MSG_BASE& message) {
    return ReadUnused(packet, message);
}

int Dispatcher_EnterExpertJobStore::process(CUser* user,
                                             MSG_BASE& message,
                                             ParamBase& param) {
    return ProcessUnused(user, message, param);
}

Dispatcher_UseEnchantStore::Dispatcher_UseEnchantStore()
    : IPacketDispatcher<MSG_BASE, ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_UseEnchantStore::~Dispatcher_UseEnchantStore() {}

int Dispatcher_UseEnchantStore::dispatch_sig(CUser* user,
                                              PacketBuf& packet) {
    expert_job::UseEnchantStoreRequest request;
    if (!expert_job::ReadUseEnchantStoreRequest(packet, &request)) {
        return 0;
    }
    (void)request;
    (void)SendOwnerUnavailable(user, ENUM_CMDPACKET_USE_ENCHANT_STORE);
    return 0;
}

int Dispatcher_UseEnchantStore::read(PacketBuf& packet,
                                      MSG_BASE& message) {
    return ReadUnused(packet, message);
}

int Dispatcher_UseEnchantStore::process(CUser* user,
                                         MSG_BASE& message,
                                         ParamBase& param) {
    return ProcessUnused(user, message, param);
}

Dispatcher_RepairExpertJobStore::Dispatcher_RepairExpertJobStore()
    : IPacketDispatcher<MSG_BASE, ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_RepairExpertJobStore::~Dispatcher_RepairExpertJobStore() {}

int Dispatcher_RepairExpertJobStore::dispatch_sig(CUser* user,
                                                   PacketBuf& packet) {
    if (!expert_job::IsExactEmptyRepairExpertJobStoreRequest(packet)) {
        return 0;
    }
    int error = 19;
    if (IsTownUser(user) && user->GetCurCharacExpertJobType() == 3 &&
        !user->GetCurCharacExpertJob()) {
        error = expert_job::CDisjointer::OnRepairDisjointMachine(user, true);
    }
    SendStoreError(user, ENUM_CMDPACKET_REPAIR_EXPERT_JOB_STORE, error);
    return 0;
}

int Dispatcher_RepairExpertJobStore::read(PacketBuf& packet,
                                           MSG_BASE& message) {
    return ReadUnused(packet, message);
}

int Dispatcher_RepairExpertJobStore::process(CUser* user,
                                              MSG_BASE& message,
                                              ParamBase& param) {
    return ProcessUnused(user, message, param);
}

Dispatcher_CloseExpertJobStore::Dispatcher_CloseExpertJobStore()
    : IPacketDispatcher<MSG_BASE, ParamBase, static_cast<ch_state>(0)>() {}
Dispatcher_CloseExpertJobStore::~Dispatcher_CloseExpertJobStore() {}

int Dispatcher_CloseExpertJobStore::dispatch_sig(CUser* user, PacketBuf& packet) {
    if (!expert_job::disjoint_protocol::IsExactEmptyCommandRequest(
            packet, ENUM_CMDPACKET_CLOSE_EXPERT_JOB_STORE) || !IsTownUser(user))
        return 0;
    expert_job::CExpertJob* job = user->GetCurCharacExpertJob();
    if (job && job->GetType() == 3 &&
        static_cast<expert_job::CDisjointer*>(job)->isMine(user)) {
        job->OnCloseMission(user, static_cast<expert_job::ENUM_CLOSE_MISSION_TYPE>(0));
    }
    // CN12 sends CMD601 without registering a command-response handler.
    return 0;
}
int Dispatcher_CloseExpertJobStore::read(PacketBuf& packet, MSG_BASE& message) {
    return ReadUnused(packet, message);
}
int Dispatcher_CloseExpertJobStore::process(CUser* user, MSG_BASE& message,
                                           ParamBase& param) {
    return ProcessUnused(user, message, param);
}
