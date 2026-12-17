#include "old_game/progression/career/expert_job_giveup_runtime.h"

#include "common/config.h"
#include "common/manager/data_manager.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/log/format/log_manager.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/network/transport/epoll_handler.h"
#include "infra/security/policy/checksum.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_data/db/quest/expert_job_giveup_outbox.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/player/core/character_dispatchers.h"
#include "old_game/player/core/character_messages.h"
#include "old_game/player/core/cuser.h"
#include "old_game/progression/career/character_expert_job.h"
#include "old_game/progression/quest/quest_runtime.h"
#include "old_game/progression/quest/quest_skill_expert_job.h"
#include "old_game/progression/quest/quest_state_runtime.h"
#include "old_game/progression/skill/skill_command_combo_protocol.h"
#include "old_game/progression/skill/skill_runtime.h"
#include "old_game/world/region/game_world.h"
#include "infra/network/packet/packet_buf.h"

#include <atomic>
#include <chrono>
#include <cstring>
#include <ctime>
#include <map>
#include <new>

namespace expert_job_giveup {

class CUserFailStopAccess {
public:
    static int GetSocket(CUser* user) {
        return user ? user->network_.get_socket() : -1;
    }
};

namespace {

static_assert(sizeof(WongWork::STClearedQuest) == 1u,
              "quest-clear element ABI changed");
static_assert(sizeof(((WongWork::CQuestClear*)0)->clear_quest) ==
                  expert_job_giveup_db::kQuestClearBytes,
              "quest-clear array ABI changed");

enum PendingKind {
    kPendingGiveup = 1,
    kPendingSelectCharacterPreflight = 2,
};

const int kPendingAckTimeoutSeconds = 30;

struct GiveupPlan {
    GiveupPlan()
        : desired_skill_slot(0), item_list_packet(0), skill_info_packet(0),
          combo_skill_packet(0),
          quest_info_packet(0), basic_info_packet(0), response_packet(0),
          expert_job_info_packet(0), giveup_cost(0),
          expected_giveup_count(0u), desired_giveup_count(0u),
          expected_combo_skill_set(0) {
        std::memset(expected_clear_quest, 0, sizeof(expected_clear_quest));
        std::memset(desired_clear_quest, 0, sizeof(desired_clear_quest));
        std::memset(&expected_skill, 0, sizeof(expected_skill));
        std::memset(&desired_skill, 0, sizeof(desired_skill));
        std::memset(&expected_combo_skill, 0,
                    sizeof(expected_combo_skill));
        std::memset(&request, 0, sizeof(request));
    }

    ~GiveupPlan() {
        delete desired_skill_slot;
        delete item_list_packet;
        delete skill_info_packet;
        delete combo_skill_packet;
        delete quest_info_packet;
        delete basic_info_packet;
        delete response_packet;
        delete expert_job_info_packet;
    }

    uint8_t expected_clear_quest[expert_job_giveup_db::kQuestClearBytes];
    uint8_t desired_clear_quest[expert_job_giveup_db::kQuestClearBytes];
    expert_job_giveup_db::PersistedSkillProjection expected_skill;
    expert_job_giveup_db::PersistedSkillProjection desired_skill;
    SIG_COMBO_SKILL expected_combo_skill;
    expert_job_giveup_db::ApplyRequest request;
    SkillSlot* desired_skill_slot;
    PacketBuf* item_list_packet;
    PacketBuf* skill_info_packet;
    PacketBuf* combo_skill_packet;
    PacketBuf* quest_info_packet;
    PacketBuf* basic_info_packet;
    PacketBuf* response_packet;
    PacketBuf* expert_job_info_packet;
    int giveup_cost;
    uint16_t expected_giveup_count;
    uint16_t desired_giveup_count;
    int expected_combo_skill_set;
};

struct PendingOperation {
    PendingOperation()
        : kind(kPendingGiveup), owner(0), giveup_plan(0),
          disconnect_stream(0),
          created_at(std::chrono::steady_clock::now()),
          failure_requested(false),
          terminal_failure(false) {
        std::memset(&request_header, 0, sizeof(request_header));
    }

    ~PendingOperation() {
        if (disconnect_stream) {
            CStreamGuard disconnect_guard(disconnect_stream, true);
            disconnect_stream = 0;
        }
        delete giveup_plan;
    }

    PendingKind kind;
    CUser* owner;
    expert_job_giveup_db::RequestHeader request_header;
    MSG_CHARAC_SELECT select_message;
    GiveupPlan* giveup_plan;
    // Reserved before the durable request is admitted.  It gives every
    // pending operation an independent DISPATCH_Q fail-stop path even if all
    // stream pools are exhausted after the DB worker applies the outbox row.
    Stream* disconnect_stream;
    std::chrono::steady_clock::time_point created_at;
    bool failure_requested;
    bool terminal_failure;
};

typedef std::map<CUser*, PendingOperation*> PendingByUser;
PendingByUser g_pending_operations;
std::atomic<uint32_t> g_operation_sequence(1u);

uint32_t MakeProcessNonce() {
    const uint64_t ticks = static_cast<uint64_t>(
        std::chrono::high_resolution_clock::now().time_since_epoch().count());
    const uintptr_t address = reinterpret_cast<uintptr_t>(
        &g_operation_sequence);
    uint32_t nonce = static_cast<uint32_t>(ticks) ^
                     static_cast<uint32_t>(ticks >> 32u) ^
                     static_cast<uint32_t>(address) ^
                     static_cast<uint32_t>(address >> 16u);
    return nonce == 0u ? 0x7bd46193u : nonce;
}

const uint32_t g_process_nonce = MakeProcessNonce();

uint64_t AllocateOperationToken() {
    uint32_t sequence = g_operation_sequence.fetch_add(
        1u, std::memory_order_relaxed);
    if (sequence == 0u) {
        sequence = g_operation_sequence.fetch_add(
            1u, std::memory_order_relaxed);
    }
    const uint64_t epoch = static_cast<uint64_t>(std::time(0));
    return (epoch << 32u) |
           static_cast<uint64_t>(sequence * 0x9e3779b9u ^ g_process_nonce);
}

bool MakeSha256(const void* data, unsigned int bytes, uint8_t digest[32]) {
    if (!data || !bytes || !digest) return false;
    CNChecksumSha256 checksum;
    return checksum.MakeChecksumFromMemory(
               static_cast<const unsigned char*>(data),
               static_cast<int>(bytes), digest, 32) ==
           CHECKSUM_RESULT_OK;
}

void FillRequestHeader(CUser* user,
                       uint8_t operation,
                       uint16_t command_id,
                       uint32_t charac_no,
                       expert_job_giveup_db::RequestHeader& header) {
    std::memset(&header, 0, sizeof(header));
    header.magic = expert_job_giveup_db::kMessageMagic;
    header.version = expert_job_giveup_db::kMessageVersion;
    header.operation = operation;
    header.operation_token = AllocateOperationToken();
    header.server_group = user->GetServerGroup();
    header.owner_user_idx = user->GetUID();
    header.session_unique_id =
        static_cast<uint32_t>(user->get_unique_id());
    header.account_id = static_cast<uint32_t>(user->get_acc_id());
    header.charac_no = charac_no;
    header.command_id = command_id;
}

bool SameSessionIdentity(CUser* user,
                         const PendingOperation& pending) {
    return user && user == pending.owner &&
           user->GetUID() == pending.request_header.owner_user_idx &&
           static_cast<uint32_t>(user->get_unique_id()) ==
               pending.request_header.session_unique_id &&
           static_cast<uint32_t>(user->get_acc_id()) ==
               pending.request_header.account_id &&
           user->GetServerGroup() == pending.request_header.server_group;
}

Stream* AcquireReservedDisconnectStream() {
    SmallStreamPool* const small_pool = GlobalData::small_stream_pool();
    Stream* stream = small_pool
                         ? small_pool->Acquire(__FILE__, __LINE__)
                         : 0;
    if (!stream) {
        StreamPool* const default_pool = GlobalData::stream_pool();
        stream = default_pool
                     ? default_pool->Acquire(__FILE__, __LINE__)
                     : 0;
    }
    if (!stream) {
        BigStreamPool* const big_pool = GlobalData::big_stream_pool();
        stream = big_pool ? big_pool->Acquire(__FILE__, __LINE__) : 0;
    }
    return stream;
}

bool ReserveDisconnectSignal(PendingOperation& pending) {
    if (pending.disconnect_stream) return true;
    if (!pending.owner || pending.request_header.owner_user_idx < 0) {
        return false;
    }
    Stream* const stream = AcquireReservedDisconnectStream();
    if (!stream) return false;
    if (stream->length() != 0) {
        CStreamGuard stale_stream_guard(stream, true);
        return false;
    }
    CStreamGuard disconnect_guard(stream, false);
    disconnect_guard << 1;
    disconnect_guard << pending.request_header.owner_user_idx;
    expert_job_giveup_db::FailStopRequest* const message =
        reinterpret_cast<expert_job_giveup_db::FailStopRequest*>(
            disconnect_guard.GetInBufferUntyped(static_cast<int>(
                sizeof(expert_job_giveup_db::FailStopRequest))));
    if (!message) {
        CStreamGuard failed_stream_guard(stream, true);
        return false;
    }
    message->marker = expert_job_giveup_db::kFailStopMarker;
    message->header = pending.request_header;
    pending.disconnect_stream = stream;
    return true;
}

bool RequestFailClosed(PendingOperation& pending) {
    pending.failure_requested = true;
    if (pending.terminal_failure) return true;
    if (!pending.owner || !pending.disconnect_stream) return false;

    // Keep the socket registered until DISPATCH_Q has accepted the disconnect.
    // The queue is unbounded for a valid stream; the pre-reserved stream makes
    // this path independent of the pool starvation that can lose a DB ACK.
    MsgQueueMgr* const queues = GlobalData::msgq_mgr();
    if (!queues) return false;
    pending.owner->lock();
    if (!SameSessionIdentity(pending.owner, pending)) {
        pending.owner->unlock();
        return false;
    }
    (void)pending.owner->lock4DataLoad();
    CStreamGuard disconnect_guard(pending.disconnect_stream, false);
    if (queues->put(MsgQueueMgr::DISPATCH_Q, disconnect_guard) != 1) {
        pending.owner->unlock();
        return false;
    }
    pending.disconnect_stream = 0;
    pending.terminal_failure = true;
    // Once the identity-bound continuation is owned by DISPATCH_Q, prevent
    // network or DB callbacks from enqueueing a second legacy disconnect or
    // publishing more live state before teardown.  The ordinary user lock
    // covers the complete ownership hand-off and epoll removal.
    if (!pending.owner->IsProgLogout()) {
        pending.owner->SetProgLogout();
    }
    const int socket = CUserFailStopAccess::GetSocket(pending.owner);
    EpollHandler* const epoll = G_EpollHandler();
    if (socket >= 0 && epoll) {
        (void)epoll->ResetEpoll(socket);
    }
    pending.owner->unlock();
    return true;
}

bool BuildSkillProjection(
    const SkillSlot& skill,
    CUser* user,
    expert_job_giveup_db::PersistedSkillProjection& projection) {
    std::memset(&projection, 0, sizeof(projection));
    int remain_sp_first = 0;
    int remain_sp_second = 0;
    int remain_sfp_first = 0;
    int remain_sfp_second = 0;
    if (!skill.get_remain_sp(&remain_sp_first, &remain_sp_second,
                             &remain_sfp_first, &remain_sfp_second)) {
        return false;
    }
    const _Mastered_skill* const first = skill.get_skillslot_buf(
        static_cast<ENUM_SKILL_TREE_KIND>(0));
    const _Mastered_skill* const second = skill.get_skillslot_buf(
        static_cast<ENUM_SKILL_TREE_KIND>(1));
    const void* const commands = user ? user->get_skill_command_buf() : 0;
    if (!first || !second || !commands || !G_CDataManager() ||
        !G_CDataManager()->get_pvp_skill_tree_parameter_script()) {
        return false;
    }
    projection.remain_sp_first = static_cast<uint32_t>(remain_sp_first);
    projection.remain_sp_second = static_cast<uint32_t>(remain_sp_second);
    projection.remain_sfp_first = static_cast<uint32_t>(remain_sfp_first);
    projection.remain_sfp_second = static_cast<uint32_t>(remain_sfp_second);
    std::memcpy(projection.first_tree, first,
                sizeof(projection.first_tree));
    std::memcpy(projection.second_tree, second,
                sizeof(projection.second_tree));
    std::memcpy(projection.skill_commands, commands,
                sizeof(projection.skill_commands));
    projection.script_version =
        G_CDataManager()->get_pvp_skill_tree_parameter_script()->version;
    return true;
}

void FillExpertJobPayload(CUser* user,
                          expert_job::CCharacExpertJob* expert_job,
                          SIG_EXPERT_JOB& payload) {
    std::memset(&payload, 0, sizeof(payload));
    payload.charac_no = static_cast<uint32_t>(user->getCurCharacNo());
    payload.expert_job_giveup_cnt = static_cast<uint16_t>(
        expert_job->get_giveup_count());
    payload.expert_job_info = expert_job->get_disjoint_machine_endurance();
    payload.expert_job_info_ex = expert_job->get_disjoint_machine_grade();
    expert_job->CopyRecipeFlags(payload.recipe);
}

bool AllocatePreparedPacket(PacketBuf*& destination) {
    if (destination) return false;
    destination = new (std::nothrow) PacketBuf;
    return destination && destination->clear() != 0;
}

bool IsPreparedPacket(const PacketBuf* packet) {
    return packet && packet->is_finallized() &&
           packet->getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

int AppendPreparedComboSkillTrees(PacketGuard& packet,
                                  const void* context) {
    const SkillSlot* const skill_slot =
        static_cast<const SkillSlot*>(context);
    return skill_slot ? skill_slot->getComboSkillSendInfo(packet) : 0;
}

bool BuildPreparedGiveupPackets(CUser* user,
                                UserQuest* quest,
                                CInventory* inventory,
                                expert_job::CCharacExpertJob* expert_job,
                                GiveupPlan& plan) {
    if (!user || !quest || !inventory || !expert_job ||
        !plan.desired_skill_slot) {
        return false;
    }

    InventoryMemory desired_inventory_memory;
    CInventory desired_inventory;
    if (!desired_inventory.SetInventoryMemory(&desired_inventory_memory) ||
        !desired_inventory.copy_transaction_state(*inventory)) {
        return false;
    }
    desired_inventory.detach_transaction_observers();
    desired_inventory.set_money(plan.request.desired_money);
    if (!AllocatePreparedPacket(plan.item_list_packet)) return false;
    {
        PacketGuard packet(plan.item_list_packet);
        if (!packet.get() || packet.put_header(
                ENUM_PACKETCLASS_NOTIPACKET,
                ENUM_NOTIPACKET_UPDATE_ITEM_LIST) != 1 ||
            packet.put_byte(0) != 1 || packet.put_short(1) != 1 ||
            desired_inventory.MakeItemPacket(
                static_cast<INVEN_TYPE>(1), 0, packet) != 1 ||
            packet.finalize(true) == 0 || !IsPreparedPacket(packet.get())) {
            return false;
        }
    }

    if (!AllocatePreparedPacket(plan.skill_info_packet) ||
        !user->BuildSkillInfoPacket(*plan.desired_skill_slot,
                                    *plan.skill_info_packet) ||
        !IsPreparedPacket(plan.skill_info_packet)) {
        return false;
    }

    if (user->get_charac_job() ==
        oldsrv::config::kCharacterJobDemonicSwordman) {
        if (!AllocatePreparedPacket(plan.combo_skill_packet)) return false;
        PacketGuard packet(plan.combo_skill_packet);
        if (!packet.get() ||
            !skill_command_combo_protocol::BuildComboSkillInfoNotification(
                packet,
                plan.expected_combo_skill_set != 0,
                &AppendPreparedComboSkillTrees,
                plan.desired_skill_slot) ||
            !IsPreparedPacket(packet.get())) {
            return false;
        }
    }

    if (!AllocatePreparedPacket(plan.quest_info_packet)) return false;
    {
        UserQuest desired_quest(*quest);
        desired_quest.clear_quest.setClearedQuest(
            reinterpret_cast<const WongWork::STClearedQuest*>(
                plan.desired_clear_quest));
        PacketGuard packet(plan.quest_info_packet);
        if (!packet.get() || !desired_quest.get_quest_info(
                reinterpret_cast<char*>(&packet)) ||
            !IsPreparedPacket(packet.get())) {
            return false;
        }
    }

    if (!AllocatePreparedPacket(plan.basic_info_packet)) return false;
    {
        PacketGuard packet(plan.basic_info_packet);
        if (!packet.get() || packet.put_header(0, 2) != 1 ||
            packet.put_byte(0) != 1 || packet.put_short(1) != 1 ||
            user->make_basic_info_projected_expert_job(
                packet, 0, plan.request.desired_expert_job_type,
                plan.request.desired_expert_job_exp) != 1 ||
            packet.finalize(true) == 0 || !IsPreparedPacket(packet.get())) {
            return false;
        }
    }

    if (!AllocatePreparedPacket(plan.response_packet)) return false;
    {
        PacketGuard packet(plan.response_packet);
        if (!packet.get() || packet.put_header(
                ENUM_PACKETCLASS_CMDPACKET,
                ENUM_CMDPACKET_GIVEUP_EXPERT_JOB) != 1 ||
            packet.put_byte(1) != 1 ||
            packet.put_int(static_cast<int>(plan.request.desired_money)) != 1 ||
            packet.put_byte(plan.desired_giveup_count) != 1 ||
            packet.put_byte(0) != 1 || packet.finalize(true) == 0 ||
            !IsPreparedPacket(packet.get())) {
            return false;
        }
    }

    if (!AllocatePreparedPacket(plan.expert_job_info_packet)) return false;
    const uint8_t empty_recipe_flags[30] = {0};
    return expert_job->BuildExpertJobInfoPacket(
               user, plan.request.desired_expert_job_type,
               plan.request.desired_expert_job_exp,
               plan.desired_giveup_count, empty_recipe_flags,
               *plan.expert_job_info_packet) &&
           IsPreparedPacket(plan.expert_job_info_packet);
}

bool BuildGiveupPlan(CUser* user,
                     PendingOperation& pending,
                     expert_job_giveup_db::ApplyRequest& request) {
    if (!user || !user->getCurCharacR() || user->get_state() != 3 ||
        user->GetUID() < 0 || user->get_unique_id() <= 0 ||
        user->get_acc_id() <= 0 || user->getCurCharacNo() <= 0 ||
        user->GetServerGroup() < 0 || user->GetServerGroup() >= 18 ||
        HasPendingUser(user)) {
        return false;
    }
    const int expert_job_type = user->GetCurCharacExpertJobType();
    STExpertJobScript* const script = G_CDataManager()
        ? G_CDataManager()->GetExpertJobScript(expert_job_type) : 0;
    expert_job::CCharacExpertJob* const expert_job =
        static_cast<expert_job::CCharacExpertJob*>(
            user->GetCharacExpandData(static_cast<ENUM_CHARAC_EXPAND_TYPE>(0)));
    UserQuest* const quest = user->getCurCharacQuestR();
    SkillSlot* const skill = user->getCurCharacSkillR();
    CInventory* const inventory = user->getCurCharacInvenR();
    if (!expert_job_type || !script || !expert_job || !quest || !skill ||
        !inventory) {
        return false;
    }
    const unsigned int current_giveup_count =
        static_cast<unsigned int>(
            static_cast<uint16_t>(expert_job->get_giveup_count()));
    if (current_giveup_count >
            expert_job_giveup_db::kMaximumPersistedGiveupCount ||
        script->dword_vector_1E8.size() <= current_giveup_count ||
        script->dword_vector_1DC.size() >
            expert_job_giveup_db::kMaximumQuestMutations) {
        return false;
    }
    const int giveup_cost = script->dword_vector_1E8.at(
        current_giveup_count);
    if (giveup_cost < 0 || user->getCurCharacMoney() < giveup_cost) {
        return false;
    }

    GiveupPlan* const plan = new (std::nothrow) GiveupPlan;
    if (!plan) return false;
    pending.giveup_plan = plan;
    plan->giveup_cost = giveup_cost;
    plan->expected_giveup_count =
        static_cast<uint16_t>(current_giveup_count);
    unsigned int desired_giveup_count = current_giveup_count + 1u;
    if (desired_giveup_count >= script->dword_vector_1E8.size()) {
        desired_giveup_count = static_cast<unsigned int>(
            script->dword_vector_1E8.size() - 1u);
    }
    if (desired_giveup_count >
        expert_job_giveup_db::kMaximumPersistedGiveupCount) {
        return false;
    }
    plan->desired_giveup_count =
        static_cast<uint16_t>(desired_giveup_count);

    const WongWork::STClearedQuest* const clear_quest =
        quest->clear_quest.getClearedQuest();
    if (!clear_quest) return false;
    std::memcpy(plan->expected_clear_quest, clear_quest,
                sizeof(plan->expected_clear_quest));
    std::memcpy(plan->desired_clear_quest, clear_quest,
                sizeof(plan->desired_clear_quest));

    std::memset(&request, 0, sizeof(request));
    FillRequestHeader(
        user, expert_job_giveup_db::kOperationApply, 239u,
        static_cast<uint32_t>(user->getCurCharacNo()), request.header);
    // [clear quests] is a reset list, not a set of entry prerequisites.
    // CN12 lists the mutually exclusive career quests in every profession.
    // Reset only completed entries; never require the other careers' quests.
    request.quest_mutation_count = 0;
    for (unsigned int index = 0u;
         index < script->dword_vector_1DC.size(); ++index) {
        const int quest_index = script->dword_vector_1DC[index];
        if (quest_index <= 0 ||
            quest_index >= expert_job_giveup_db::kQuestClearBytes) {
            return false;
        }
        for (unsigned int prior = 0u; prior < index; ++prior) {
            if (script->dword_vector_1DC[prior] == quest_index) {
                return false;
            }
        }
        if (plan->expected_clear_quest[quest_index] != 1u) continue;
        request.quest_indexes[request.quest_mutation_count++] =
            static_cast<uint16_t>(quest_index);
        plan->desired_clear_quest[quest_index] = 0u;
    }

    if (!BuildSkillProjection(*skill, user, plan->expected_skill)) {
        return false;
    }
    std::memset(&plan->expected_combo_skill, 0,
                sizeof(plan->expected_combo_skill));
    if (skill->getComboSkillSaveData(&plan->expected_combo_skill) != user ||
        plan->expected_combo_skill.charac_no !=
            static_cast<uint32_t>(user->getCurCharacNo()) ||
        plan->expected_combo_skill.charac_job !=
            static_cast<uint32_t>(user->get_charac_job()) ||
        plan->expected_combo_skill.first_tree_count > 6u ||
        plan->expected_combo_skill.second_tree_count > 6u) {
        return false;
    }
    plan->expected_combo_skill_set = user->isComboSkillSet();
    try {
        plan->desired_skill_slot = new SkillSlot(*skill);
        if (!plan->desired_skill_slot) return false;
        for (std::vector<std::pair<int, int> >::const_iterator it =
                 script->unknown_exp_pairs.begin();
             it != script->unknown_exp_pairs.end(); ++it) {
            if (plan->desired_skill_slot->delete_skill(
                    user->get_charac_job(), it->first,
                    static_cast<ENUM_SKILL_TREE_KIND>(0)) < 0 ||
                plan->desired_skill_slot->delete_skill(
                    user->get_charac_job(), it->first,
                    static_cast<ENUM_SKILL_TREE_KIND>(1)) < 0) {
                return false;
            }
        }
        if (!BuildSkillProjection(*plan->desired_skill_slot, user,
                                  plan->desired_skill)) {
            return false;
        }
        SIG_COMBO_SKILL desired_combo_skill;
        std::memset(&desired_combo_skill, 0, sizeof(desired_combo_skill));
        if (plan->desired_skill_slot->getComboSkillSaveData(
                &desired_combo_skill) != user ||
            std::memcmp(&desired_combo_skill, &plan->expected_combo_skill,
                        sizeof(desired_combo_skill)) != 0) {
            // Expert-skill removal must not mutate either persisted combo tree.
            // Reject before the durable intent is queued if that invariant ever
            // changes in SkillSlot.
            return false;
        }
    } catch (...) {
        return false;
    }

    for (unsigned int tree = 0u; tree != 2u; ++tree) {
        const uint8_t* const expected_tree = tree == 0u
            ? plan->expected_skill.first_tree
            : plan->expected_skill.second_tree;
        const uint8_t* const desired_tree = tree == 0u
            ? plan->desired_skill.first_tree
            : plan->desired_skill.second_tree;
        for (unsigned int slot = 0u; slot != 204u; ++slot) {
            const uint8_t* const expected = expected_tree + slot * 2u;
            const uint8_t* const desired = desired_tree + slot * 2u;
            if (expected[0] == desired[0] && expected[1] == desired[1]) {
                continue;
            }
            if (request.skill_mutation_count >=
                expert_job_giveup_db::kMaximumSkillMutations) {
                return false;
            }
            expert_job_giveup_db::SkillMutation& mutation =
                request.skill_mutations[request.skill_mutation_count++];
            mutation.tree_index = static_cast<uint16_t>(tree);
            mutation.slot_index = static_cast<uint16_t>(slot);
            mutation.expected_skill_index = expected[0];
            mutation.expected_skill_level =
                static_cast<int8_t>(expected[1]);
            mutation.desired_skill_index = desired[0];
            mutation.desired_skill_level =
                static_cast<int8_t>(desired[1]);
        }
    }

    request.expected_money =
        static_cast<uint32_t>(user->getCurCharacMoney());
    request.desired_money = request.expected_money -
        static_cast<uint32_t>(giveup_cost);
    request.expected_expert_job_type = expert_job_type;
    request.desired_expert_job_type = 0;
    request.expected_expert_job_exp = user->GetCurCharacExpertJobExp();
    request.desired_expert_job_exp = -1;
    request.expected_remain_sp_first =
        plan->expected_skill.remain_sp_first;
    request.desired_remain_sp_first =
        plan->desired_skill.remain_sp_first;
    request.expected_remain_sp_second =
        plan->expected_skill.remain_sp_second;
    request.desired_remain_sp_second =
        plan->desired_skill.remain_sp_second;
    request.expected_remain_sfp_first =
        plan->expected_skill.remain_sfp_first;
    request.desired_remain_sfp_first =
        plan->desired_skill.remain_sfp_first;
    request.expected_remain_sfp_second =
        plan->expected_skill.remain_sfp_second;
    request.desired_remain_sfp_second =
        plan->desired_skill.remain_sfp_second;
    FillExpertJobPayload(user, expert_job, request.expected_expert_job);
    std::memset(&request.desired_expert_job, 0,
                sizeof(request.desired_expert_job));
    request.desired_expert_job.charac_no = request.header.charac_no;
    request.desired_expert_job.expert_job_giveup_cnt =
        plan->desired_giveup_count;
    if (!MakeSha256(plan->expected_clear_quest,
                    sizeof(plan->expected_clear_quest),
                    request.expected_quest_sha256) ||
        !MakeSha256(plan->desired_clear_quest,
                    sizeof(plan->desired_clear_quest),
                    request.desired_quest_sha256) ||
        !MakeSha256(&plan->expected_skill,
                    sizeof(plan->expected_skill),
                    request.expected_skill_sha256) ||
        !MakeSha256(&plan->desired_skill,
                    sizeof(plan->desired_skill),
                    request.desired_skill_sha256)) {
        return false;
    }
    plan->request = request;
    return BuildPreparedGiveupPackets(user, quest, inventory, expert_job,
                                      *plan);
}

bool SameExpertJobState(CUser* user,
                        const SIG_EXPERT_JOB& expected) {
    expert_job::CCharacExpertJob* const expert_job =
        static_cast<expert_job::CCharacExpertJob*>(
            user->GetCharacExpandData(static_cast<ENUM_CHARAC_EXPAND_TYPE>(0)));
    if (!expert_job) return false;
    SIG_EXPERT_JOB actual;
    FillExpertJobPayload(user, expert_job, actual);
    return std::memcmp(&actual, &expected, sizeof(actual)) == 0;
}

bool SameSkillProjection(CUser* user,
                         const expert_job_giveup_db::
                             PersistedSkillProjection& expected) {
    SkillSlot* const skill = user ? user->getCurCharacSkillR() : 0;
    expert_job_giveup_db::PersistedSkillProjection actual;
    return skill && BuildSkillProjection(*skill, user, actual) &&
           std::memcmp(&actual, &expected, sizeof(actual)) == 0;
}

bool SameComboSkillState(CUser* user, const GiveupPlan& plan) {
    SkillSlot* const skill = user ? user->getCurCharacSkillR() : 0;
    SIG_COMBO_SKILL actual;
    std::memset(&actual, 0, sizeof(actual));
    return skill && skill->getComboSkillSaveData(&actual) == user &&
           std::memcmp(&actual, &plan.expected_combo_skill,
                       sizeof(actual)) == 0 &&
           user->isComboSkillSet() == plan.expected_combo_skill_set;
}

bool SendPreparedPacket(CUser* user, PacketBuf* packet) {
    if (!user || !IsPreparedPacket(packet)) return false;
    try {
        PacketGuard prepared(packet);
        return user->Send(prepared) != 0;
    } catch (...) {
        return false;
    }
}

bool BroadcastPreparedPacket(CUser* owner, PacketBuf* packet) {
    if (!owner || !IsPreparedPacket(packet) || !G_GameWorld()) return false;
    try {
        PacketGuard prepared(packet);
        return G_GameWorld()->send_all(prepared, owner) != 0;
    } catch (...) {
        return false;
    }
}

bool PublishGiveup(PendingOperation& pending) {
    CUser* const user = pending.owner;
    GiveupPlan* const plan = pending.giveup_plan;
    const expert_job_giveup_db::ApplyRequest* const request =
        plan ? &plan->request : 0;
    if (!plan || !SameSessionIdentity(user, pending) ||
        user->get_state() != 3 || !user->getCurCharacR() ||
        static_cast<uint32_t>(user->getCurCharacNo()) !=
            pending.request_header.charac_no ||
        !request || request->header.operation_token !=
            pending.request_header.operation_token ||
        static_cast<uint32_t>(user->getCurCharacMoney()) !=
            request->expected_money ||
        user->GetCurCharacExpertJobType() !=
            request->expected_expert_job_type ||
        user->GetCurCharacExpertJobExp() !=
            request->expected_expert_job_exp ||
        !IsPreparedPacket(plan->item_list_packet) ||
        !IsPreparedPacket(plan->skill_info_packet) ||
        !IsPreparedPacket(plan->quest_info_packet) ||
        !IsPreparedPacket(plan->basic_info_packet) ||
        !IsPreparedPacket(plan->response_packet) ||
        !IsPreparedPacket(plan->expert_job_info_packet) ||
        (plan->combo_skill_packet &&
         !IsPreparedPacket(plan->combo_skill_packet))) {
        return false;
    }

    UserQuest* const quest = user->getCurCharacQuestR();
    SkillSlot* const skill = user->getCurCharacSkillR();
    CInventory* const inventory = user->getCurCharacInvenW();
    if (!quest || !skill || !inventory || !SameExpertJobState(
            user, request->expected_expert_job) ||
        std::memcmp(quest->clear_quest.getClearedQuest(),
                    plan->expected_clear_quest,
                    sizeof(plan->expected_clear_quest)) != 0 ||
        !SameSkillProjection(user, plan->expected_skill) ||
        !SameComboSkillState(user, *plan)) {
        return false;
    }

    // The DB ACK has already proven the exact post-image.  Publish only after
    // every live CAS above succeeds; all following writes are no-fail scalar
    // or fixed-buffer replacements.
    inventory->set_money(request->desired_money);
    quest->clear_quest.setClearedQuest(
        reinterpret_cast<const WongWork::STClearedQuest*>(
            plan->desired_clear_quest));
    quest->clear_quest.resetSaveFlags();
    skill->set_skill_slot_at_index(
        reinterpret_cast<char*>(plan->desired_skill.first_tree),
        sizeof(plan->desired_skill.first_tree),
        static_cast<ENUM_SKILL_TREE_KIND>(0));
    skill->set_skill_slot_at_index(
        reinterpret_cast<char*>(plan->desired_skill.second_tree),
        sizeof(plan->desired_skill.second_tree),
        static_cast<ENUM_SKILL_TREE_KIND>(1));
    skill->set_remain_sp(
        static_cast<int>(plan->desired_skill.remain_sp_first),
        static_cast<int>(plan->desired_skill.remain_sp_second),
        static_cast<int>(plan->desired_skill.remain_sfp_first),
        static_cast<int>(plan->desired_skill.remain_sfp_second));
    expert_job::CCharacExpertJob* const expert_job =
        static_cast<expert_job::CCharacExpertJob*>(
            user->GetCharacExpandData(static_cast<ENUM_CHARAC_EXPAND_TYPE>(0)));
    if (!expert_job) return false;
    user->SetCurCharacExpertJobType(request->desired_expert_job_type);
    user->SetCurCharacExpertJobExp(request->desired_expert_job_exp);
    expert_job->reset();
    expert_job->set_giveup_count(plan->desired_giveup_count);

    // No packet construction is permitted beyond this durable-ACK boundary.
    // The CMD239 success response is intentionally last: any prerequisite
    // notification rejection causes the caller to fail-stop the session
    // without ever publishing command success.
    if (!SendPreparedPacket(user, plan->skill_info_packet)) {
        return false;
    }
    if (plan->combo_skill_packet) {
        if (!SendPreparedPacket(user, plan->combo_skill_packet)) {
            return false;
        }
        user->setComboSkillSet(false);
    }
    if (!SendPreparedPacket(user, plan->item_list_packet) ||
        !SendPreparedPacket(user, plan->quest_info_packet) ||
        !BroadcastPreparedPacket(user, plan->basic_info_packet) ||
        !SendPreparedPacket(user, plan->expert_job_info_packet) ||
        !SendPreparedPacket(user, plan->response_packet)) {
        return false;
    }
    user->LogHistory("ExpertJob-,%d,%d,%d",
                     user->get_charac_level(),
                     request->expected_expert_job_type,
                     static_cast<unsigned int>(plan->expected_giveup_count));
    return true;
}

void EraseAndDestroy(PendingByUser::iterator found) {
    PendingOperation* const pending = found->second;
    g_pending_operations.erase(found);
    delete pending;
}

}  // namespace

bool Begin(CUser* user) {
    if (!user || user->get_state() != 3 || !user->getCurCharacR() ||
        user->isLocked4DataLoad() || HasPendingUser(user) ||
        user->CheckInTrade() || user->IsBusyDisjointStore()) return false;
    // Persist dirty career/quest/skill/money pre-images before installing the
    // give-up save gate. QueueApply's DB_Q barrier then observes those saves.
    // UpdateData's char return is a legacy pointer value, not a success flag;
    // the outbox still requires exact DB pre-images before any mutation.
    (void)user->UpdateData();
    PendingOperation* const pending = new (std::nothrow) PendingOperation;
    if (!pending) return false;
    pending->kind = kPendingGiveup;
    pending->owner = user;
    expert_job_giveup_db::ApplyRequest request;
    if (!BuildGiveupPlan(user, *pending, request)) {
        delete pending;
        return false;
    }
    pending->request_header = request.header;
    if (!ReserveDisconnectSignal(*pending) ||
        user->lock4DataLoad() != 1) {
        delete pending;
        return false;
    }
    try {
        const std::pair<PendingByUser::iterator, bool> inserted =
            g_pending_operations.insert(std::make_pair(user, pending));
        if (!inserted.second) {
            user->unlock4DataLoad();
            delete pending;
            return false;
        }
    } catch (...) {
        user->unlock4DataLoad();
        delete pending;
        return false;
    }
    if (!expert_job_giveup_db::DBExpertJobGiveupOutbox::QueueApply(request)) {
        PendingByUser::iterator found = g_pending_operations.find(user);
        if (found != g_pending_operations.end() && found->second == pending) {
            g_pending_operations.erase(found);
        }
        user->unlock4DataLoad();
        delete pending;
        return false;
    }
    return true;
}

bool BeginSelectCharacterPreflight(CUser* user,
                                   const MSG_CHARAC_SELECT& message) {
    const int slot = static_cast<int>(
        static_cast<signed char>(message.character_slot));
    if (!user || user->get_state() != 2 || user->GetUID() < 0 ||
        user->get_unique_id() <= 0 || user->get_acc_id() <= 0 ||
        user->GetServerGroup() < 0 || user->GetServerGroup() >= 18 ||
        slot < 0 ||
        user->get_charac_count() <= slot ||
        HasPendingUser(user)) {
        return false;
    }
    const uint32_t charac_no = static_cast<uint32_t>(
        user->get_charac_no(slot));
    if (charac_no == 0u) return false;

    PendingOperation* const pending = new (std::nothrow) PendingOperation;
    if (!pending) return false;
    pending->kind = kPendingSelectCharacterPreflight;
    pending->owner = user;
    pending->select_message = message;
    expert_job_giveup_db::PreflightRequest request;
    std::memset(&request, 0, sizeof(request));
    FillRequestHeader(
        user, expert_job_giveup_db::kOperationSelectCharacterPreflight,
        4u, charac_no, request.header);
    pending->request_header = request.header;
    if (!ReserveDisconnectSignal(*pending)) {
        delete pending;
        return false;
    }
    try {
        const std::pair<PendingByUser::iterator, bool> inserted =
            g_pending_operations.insert(std::make_pair(user, pending));
        if (!inserted.second) {
            delete pending;
            return false;
        }
    } catch (...) {
        delete pending;
        return false;
    }
    if (!expert_job_giveup_db::DBExpertJobGiveupOutbox::
            QueueSelectCharacterPreflight(request)) {
        PendingByUser::iterator found = g_pending_operations.find(user);
        if (found != g_pending_operations.end() && found->second == pending) {
            g_pending_operations.erase(found);
        }
        delete pending;
        return false;
    }
    return true;
}

bool HasPendingUser(const CUser* user) {
    if (!user) return false;
    CUser* const mutable_user = const_cast<CUser*>(user);
    PendingByUser::iterator found = g_pending_operations.find(mutable_user);
    if (found == g_pending_operations.end() || !found->second) return false;
    PendingOperation* const pending = found->second;
    if (!pending->failure_requested &&
        std::chrono::steady_clock::now() - pending->created_at >=
            std::chrono::seconds(kPendingAckTimeoutSeconds)) {
        // A DB worker can finish the durable state while every result stream
        // pool is exhausted.  Client heartbeats still traverse the central
        // command gate, so turn a missing ACK into a bounded fail-stop instead
        // of leaving this session permanently locked.  The durable row remains
        // available to the next select-character preflight.
        pending->failure_requested = true;
    }
    // HasPendingUser is also called by save gates that may already hold the
    // ordinary CUser mutex.  Only publish the deadline here; the sole
    // DispatchThread tick performs the identity-bound locked hand-off within
    // one second, avoiding recursive acquisition of the non-recursive mutex.
    return true;
}

void TickPendingFailures() {
    const std::chrono::steady_clock::time_point now =
        std::chrono::steady_clock::now();
    for (PendingByUser::iterator current = g_pending_operations.begin();
         current != g_pending_operations.end(); ++current) {
        PendingOperation* const pending = current->second;
        if (!pending) continue;
        if (!pending->failure_requested &&
            now - pending->created_at >=
                std::chrono::seconds(kPendingAckTimeoutSeconds)) {
            pending->failure_requested = true;
        }
        if (pending->failure_requested && !pending->terminal_failure) {
            (void)RequestFailClosed(*pending);
        }
    }
}

bool ShouldProcessFailStopDisconnect(CUser* user,
                                     const char* payload,
                                     int payload_size) {
    if (!user || !payload || payload_size != static_cast<int>(
            sizeof(expert_job_giveup_db::FailStopRequest))) {
        return false;
    }
    expert_job_giveup_db::FailStopRequest message;
    std::memcpy(&message, payload, sizeof(message));
    if (message.marker != expert_job_giveup_db::kFailStopMarker ||
        message.header.magic != expert_job_giveup_db::kMessageMagic ||
        message.header.version != expert_job_giveup_db::kMessageVersion) {
        return false;
    }
    PendingByUser::iterator found = g_pending_operations.find(user);
    if (found == g_pending_operations.end() || !found->second) return false;
    const PendingOperation& pending = *found->second;
    return pending.failure_requested && pending.terminal_failure &&
           SameSessionIdentity(user, pending) &&
           std::memcmp(&message.header, &pending.request_header,
                       sizeof(message.header)) == 0;
}

void ClearLiveSidecar(CUser* user) {
    PendingByUser::iterator found = g_pending_operations.find(user);
    if (found != g_pending_operations.end()) {
        EraseAndDestroy(found);
    }
}

InterExpertJobGiveupOutbox::InterExpertJobGiveupOutbox()
    : TaiwanInterfaceInterDispatcher(
          static_cast<TaiwanInternalPack::T>(
              expert_job_giveup_db::kTaiwanInnerCode)) {}

InterExpertJobGiveupOutbox::~InterExpertJobGiveupOutbox() {}

int InterExpertJobGiveupOutbox::dispatch_sig(CUser* user,
                                              char* payload,
                                              int payload_size) {
    (void)user;
    if (!payload || payload_size != static_cast<int>(
            sizeof(expert_job_giveup_db::Result))) {
        return 0;
    }
    expert_job_giveup_db::Result result;
    std::memcpy(&result, payload, sizeof(result));
    if (result.magic != expert_job_giveup_db::kMessageMagic ||
        result.version != expert_job_giveup_db::kMessageVersion ||
        result.operation_token == 0ULL || result.owner_user_idx < 0 ||
        result.session_unique_id == 0u || result.account_id == 0u ||
        result.charac_no == 0u || result.reserved_26 != 0u ||
        result.result > expert_job_giveup_db::kResultRecoveryPending ||
        (result.operation != expert_job_giveup_db::kOperationApply &&
         result.operation !=
             expert_job_giveup_db::kOperationSelectCharacterPreflight)) {
        return 0;
    }
    CGameManager* const manager = G_CGameManager();
    CUser* const online = manager
        ? manager->getUser(result.owner_user_idx, 0) : 0;
    if (!online) return 0;
    PendingByUser::iterator found = g_pending_operations.find(online);
    if (found == g_pending_operations.end() || !found->second) return 0;
    PendingOperation* const pending = found->second;
    if (pending->failure_requested || pending->terminal_failure) {
        (void)RequestFailClosed(*pending);
        return 0;
    }
    if (!SameSessionIdentity(online, *pending) ||
        result.operation_token != pending->request_header.operation_token ||
        result.session_unique_id !=
            pending->request_header.session_unique_id ||
        result.account_id != pending->request_header.account_id ||
        result.charac_no != pending->request_header.charac_no ||
        result.command_id != pending->request_header.command_id ||
        result.operation != pending->request_header.operation) {
        return 0;
    }

    if (result.result != expert_job_giveup_db::kResultSuccess) {
        LogManager::logFormat(
            1, __FILE__, "InterExpertJobGiveupOutbox::dispatch_sig", __LINE__,
            "[EXPERT_GIVEUP][DB_REJECT] charac=%u operation=%u result=%u",
            result.charac_no, static_cast<unsigned int>(result.operation),
            static_cast<unsigned int>(result.result));
        (void)RequestFailClosed(*pending);
        return 0;
    }

    if (pending->kind == kPendingSelectCharacterPreflight) {
        if (online->get_state() != 2 ||
            static_cast<uint32_t>(online->get_charac_no(
                static_cast<signed char>(
                    pending->select_message.character_slot))) !=
                pending->request_header.charac_no) {
            (void)RequestFailClosed(*pending);
            return 0;
        }
        MSG_CHARAC_SELECT select = pending->select_message;
        // Recovery deliberately invalidates the old exchange/cache choice.
        // The original continuation starts at its hit-rate decision and now
        // follows the complete authoritative DB fan-out.
        online->SetValidLastLoginCharac(false);
        online->SetLoadRentalInfoFromExchange(false);
        DisPatcher_SelectCharac dispatcher;
        if (dispatcher.ContinueAfterExpertJobRecovery(online, select) != 0) {
            (void)RequestFailClosed(*pending);
            return 0;
        }
        EraseAndDestroy(found);
        return 0;
    }

    if (pending->kind != kPendingGiveup ||
        result.command_id != 239u || !PublishGiveup(*pending)) {
        (void)RequestFailClosed(*pending);
        return 0;
    }
    // Finalize is an ownership hand-off, not the durability boundary.  State
    // 2 already records verified DB2+DB3 post-images; if FEATURE_DB_Q cannot
    // accept this best-effort 2->3 request, the next select preflight reads the
    // same blob, validates its account/character identity, and performs the
    // strict state=2 CAS without comparing a now-stale post-image.
    (void)expert_job_giveup_db::DBExpertJobGiveupOutbox::QueueFinalize(
        pending->request_header);
    online->unlock4DataLoad();
    EraseAndDestroy(found);
    return 0;
}

}  // namespace expert_job_giveup
