#include "old_game/progression/career/packet_dispatcher_expert_job.h"

#include <limits.h>

#include "common/manager/global_data.h"
#include "common/manager/global_tools.h"
#include "infra/network/dispatcher/packet_dispatcher_msg_template.tpp"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/security/policy/secu_protection_field_abi.h"
#include "infra/security/policy/service_restrict_manager_abi.h"
#include "old_game/player/core/cuser.h"
#include "old_game/progression/career/expert_job_giveup_runtime.h"

namespace {

enum {
    kInvalidExpertJobRequest = 19,
    kMaximumExpertCompoundCount = 1000,
};

}  // namespace

stCompoundItemByExpertJobParam::stCompoundItemByExpertJobParam()
    : ParamBase(), result(0) {}

stCompoundItemByExpertJobParam::~stCompoundItemByExpertJobParam() {}

stGiveupExpertJobParam::stGiveupExpertJobParam()
    : ParamBase(), result(0) {}

stGiveupExpertJobParam::~stGiveupExpertJobParam() {}

template class IPacketDispatcher<MSG_COMPOUND_ITEM_BY_EXPERT_JOB,
                                 stCompoundItemByExpertJobParam,
                                 static_cast<ch_state>(3)>;
template class IPacketDispatcher<MSG_GIVEUP_EXPERT_JOB,
                                 stGiveupExpertJobParam,
                                 static_cast<ch_state>(3)>;

Dispatcher_CompoundItemByExpertJob::Dispatcher_CompoundItemByExpertJob()
    : IPacketDispatcher<MSG_COMPOUND_ITEM_BY_EXPERT_JOB,
                        stCompoundItemByExpertJobParam,
                        static_cast<ch_state>(3)>() {}

Dispatcher_CompoundItemByExpertJob::~Dispatcher_CompoundItemByExpertJob() {}

int Dispatcher_CompoundItemByExpertJob::read(PacketBuf& packet,
                                              MSG_BASE& base_message) {
    MSG_COMPOUND_ITEM_BY_EXPERT_JOB& message =
        static_cast<MSG_COMPOUND_ITEM_BY_EXPERT_JOB&>(base_message);
    if (packet.get_int(message.recipe_selector) != 1 ||
        packet.get_short(message.compound_count) != 1 ||
        packet.get_short(message.card_slot) != 1 ||
        !packet.is_business_read_complete()) {
        // In particular, the 0828 six-byte body is invalid for DNF12.
        return 1;
    }
    if (message.recipe_selector == 0u ||
        message.recipe_selector > static_cast<uint32_t>(INT_MAX) ||
        message.compound_count == 0u ||
        message.compound_count > kMaximumExpertCompoundCount ||
        message.card_slot < -1) {
        return 1;
    }
    return 0;
}

int Dispatcher_CompoundItemByExpertJob::process(CUser* user,
                                                 MSG_BASE& base_message,
                                                 ParamBase& base_param) {
    const MSG_COMPOUND_ITEM_BY_EXPERT_JOB& message =
        static_cast<const MSG_COMPOUND_ITEM_BY_EXPERT_JOB&>(base_message);
    stCompoundItemByExpertJobParam& param =
        static_cast<stCompoundItemByExpertJobParam&>(base_param);

    if (!user || !user->getCurCharacR() ||
        user->get_state() != 3 ||
        !user->GetCurCharacExpertJobType() || user->CheckInTrade()) {
        param.result = kInvalidExpertJobRequest;
        return 0;
    }

    ServiceRestrictManager* const restrict_manager =
        ARAD::Singleton<ServiceRestrictManager>::Get();
    if (!restrict_manager ||
        restrict_manager->isRestricted(user, RestrictCategory::AuthMobile, 19)) {
        param.result = 209;
        return 0;
    }
    if (!GlobalData::s_pSecuProtectionField) {
        param.result = kInvalidExpertJobRequest;
        return 0;
    }
    const int security_result = GlobalData::s_pSecuProtectionField->Check(
        user, static_cast<SECURITY_PROTCTION>(28));
    if (security_result != 0) {
        param.result = security_result;
        return 0;
    }

    param.result = user->compound_item(
        static_cast<int>(message.recipe_selector),
        true,
        message.compound_count,
        static_cast<int>(ENUM_CMDPACKET_COMPOUND_ITEM_BY_EXPERT_JOB),
        message.card_slot);
    return 0;
}

void Dispatcher_CompoundItemByExpertJob::send(CUser* user,
                                               ParamBase& base_param) {
    const stCompoundItemByExpertJobParam& param =
        static_cast<const stCompoundItemByExpertJobParam&>(base_param);
    // Success is emitted by the compound transaction only after its response
    // and projected NOTI205 have both finalized and every owner has committed.
    // A post-RNG/post-commit compound invariant uses DisConnSig(source 6).
    // That path marks ProgLogout before its asynchronous disconnect queue is
    // drained, so suppress the otherwise retryable CMD238 error while the
    // socket may still be writable.  Ordinary validation errors still reply.
    if (param.result != 0 && user && !user->IsProgLogout()) {
        static_cast<void>(user->SendCmdErrorPacket(
            ENUM_CMDPACKET_COMPOUND_ITEM_BY_EXPERT_JOB,
            static_cast<unsigned char>(param.result)));
    }
}

Dispatcher_GiveupExpertJob::Dispatcher_GiveupExpertJob()
    : IPacketDispatcher<MSG_GIVEUP_EXPERT_JOB,
                        stGiveupExpertJobParam,
                        static_cast<ch_state>(3)>() {}

Dispatcher_GiveupExpertJob::~Dispatcher_GiveupExpertJob() {}

int Dispatcher_GiveupExpertJob::read(PacketBuf& packet,
                                     MSG_BASE& base_message) {
    (void)base_message;
    return packet.is_business_read_complete() ? 0 : 1;
}

int Dispatcher_GiveupExpertJob::process(CUser* user,
                                        MSG_BASE& base_message,
                                        ParamBase& base_param) {
    (void)base_message;
    stGiveupExpertJobParam& param =
        static_cast<stGiveupExpertJobParam&>(base_param);
    if (!user || !user->getCurCharacR() || user->get_state() != 3 ||
        !user->GetCurCharacExpertJobType()) {
        param.result = kInvalidExpertJobRequest;
        return 0;
    }

    // Success is emitted only by the Taiwan36 durable-ACK continuation.  A
    // successful queue admission is deliberately not a command success.
    param.result = expert_job_giveup::Begin(user)
                       ? 0
                       : kInvalidExpertJobRequest;
    return 0;
}

void Dispatcher_GiveupExpertJob::send(CUser* user, ParamBase& base_param) {
    const stGiveupExpertJobParam& param =
        static_cast<const stGiveupExpertJobParam&>(base_param);
    if (param.result != 0) {
        static_cast<void>(user->SendCmdErrorPacket(
            ENUM_CMDPACKET_GIVEUP_EXPERT_JOB,
            static_cast<unsigned char>(param.result)));
    }
}
