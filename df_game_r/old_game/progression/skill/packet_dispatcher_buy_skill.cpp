#include "old_game/progression/skill/packet_dispatcher_buy_skill.h"

#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/global_tools.h"
#include "common/manager/user_history_log_abi.h"
#include "old_game/social/guild/guild_server_proxy_abi.h"
#include "common/manager/history_log_abi.h"
#include "infra/security/policy/service_restrict_manager_abi.h"
#include "old_game/progression/quest/quest_runtime.h"
#include "old_game/progression/skill/skill_command_response_protocol.h"
#include "old_game/progression/skill/skill_runtime.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_game/player/core/cuser.h"
#include "infra/log/format/trace.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"

namespace {

buySkillInfo* BuyInfos(stOnBuySkillParam& param) {
    return param.buy_skill_infos;
}

bool IsGuildSkill(unsigned char skill_index) {
    return skill_index > 0xc7u && skill_index <= 0xd0u;
}

bool SkillTreeMatches(const CUser* user, unsigned char requested_tree) {
    const int tree = user->GetCurCharacSkillTreeIndex();
    return (tree != -1 && tree != 0) ? requested_tree == 1u
                                     : requested_tree != 1u;
}

unsigned char ErrorCodeForBuySkillResult(int result) {
    switch (result) {
        case -6: return 92;
        case -5: return 91;
        case -4: return 1;
        case -3: return 18;
        case -2: return 22;
        case -1: return 21;
        default: return 0;
    }
}

const char* BuySkillResultReason(int result) {
    switch (result) {
        case -6: return "guild_level_rejected";
        case -5: return "guild_fund_rejected";
        case -4: return "invalid_user_or_skill_cost";
        case -3: return "growth_level_or_prerequisite_rejected";
        case -2: return "insufficient_sp_or_sfp";
        case -1: return "skill_or_slot_not_found";
        default: return result >= 0 ? "accepted" : "unknown_reject";
    }
}

void SendBuySkillFailure(CUser* user, unsigned char error_code) {
    PacketGuard response;
    PacketBuf* const response_packet = response.get();
    if (user && response_packet &&
        skill_command_response::BuildSkillCommandFailure(
                    *response_packet,
                    ENUM_CMDPACKET_BUY_SKILL,
                    error_code)) {
        user->Send(response);
    }
}

void LogBuySkillDecision(const CUser* user,
                         unsigned char skill_index,
                         unsigned char requested_level,
                         unsigned char requested_tree,
                         int result,
                         const char* reason) {
    if (!user) return;
    LogManager::logFormat(
        1,
        "skill_buy_diag.cpp",
        "DisPatcher_BuySkill::master_new_skill_process",
        0,
        "[SKILL_BUY][CMD29] skill=%u requested_level=%u requested_tree=%u "
        "current_tree=%d job=%d raw_grow=%d first_grow=%d second_grow=%d "
        "result=%d reason=%s",
        static_cast<unsigned int>(skill_index),
        static_cast<unsigned int>(requested_level),
        static_cast<unsigned int>(requested_tree),
        user->GetCurCharacSkillTreeIndex(),
        user->get_charac_job(),
        static_cast<int>(user->getCurCharacGrowType()),
        user->getCurCharFirstGrowType(),
        static_cast<int>(user->getCurCharSecondGrowType()),
        result,
        reason ? reason : "unknown");
}

struct PlannedSkillPurchase {
    bool guild_skill;
    bool refund;
    int result_slot;
    int resulting_level;
    int points_before;
    int points_after;
    int guild_gold;
    int guild_level;
    short guild_skill_points;
};

ENUM_SKILL_TREE_KIND NormalSkillTree(unsigned char tree) {
    return tree == 1u ? ENUM_SKILL_TREE_1 : ENUM_SKILL_TREE_0;
}

ENUM_SKILL_TREE_KIND SpecialSkillTree(unsigned char tree) {
    return tree == 1u ? ENUM_SKILL_TREE_SFP_1 : ENUM_SKILL_TREE_SFP_0;
}

}  // namespace

// IDA_EA: 0x85950C4
// IDA_NAME: _ZN19DisPatcher_BuySkillC2Ev
// DEMANGLED: DisPatcher_BuySkill::DisPatcher_BuySkill(void)
DisPatcher_BuySkill::DisPatcher_BuySkill()
    : IPacketDispatcher<MSG_BUY_SKILL, stOnBuySkillParam,
                        static_cast<ch_state>(3)>() {}

// IDA_EA: 0x8231F96
// IDA_NAME: _ZN19DisPatcher_BuySkillD2Ev
// DEMANGLED: DisPatcher_BuySkill::~DisPatcher_BuySkill()
// IDA_EA: 0x8231FC6
// IDA_NAME: _ZN19DisPatcher_BuySkillD0Ev
// DEMANGLED: DisPatcher_BuySkill::~DisPatcher_BuySkill()
DisPatcher_BuySkill::~DisPatcher_BuySkill() {}

// IDA_EA: 0x8231FE4
// IDA_NAME: _ZN19DisPatcher_BuySkill11check_stateEP5CUserR9PacketBuf
// DEMANGLED: DisPatcher_BuySkill::check_state(CUser *,PacketBuf &)
int DisPatcher_BuySkill::check_state(CUser* user, PacketBuf& packet) {
    (void)packet;
    return user && user->get_state() == 3
               ? 0
               : LineFunc(265,
                          "virtual int DisPatcher_BuySkill::check_state(CUser*, PacketBuf&)",
                          0, 0);
}

// IDA_EA: 0x81BED4A
// IDA_NAME: _ZN19DisPatcher_BuySkill4readER9PacketBufR8MSG_BASE
// DEMANGLED: DisPatcher_BuySkill::read(PacketBuf &,MSG_BASE &)
int DisPatcher_BuySkill::read(PacketBuf& packet, MSG_BASE& base) {
    MSG_BUY_SKILL& message = static_cast<MSG_BUY_SKILL&>(base);
    if (packet.get_byte(message.skill_tree_index) != 1)
        return LineFunc(891, "virtual int DisPatcher_BuySkill::read(PacketBuf&, MSG_BASE&)", 0, 0);
    if (packet.get_byte(message.request_count) != 1)
        return LineFunc(894, "virtual int DisPatcher_BuySkill::read(PacketBuf&, MSG_BASE&)", 0, 0);
    if (!message.request_count)
        return LineFunc(897, "virtual int DisPatcher_BuySkill::read(PacketBuf&, MSG_BASE&)", 0, 0);
    if (message.request_count > 70u)
        return LineFunc(899, "virtual int DisPatcher_BuySkill::read(PacketBuf&, MSG_BASE&)", 0, 0);
    for (unsigned int index = 0; index < message.request_count; ++index) {
        MSG_BUY_SKILL::SkillRequest& request = message.requests[index];
        if (packet.get_byte(request.skill_index) != 1)
            return LineFunc(904, "virtual int DisPatcher_BuySkill::read(PacketBuf&, MSG_BASE&)", 0, 0);
        if (packet.get_byte(request.skill_kind) != 1)
            return LineFunc(906, "virtual int DisPatcher_BuySkill::read(PacketBuf&, MSG_BASE&)", 0, 0);
        if (request.skill_kind >= 2u)
            return LineFunc(909, "virtual int DisPatcher_BuySkill::read(PacketBuf&, MSG_BASE&)", 0, 0);
        if (packet.get_byte(request.skill_level) != 1)
            return LineFunc(911, "virtual int DisPatcher_BuySkill::read(PacketBuf&, MSG_BASE&)", 0, 0);
        if (!request.skill_level) request.skill_level = 1;
    }
    // All three target CMD29 producers append one context byte after the
    // counted triples (0x00 on the single-skill paths; caller supplied on the
    // batch path).  The old message ABI has no storage for it and no retained
    // business branch consumes it, but the byte is mandatory for exact-tail
    // acceptance and must not be mistaken for a second request.
    char request_context = 0;
    if (packet.get_byte(request_context) != 1)
        return LineFunc(913,
                        "virtual int DisPatcher_BuySkill::read(PacketBuf&, MSG_BASE&)",
                        0,
                        0);
    return packet.is_business_read_complete(4)
               ? 0
               : LineFunc(914,
                          "virtual int DisPatcher_BuySkill::read(PacketBuf&, MSG_BASE&)",
                          0,
                          0);
}

// IDA_EA: 0x81BF8BE
// IDA_NAME: _ZN19DisPatcher_BuySkill11check_errorEP5CUserR8MSG_BASE
// DEMANGLED: DisPatcher_BuySkill::check_error(CUser *,MSG_BASE &)
int DisPatcher_BuySkill::check_error(CUser* user,
                                     const MSG_BUY_SKILL& message) const {
    if (!user) return -1;
    for (unsigned int index = 0; index < message.request_count; ++index) {
        if (IsGuildSkill(message.requests[index].skill_index) &&
            ARAD::Singleton<ServiceRestrictManager>::Get()->isRestricted(
                user, RestrictCategory::AuthMobile, 30) != 0) {
            return 209;
        }
    }
    return 0;
}

// IDA_EA: 0x81BF952
// IDA_NAME: _ZN19DisPatcher_BuySkill24master_new_skill_processEP5CUsercR12buySkillInfo
// DEMANGLED: DisPatcher_BuySkill::master_new_skill_process(CUser *,char,buySkillInfo &)
// buySkillInfo's first two bytes are the requested
// skill/index level; its dwords at +4/+8 retain result slot and result level.
int DisPatcher_BuySkill::master_new_skill_process(CUser* user,
                                                   unsigned char skill_tree,
                                                   buySkillInfo& info) const {
    const unsigned char requested_skill = info.job;
    const unsigned char requested_level = info.tree;
    if (!IsGuildSkill(requested_skill)) {
        if (!SkillTreeMatches(user, skill_tree)) {
            const int current_tree = user->GetCurCharacSkillTreeIndex();
            LogBuySkillDecision(user, requested_skill, requested_level,
                                skill_tree, current_tree,
                                "skill_tree_mismatch");
            return current_tree;
        }
        info.skill_id = user->getCurCharacSkillW()->master_new_skill(
            requested_skill, user->get_charac_level(), user->get_charac_job(),
            user->getCurCharFirstGrowType(), user->getCurCharSecondGrowType(),
            requested_level);
        if (info.skill_id >= 0)
            info.skill_level = user->getCurCharacSkillR()->get_skill_level(
                info.skill_id);
    } else if (user->IsGuildMaster() || user->IsSubGuildMaster()) {
        STGuildDBInfoOnly* const guild = user->GetGuildDBInfo();
        if (!guild) {
            info.skill_id = -1;
            return info.skill_id;
        }
        int gold = 0;
        int level = 0;
        short gsp = 0;
        info.skill_id = user->getCurCharacSkillR()->master_new_guild_skill(
            requested_skill, user->get_charac_job(),
            user->getCurCharFirstGrowType(), user->getCurCharSecondGrowType(),
            *guild, user->getCurCharacMoney(), gold, level, gsp, guild->raw_42);
        info.skill_level = level;
        if (info.skill_id >= 0 && GlobalData::s_guild_proxy_mgr) {
            CGuildServerProxy* const proxy =
                GlobalData::s_guild_proxy_mgr->GetServerProxy(
                    static_cast<ENUM_SERVER_GROUP>(user->GetServerGroup()));
            if (proxy) {
                proxy->SendBuyGuildSkill(
                    static_cast<unsigned int>(user->get_charac_no(-1)),
                    static_cast<unsigned int>(user->get_charac_guildkey()),
                    requested_skill, level, gsp, static_cast<unsigned int>(gold));
            }
        }
    }
    LogBuySkillDecision(user, requested_skill, requested_level, skill_tree,
                        info.skill_id, BuySkillResultReason(info.skill_id));
    if (info.skill_id >= 0)
        return HistoryLog::WriteLearnSkill(
            user->history_stream(), requested_skill,
            user->getCurCharacSkillR()->get_skill_level(info.skill_id));
    return info.skill_id;
}

// IDA_EA: 0x81BFC5C
// IDA_NAME: _ZN19DisPatcher_BuySkill20refund_skill_processEP5CUsercR12buySkillInfo
// DEMANGLED: DisPatcher_BuySkill::refund_skill_process(CUser *,char,buySkillInfo &)
int DisPatcher_BuySkill::refund_skill_process(CUser* user,
                                               unsigned char skill_tree,
                                               buySkillInfo& info) const {
    int reason = 0;
    info.skill_id = user->getCurCharacSkillW()->refund_skill(
        info.job, user->get_charac_level(), user->get_charac_job(),
        user->getCurCharFirstGrowType(), user->getCurCharSecondGrowType(),
        info.tree, reason);
    if (info.skill_id >= 0)
        info.skill_level = user->getCurCharacSkillR()->get_skill_level(info.skill_id);
    (void)skill_tree;
    return info.skill_id;
}

// IDA_EA: 0x81BFDF0
// IDA_NAME: _ZN19DisPatcher_BuySkill29try_master_new_skills_processEP5CUsercR12buySkillInfo
// DEMANGLED: DisPatcher_BuySkill::try_master_new_skills_process(CUser *,char,buySkillInfo &)
int DisPatcher_BuySkill::try_master_new_skills_process(
    CUser* user, unsigned char skill_tree, buySkillInfo& info) const {
    if (IsGuildSkill(info.job) || !SkillTreeMatches(user, skill_tree))
        return user->GetCurCharacSkillTreeIndex();
    info.skill_id = user->getCurCharacSkillW()->try_master_new_skills(
        info.job, user->get_charac_level(), user->get_charac_job(),
        user->getCurCharFirstGrowType(), user->getCurCharSecondGrowType(),
        info.tree);
    return info.skill_id;
}

// IDA_EA: 0x81BFD3C
// IDA_NAME: _ZN19DisPatcher_BuySkill25try_refund_skills_processEP5CUsercR12buySkillInfo
// DEMANGLED: DisPatcher_BuySkill::try_refund_skills_process(CUser *,char,buySkillInfo &)
int DisPatcher_BuySkill::try_refund_skills_process(
    CUser* user, unsigned char skill_tree, buySkillInfo& info) const {
    int reason = 0;
    info.skill_id = user->getCurCharacSkillW()->try_refund_skill(
        info.job, user->get_charac_level(), user->get_charac_job(),
        user->getCurCharFirstGrowType(), user->getCurCharSecondGrowType(),
        info.tree, reason);
    (void)skill_tree;
    return info.skill_id;
}

// IDA_EA: 0x81BEFE8
// IDA_NAME: _ZN19DisPatcher_BuySkill7processEP5CUserR8MSG_BASER9ParamBase
// DEMANGLED: DisPatcher_BuySkill::process(CUser *,MSG_BASE &,ParamBase &)
int DisPatcher_BuySkill::process(CUser* user, MSG_BASE& base, ParamBase& raw) {
    MSG_BUY_SKILL& message = static_cast<MSG_BUY_SKILL&>(base);
    stOnBuySkillParam& param = static_cast<stOnBuySkillParam&>(raw);
    param.field_04 = 0u;
    const int error = check_error(user, message);
    if (error > 0) {
        SendBuySkillFailure(user, static_cast<unsigned char>(error));
        param.field_04 = 1u;
        return -1;
    }
    if (error < 0)
        return LineFunc(1007,
                        "virtual int DisPatcher_BuySkill::process(CUser*, MSG_BASE&, ParamBase&)",
                        error,
                        user ? static_cast<unsigned int>(user->get_acc_id())
                             : 0u);

    buySkillInfo* const infos = BuyInfos(param);
    param.field_355 = message.request_count;
    SkillSlot* const live_skills = user->getCurCharacSkillW();
    SkillSlot owner_snapshot(*live_skills);
    SkillSlot projection(owner_snapshot);
    projection.set_parent(user);
    const ENUM_SKILL_TREE_KIND normal_tree =
        NormalSkillTree(message.skill_tree_index);
    if (projection.backupSkill(normal_tree) != 1) {
        SendBuySkillFailure(user, 1u);
        param.field_04 = 1u;
        return 0;
    }

    PlannedSkillPurchase plan[70] = {};
    int plan_result = 0;
    for (unsigned int index = 0; index < message.request_count; ++index) {
        const MSG_BUY_SKILL::SkillRequest& request = message.requests[index];
        infos[index].job = message.requests[index].skill_index;
        infos[index].tree = message.requests[index].skill_level;
        PlannedSkillPurchase& effect = plan[index];
        effect.guild_skill = IsGuildSkill(request.skill_index);
        effect.refund = request.skill_kind != 0u;

        if (effect.guild_skill && !effect.refund) {
            if (!user->IsGuildMaster() && !user->IsSubGuildMaster()) {
                plan_result = -3;
            } else {
                STGuildDBInfoOnly* const guild = user->GetGuildDBInfo();
                if (!guild) {
                    plan_result = -1;
                } else {
                    plan_result = projection.master_new_guild_skill(
                        request.skill_index,
                        user->get_charac_job(),
                        user->getCurCharFirstGrowType(),
                        user->getCurCharSecondGrowType(),
                        *guild,
                        user->getCurCharacMoney(),
                        effect.guild_gold,
                        effect.guild_level,
                        effect.guild_skill_points,
                        guild->raw_42);
                }
                infos[index].skill_level = effect.guild_level;
            }
            infos[index].skill_id = plan_result;
        } else {
            if (effect.guild_skill ||
                !SkillTreeMatches(user, message.skill_tree_index)) {
                plan_result = -3;
            } else {
                CSkill* const skill = G_CDataManager()->find_skill(
                    user->get_charac_job(), request.skill_index);
                const bool special = skill && skill->IsSpecialSkill();
                int* const points = special
                    ? projection.get_temp_remain_sfp()
                    : projection.get_temp_remain_sp();
                effect.points_before = points ? *points : -1;
                if (effect.refund) {
                    int reason = 0;
                    plan_result = projection.try_refund_skill(
                        request.skill_index,
                        user->get_charac_level(),
                        user->get_charac_job(),
                        user->getCurCharFirstGrowType(),
                        user->getCurCharSecondGrowType(),
                        request.skill_level,
                        reason);
                } else {
                    plan_result = projection.try_master_new_skills(
                        request.skill_index,
                        user->get_charac_level(),
                        user->get_charac_job(),
                        user->getCurCharFirstGrowType(),
                        user->getCurCharSecondGrowType(),
                        request.skill_level);
                }
                effect.points_after = points ? *points : -1;
                effect.result_slot = plan_result;
                if (plan_result >= 0) {
                    effect.resulting_level =
                        projection.get_temp_skill_slot()[plan_result]
                            .skill_level;
                    infos[index].skill_level = effect.resulting_level;
                }
            }
            infos[index].skill_id = plan_result;
        }
        param.field_354 = infos[index].job;
        param.field_350 = infos[index].skill_id;
        if (plan_result < 0) {
            SendBuySkillFailure(user, ErrorCodeForBuySkillResult(plan_result));
            param.field_04 = 1u;
            return 0;
        }
    }

    const int remaining_sp = *projection.get_temp_remain_sp();
    const int remaining_sfp = *projection.get_temp_remain_sfp();
    if (remaining_sp < 0 || remaining_sp > 0xffff ||
        remaining_sfp < 0 || remaining_sfp > 0xffff) {
        SendBuySkillFailure(user, 1u);
        param.field_04 = 1u;
        return 0;
    }

    skill_command_response::BuySkillResult results[70] = {};
    uint8_t command_keys[70][4] = {};
    bool valid_projection = true;
    for (size_t index = 0u; index < message.request_count; ++index) {
        skill_command_response::BuySkillResult& result = results[index];
        result.result_slot = plan[index].guild_skill
            ? 0xffu
            : static_cast<uint8_t>(plan[index].result_slot);
        result.skill_id = message.requests[index].skill_index;
        result.skill_level = static_cast<uint8_t>(
            plan[index].guild_skill ? plan[index].guild_level
                                    : plan[index].resulting_level);
        STSkillCommandData command = {};
        result.has_command = user->findSkillCommandData(
            message.requests[index].skill_index, command, true);
        result.command_key_count = result.has_command
            ? static_cast<uint8_t>(command.byte_02)
            : 0u;
        if (result.command_key_count > sizeof(command.command_storage)) {
            valid_projection = false;
            break;
        }
        for (size_t key = 0u; key < result.command_key_count; ++key) {
            command_keys[index][key] = command.command_storage[key];
        }
        result.command_keys = command_keys[index];
    }

    PacketGuard response;
    if (!valid_projection ||
        !skill_command_response::BuildBuySkillSuccess(
            *response.get(),
            message.skill_tree_index,
            static_cast<uint16_t>(remaining_sp),
            static_cast<uint16_t>(remaining_sfp),
            results,
            message.request_count)) {
        SendBuySkillFailure(user, 1u);
        param.field_04 = 1u;
        return 0;
    }

    // No codec or projection operation remains beyond this point.  Publish
    // the preflighted tree once; restore the complete owner on any commit
    // anomaly before exposing a response or a remote guild operation.
    projection.set_parent(user);
    *live_skills = projection;
    if (!live_skills->commit_planned_skill_tree(normal_tree)) {
        *live_skills = owner_snapshot;
        SendBuySkillFailure(user, 1u);
        param.field_04 = 1u;
        return 0;
    }
    user->Send(response);
    param.field_04 = 1u;

    for (unsigned int index = 0; index < message.request_count; ++index) {
        const MSG_BUY_SKILL::SkillRequest& request = message.requests[index];
        PlannedSkillPurchase& effect = plan[index];
        if (effect.guild_skill) {
            if (GlobalData::s_guild_proxy_mgr) {
                CGuildServerProxy* const proxy =
                    GlobalData::s_guild_proxy_mgr->GetServerProxy(
                        static_cast<ENUM_SERVER_GROUP>(user->GetServerGroup()));
                if (proxy) {
                    proxy->SendBuyGuildSkill(
                        static_cast<unsigned int>(user->get_charac_no(-1)),
                        static_cast<unsigned int>(user->get_charac_guildkey()),
                        request.skill_index,
                        effect.guild_level,
                        effect.guild_skill_points,
                        static_cast<unsigned int>(effect.guild_gold));
                }
            }
            CSkill* const skill = G_CDataManager()->find_skill(
                user->get_charac_job(), request.skill_index);
            CUser_history_log(user)->SkillAdd(
                user->get_charac_job(), user->GetCurCharacSkillTreeIndex(),
                request.skill_index, effect.guild_level,
                static_cast<eSkillAddReason>(0));
            if (skill) {
                user->makeGuildSkillMessage(skill->getSkillName(),
                                            effect.guild_level);
            }
        } else {
            CSkill* const skill = G_CDataManager()->find_skill(
                user->get_charac_job(), request.skill_index);
            const bool special = skill && skill->IsSpecialSkill();
            const int point_delta = effect.refund
                ? effect.points_after - effect.points_before
                : effect.points_before - effect.points_after;
            if (effect.refund) {
                CUser_history_log(user)->SkillDel(
                    user->get_charac_job(),
                    user->GetCurCharacSkillTreeIndex(),
                    request.skill_index,
                    request.skill_level,
                    static_cast<eSkillDelReason>(1));
                if (special) {
                    CUser_history_log(user)->SFPAdd(
                        static_cast<int>(SpecialSkillTree(
                            message.skill_tree_index)),
                        effect.points_after,
                        point_delta,
                        static_cast<eSPAddReason>(2));
                } else {
                    CUser_history_log(user)->SPAdd(
                        static_cast<int>(normal_tree),
                        effect.points_after,
                        point_delta,
                        static_cast<eSPAddReason>(2));
                }
            } else {
                CUser_history_log(user)->SkillAdd(
                    user->get_charac_job(),
                    user->GetCurCharacSkillTreeIndex(),
                    request.skill_index,
                    effect.resulting_level,
                    static_cast<eSkillAddReason>(0));
                if (special) {
                    CUser_history_log(user)->SFPSub(
                        static_cast<int>(SpecialSkillTree(
                            message.skill_tree_index)),
                        effect.points_after,
                        point_delta,
                        static_cast<eSPSubReason>(0));
                } else {
                    CUser_history_log(user)->SPSub(
                        static_cast<int>(normal_tree),
                        effect.points_after,
                        point_delta,
                        static_cast<eSPSubReason>(0));
                }
            }
        }
        HistoryLog::WriteLearnSkill(user->history_stream(),
                                    request.skill_index,
                                    effect.guild_skill
                                        ? effect.guild_level
                                        : effect.resulting_level);
        LogBuySkillDecision(user,
                            request.skill_index,
                            request.skill_level,
                            message.skill_tree_index,
                            effect.result_slot,
                            "committed");
    }
    return error;
}

// IDA_EA: 0x81BF468
// IDA_NAME: _ZN19DisPatcher_BuySkill4sendEP5CUserR9ParamBase
// DEMANGLED: DisPatcher_BuySkill::send(CUser *,ParamBase &)
void DisPatcher_BuySkill::send(CUser* user, ParamBase& raw) {
    stOnBuySkillParam& param = static_cast<stOnBuySkillParam&>(raw);
    if (param.field_04 != 0u) {
        return;
    }
    buySkillInfo* const infos = BuyInfos(param);
    PacketGuard response;
    if (param.field_350 < 0) {
        if (skill_command_response::BuildSkillCommandFailure(
                *response.get(),
                ENUM_CMDPACKET_BUY_SKILL,
                ErrorCodeForBuySkillResult(param.field_350))) {
            user->Send(response);
        }
        return;
    }

    const size_t result_count = static_cast<unsigned char>(param.field_355);
    if (result_count > 70u) {
        SendBuySkillFailure(user, 1u);
        return;
    }

    const int tree = user->GetCurCharacSkillTreeIndex();
    SkillSlot* const skills = user->getCurCharacSkillR();
    const int remaining_sp = skills->get_remain_sp_at_index(
        static_cast<ENUM_SKILL_TREE_KIND>(tree));
    const int remaining_sfp = skills->get_remain_sfp_at_index(
        tree == -1 || tree == 0 ? ENUM_SKILL_TREE_SFP_0
                                : ENUM_SKILL_TREE_SFP_1);
    if (remaining_sp < 0 || remaining_sp > 0xffff ||
        remaining_sfp < 0 || remaining_sfp > 0xffff) {
        SendBuySkillFailure(user, 1u);
        return;
    }

    skill_command_response::BuySkillResult results[70] = {};
    uint8_t command_keys[70][4] = {};
    bool valid_projection = true;
    for (size_t index = 0u; index < result_count; ++index) {
        skill_command_response::BuySkillResult& result = results[index];
        result.result_slot = static_cast<uint8_t>(
            IsGuildSkill(infos[index].job) ? 0xff : infos[index].skill_id);
        result.skill_id = static_cast<uint8_t>(infos[index].job);
        result.skill_level = static_cast<uint8_t>(infos[index].skill_level);

        STSkillCommandData command = {};
        result.has_command =
            user->findSkillCommandData(infos[index].job, command, true);
        result.command_key_count =
            result.has_command ? static_cast<uint8_t>(command.byte_02) : 0u;
        if (result.command_key_count >
            sizeof(command.command_storage) /
                sizeof(command.command_storage[0])) {
            valid_projection = false;
            break;
        }
        for (size_t command_index = 0u;
             command_index < result.command_key_count;
             ++command_index) {
            command_keys[index][command_index] = static_cast<uint8_t>(
                command.command_storage[command_index]);
        }
        result.command_keys = command_keys[index];
    }

    if (valid_projection &&
        skill_command_response::BuildBuySkillSuccess(
            *response.get(),
            static_cast<uint8_t>(tree),
            static_cast<uint16_t>(remaining_sp),
            static_cast<uint16_t>(remaining_sfp),
            results,
            result_count)) {
        user->Send(response);
        return;
    }
    SendBuySkillFailure(user, 1u);
}

// This state-3 specialization owns its base vtable slots in the original
// CMD29 translation unit.  Keep the generic implementation here so the
// generated ABI symbols are emitted once, alongside the derived dispatcher.
#include "infra/network/dispatcher/packet_dispatcher_msg_template.tpp"
template class IPacketDispatcher<MSG_BUY_SKILL,
                                 stOnBuySkillParam,
                                 static_cast<ch_state>(3)>;
