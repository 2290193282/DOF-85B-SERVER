#include "common/types/compiler_symbol.h"
#include "old_data/db/quest/expert_job_giveup_outbox.h"
#include "old_data/db/character/gm_web_job/legacy_writer_gate.h"

#include "common/manager/db_mgr.h"
#include "common/manager/global_data.h"
#include "common/types/compressed_blob.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/security/policy/checksum.h"
#include "infra/security/policy/service_restrict_manager_abi.h"
#include "old_data/db/core/db_types.h"
#include "old_data/db/core/mysql.h"

#include <cstring>
#include <vector>

extern const char* get_skill_table_name(unsigned char table_index)
    __asm__(DNF_COMPILER_SYMBOL("_Z20get_skill_table_nameh"));

namespace expert_job_giveup_db {
namespace {

const char kOutboxTable[] = "expert_job_giveup_outbox";
const unsigned int kServerGroupCount = 18u;
const unsigned int kMaximumCompressedQuestBytes = 36012u;
// MySQL::blob_to_str and MySQL::set_query each use preserved 24577-byte
// buffers.  Escaping may double every input byte; keep both the escape target
// and the subsequent SQL format below their fixed capacities.
const unsigned int kMaximumEscapableQuestBytes = 12000u;
const size_t kLegacySqlBufferBytes = 24577u;
const size_t kMaximumUnsignedDecimalDigits = 10u;
const size_t kSkillUpdateSqlEnvelopeBytes = 512u;
const size_t kOutboxInsertSqlEnvelopeBytes = 512u;
const char kQuestUpdateSqlFormat[] =
    "upDate new_charac_quest set clear_quest='%s' where charac_no=%u";

struct Database2Projection {
    int32_t expert_job_type;
    int32_t expert_job_exp;
    SIG_EXPERT_JOB expert_job;
    uint8_t clear_quest[kQuestClearBytes];
};

struct Database3Projection {
    uint32_t money;
    PersistedSkillProjection skill;
};

bool IsZeroBytes(const void* data, size_t bytes) {
    if (!data) return false;
    const uint8_t* const cursor = static_cast<const uint8_t*>(data);
    for (size_t index = 0u; index < bytes; ++index) {
        if (cursor[index] != 0u) return false;
    }
    return true;
}

bool MakeSha256(const void* data, unsigned int bytes, uint8_t digest[32]) {
    if (!data || !bytes || !digest) return false;
    CNChecksumSha256 checksum;
    return checksum.MakeChecksumFromMemory(
               reinterpret_cast<const unsigned char*>(data),
               bytes,
               digest,
               32) ==
           CHECKSUM_RESULT_OK;
}

bool IsValidHeader(const RequestHeader& header, Operation operation) {
    return header.magic == kMessageMagic &&
           header.version == kMessageVersion &&
           header.operation == static_cast<uint8_t>(operation) &&
           header.reserved_07 == 0u && header.operation_token != 0ULL &&
           header.server_group >= 0 &&
           header.server_group < static_cast<int32_t>(kServerGroupCount) &&
           header.owner_user_idx >= 0 && header.session_unique_id != 0u &&
           header.account_id != 0u && header.charac_no != 0u &&
           header.reserved_26 == 0u;
}

bool IsValidApplyRequest(const ApplyRequest& request) {
    if (!IsValidHeader(request.header, kOperationApply) ||
        request.header.command_id != 239u ||
        request.expected_money < request.desired_money ||
        request.expected_expert_job_type <= 0 ||
        request.desired_expert_job_type != 0 ||
        request.desired_expert_job_exp != -1 ||
        request.expected_expert_job.charac_no != request.header.charac_no ||
        request.desired_expert_job.charac_no != request.header.charac_no ||
        request.expected_expert_job.expert_job_giveup_cnt >
            kMaximumPersistedGiveupCount ||
        request.desired_expert_job.expert_job_giveup_cnt >
            kMaximumPersistedGiveupCount ||
        request.quest_mutation_count > kMaximumQuestMutations ||
        request.skill_mutation_count > kMaximumSkillMutations ||
        IsZeroBytes(request.expected_quest_sha256, 32u) ||
        IsZeroBytes(request.desired_quest_sha256, 32u) ||
        IsZeroBytes(request.expected_skill_sha256, 32u) ||
        IsZeroBytes(request.desired_skill_sha256, 32u)) {
        return false;
    }
    for (unsigned int index = 0u;
         index < request.quest_mutation_count; ++index) {
        if (request.quest_indexes[index] == 0u ||
            request.quest_indexes[index] >= kQuestClearBytes) {
            return false;
        }
        for (unsigned int prior = 0u; prior < index; ++prior) {
            if (request.quest_indexes[prior] ==
                request.quest_indexes[index]) {
                return false;
            }
        }
    }
    for (unsigned int index = 0u;
         index < request.skill_mutation_count; ++index) {
        const SkillMutation& mutation = request.skill_mutations[index];
        if (mutation.tree_index > 1u || mutation.slot_index >= 204u ||
            (mutation.expected_skill_index == mutation.desired_skill_index &&
             mutation.expected_skill_level == mutation.desired_skill_level)) {
            return false;
        }
        for (unsigned int prior = 0u; prior < index; ++prior) {
            if (request.skill_mutations[prior].tree_index ==
                    mutation.tree_index &&
                request.skill_mutations[prior].slot_index ==
                    mutation.slot_index) {
                return false;
            }
        }
    }
    return true;
}

bool IsValidPreflightRequest(const PreflightRequest& request) {
    return IsValidHeader(request.header,
                         kOperationSelectCharacterPreflight) &&
           request.header.command_id == 4u;
}

bool ReadQuestClear(MySQL* database,
                    int column,
                    uint8_t clear_quest[kQuestClearBytes]) {
    if (!database || !clear_quest || !database->is_valid_data(column)) {
        return false;
    }
    const int compressed_bytes = database->get_binary_length(column);
    if (compressed_bytes <= 0 ||
        compressed_bytes > static_cast<int>(kMaximumCompressedQuestBytes)) {
        return false;
    }
    std::vector<char> compressed(static_cast<size_t>(compressed_bytes), 0);
    unsigned int raw_bytes = kQuestClearBytes;
    return database->get_binary(column, &compressed[0], compressed_bytes) &&
           uncompress_zip(reinterpret_cast<char*>(clear_quest),
                          raw_bytes,
                          &compressed[0],
                          static_cast<unsigned int>(compressed_bytes)) == 1 &&
           raw_bytes == kQuestClearBytes;
}

bool ReadExactCompressedBlob(MySQL* database,
                             int column,
                             void* destination,
                             unsigned int expected_raw_bytes) {
    if (!database || !destination || expected_raw_bytes == 0u ||
        !database->is_valid_data(column)) {
        return false;
    }
    const int compressed_bytes = database->get_binary_length(column);
    const unsigned int maximum_compressed_bytes =
        expected_raw_bytes + expected_raw_bytes / 5u + 12u;
    if (compressed_bytes < static_cast<int>(sizeof(unsigned int)) ||
        static_cast<unsigned int>(compressed_bytes) >
            maximum_compressed_bytes) {
        return false;
    }
    std::vector<char> compressed(static_cast<size_t>(compressed_bytes), 0);
    if (!database->get_binary(column, &compressed[0], compressed_bytes)) {
        return false;
    }
    unsigned int raw_bytes = expected_raw_bytes;
    return uncompress_zip(static_cast<char*>(destination),
                          raw_bytes,
                          &compressed[0],
                          static_cast<unsigned int>(compressed_bytes)) == 1 &&
           raw_bytes == expected_raw_bytes;
}

bool ReadDatabase2Projection(MySQL* database,
                             uint32_t charac_no,
                             Database2Projection& projection) {
    std::memset(&projection, 0, sizeof(projection));
    projection.expert_job.charac_no = charac_no;
    if (!database ||
        !database->set_query(
            "seLect i.expert_job,s.expert_job_exp,q.clear_quest,e.expert_job_giveup_cnt,e.expert_job_info,e.expert_job_info_ex,e.recipe from charac_info i join charac_stat s on s.charac_no=i.charac_no join new_charac_quest q on q.charac_no=i.charac_no left join charac_expert_job e on e.charac_no=i.charac_no where i.cn12_creation_ready=1 AND i.charac_no=%u limit 2",
            charac_no) ||
        !database->exec(true) || database->get_n_rows() != 1 ||
        !database->fetch() ||
        !database->get_int(0, projection.expert_job_type) ||
        !database->get_int(1, projection.expert_job_exp) ||
        !ReadQuestClear(database, 2, projection.clear_quest)) {
        return false;
    }
    if (!database->is_valid_data(3)) {
        return !database->is_valid_data(4) &&
               !database->is_valid_data(5) &&
               !database->is_valid_data(6);
    }
    unsigned int giveup_count = 0u;
    if (!database->get_uint(3, giveup_count) ||
        giveup_count > kMaximumPersistedGiveupCount ||
        !database->is_valid_data(4) ||
        !database->is_valid_data(5) ||
        !database->get_int(4, projection.expert_job.expert_job_info) ||
        !database->get_int(5, projection.expert_job.expert_job_info_ex) ||
        !database->is_valid_data(6) ||
        database->get_binary_length(6) >
            static_cast<int>(sizeof(projection.expert_job.recipe)) ||
        !database->get_binary(6, projection.expert_job.recipe,
                              sizeof(projection.expert_job.recipe))) {
        return false;
    }
    projection.expert_job.expert_job_giveup_cnt =
        static_cast<uint16_t>(giveup_count);
    return true;
}

bool ReadDatabase3Projection(MySQL* database,
                             uint32_t charac_no,
                             Database3Projection& projection) {
    std::memset(&projection, 0, sizeof(projection));
    const char* const skill_table = get_skill_table_name(0u);
    if (!database || !skill_table ||
        !database->set_query(
            "seLect i.money,s.remain_sp,s.skill_slot,s.remain_sp_2nd,"
            "s.skill_slot_2nd,s.remain_sfp_1st,s.remain_sfp_2nd,"
            "s.skill_command,s.script_version from inventory i join %s s "
            "on s.charac_no=i.charac_no where i.charac_no=%u limit 2",
            skill_table, charac_no) ||
        !database->exec(true) || database->get_n_rows() != 1 ||
        !database->fetch() || !database->get_uint(0, projection.money) ||
        !database->get_uint(1, projection.skill.remain_sp_first) ||
        !ReadExactCompressedBlob(database, 2,
                                 projection.skill.first_tree,
                                 sizeof(projection.skill.first_tree)) ||
        !database->get_uint(3, projection.skill.remain_sp_second) ||
        !ReadExactCompressedBlob(database, 4,
                                 projection.skill.second_tree,
                                 sizeof(projection.skill.second_tree)) ||
        !database->get_uint(5, projection.skill.remain_sfp_first) ||
        !database->get_uint(6, projection.skill.remain_sfp_second) ||
        !ReadExactCompressedBlob(database, 7,
                                 projection.skill.skill_commands,
                                 sizeof(projection.skill.skill_commands))) {
        return false;
    }
    unsigned int script_version = 0u;
    if (!database->get_uint(8, script_version) || script_version > 0xffu) {
        return false;
    }
    projection.skill.script_version =
        static_cast<uint8_t>(script_version);
    return true;
}

bool SameExpertJob(const SIG_EXPERT_JOB& left,
                   const SIG_EXPERT_JOB& right) {
    return std::memcmp(&left, &right, sizeof(left)) == 0;
}

bool SameExpectedDatabase2(const Database2Projection& current,
                           const ApplyRequest& request) {
    uint8_t quest_sha[32] = {};
    return current.expert_job_type == request.expected_expert_job_type &&
           current.expert_job_exp == request.expected_expert_job_exp &&
           SameExpertJob(current.expert_job,
                         request.expected_expert_job) &&
           MakeSha256(current.clear_quest, sizeof(current.clear_quest),
                      quest_sha) &&
           std::memcmp(quest_sha, request.expected_quest_sha256, 32u) == 0;
}

bool SameExpectedDatabase3(const Database3Projection& current,
                           const ApplyRequest& request) {
    uint8_t skill_sha[32] = {};
    return current.money == request.expected_money &&
           MakeSha256(&current.skill, sizeof(current.skill), skill_sha) &&
           std::memcmp(skill_sha, request.expected_skill_sha256, 32u) == 0;
}

bool ProjectQuest(const ApplyRequest& request,
                  Database2Projection& projection) {
    uint8_t current_sha[32] = {};
    if (!MakeSha256(projection.clear_quest,
                    sizeof(projection.clear_quest), current_sha)) {
        return false;
    }
    if (std::memcmp(current_sha, request.desired_quest_sha256, 32u) == 0) {
        return true;
    }
    if (std::memcmp(current_sha, request.expected_quest_sha256, 32u) != 0) {
        return false;
    }
    for (unsigned int index = 0u;
         index < request.quest_mutation_count; ++index) {
        projection.clear_quest[request.quest_indexes[index]] = 0u;
    }
    return MakeSha256(projection.clear_quest,
                      sizeof(projection.clear_quest), current_sha) &&
           std::memcmp(current_sha, request.desired_quest_sha256, 32u) == 0;
}

bool ProjectSkill(const ApplyRequest& request,
                  Database3Projection& projection) {
    uint8_t current_sha[32] = {};
    if (!MakeSha256(&projection.skill, sizeof(projection.skill), current_sha)) {
        return false;
    }
    if (std::memcmp(current_sha, request.desired_skill_sha256, 32u) == 0) {
        return true;
    }
    if (std::memcmp(current_sha, request.expected_skill_sha256, 32u) != 0) {
        return false;
    }
    if (projection.skill.remain_sp_first !=
            request.expected_remain_sp_first ||
        projection.skill.remain_sp_second !=
            request.expected_remain_sp_second ||
        projection.skill.remain_sfp_first !=
            request.expected_remain_sfp_first ||
        projection.skill.remain_sfp_second !=
            request.expected_remain_sfp_second) {
        return false;
    }
    for (unsigned int index = 0u;
         index < request.skill_mutation_count; ++index) {
        const SkillMutation& mutation = request.skill_mutations[index];
        uint8_t* const tree = mutation.tree_index == 0u
            ? projection.skill.first_tree : projection.skill.second_tree;
        uint8_t* const slot = tree + mutation.slot_index * 2u;
        if (slot[0] != mutation.expected_skill_index ||
            static_cast<int8_t>(slot[1]) !=
                mutation.expected_skill_level) {
            if (slot[0] == mutation.desired_skill_index &&
                static_cast<int8_t>(slot[1]) ==
                    mutation.desired_skill_level) {
                continue;
            }
            return false;
        }
        slot[0] = mutation.desired_skill_index;
        slot[1] = static_cast<uint8_t>(mutation.desired_skill_level);
    }
    projection.skill.remain_sp_first = request.desired_remain_sp_first;
    projection.skill.remain_sp_second = request.desired_remain_sp_second;
    projection.skill.remain_sfp_first = request.desired_remain_sfp_first;
    projection.skill.remain_sfp_second = request.desired_remain_sfp_second;
    return MakeSha256(&projection.skill, sizeof(projection.skill), current_sha) &&
           std::memcmp(current_sha, request.desired_skill_sha256, 32u) == 0;
}

bool CompressQuest(const uint8_t clear_quest[kQuestClearBytes],
                   std::vector<char>& compressed) {
    compressed.assign(kMaximumCompressedQuestBytes, 0);
    unsigned int compressed_bytes =
        static_cast<unsigned int>(compressed.size());
    if (compress_zip(&compressed[0], compressed_bytes,
                     reinterpret_cast<const char*>(clear_quest),
                     kQuestClearBytes) != 1 || compressed_bytes == 0u ||
        compressed_bytes > compressed.size()) {
        compressed.clear();
        return false;
    }
    compressed.resize(compressed_bytes);
    return true;
}

bool PrepareQuestUpdate(MySQL* database,
                        const uint8_t clear_quest[kQuestClearBytes],
                        std::vector<char>& compressed,
                        char*& escaped) {
    escaped = 0;
    if (!database || !CompressQuest(clear_quest, compressed) ||
        compressed.size() > kMaximumEscapableQuestBytes ||
        compressed.size() > (kLegacySqlBufferBytes - 1u) / 2u) {
        return false;
    }
    escaped = database->blob_to_str(
        0, &compressed[0], static_cast<int>(compressed.size()));
    if (!escaped) return false;
    const size_t placeholder_bytes =
        (sizeof("%s") - 1u) + (sizeof("%u") - 1u);
    const size_t fixed_query_bytes =
        (sizeof(kQuestUpdateSqlFormat) - 1u) - placeholder_bytes;
    const size_t escaped_bytes = std::strlen(escaped);
    const size_t required_query_buffer =
        fixed_query_bytes + escaped_bytes +
        kMaximumUnsignedDecimalDigits + 1u;
    return required_query_buffer <= kLegacySqlBufferBytes;
}

bool WriteDatabase2Projection(MySQL* database,
                              const ApplyRequest& request,
                              const Database2Projection& desired) {
    std::vector<char> quest_blob;
    char* escaped_quest = 0;
    if (!PrepareQuestUpdate(database, desired.clear_quest, quest_blob,
                            escaped_quest)) {
        return false;
    }
    char* escaped_recipe = database->blob_to_str(
        1, const_cast<uint8_t*>(request.desired_expert_job.recipe),
        sizeof(request.desired_expert_job.recipe));
    if (!escaped_recipe ||
        !database->set_query(
            "upDate charac_info set expert_job=%d where charac_no=%u",
            request.desired_expert_job_type, request.header.charac_no) ||
        !database->exec(true) ||
        !database->set_query(
            "upDate charac_stat set expert_job_exp=%d where charac_no=%u",
            request.desired_expert_job_exp, request.header.charac_no) ||
        !database->exec(true) ||
        !database->set_query(kQuestUpdateSqlFormat, escaped_quest,
                             request.header.charac_no) ||
        !database->exec(true) ||
        !database->set_query(
            "inSert into charac_expert_job(charac_no,"
            "expert_job_giveup_cnt,expert_job_info,expert_job_info_ex,recipe) "
            "values(%u,%u,%d,%d,'%s') on duplicate key update "
            "expert_job_giveup_cnt=values(expert_job_giveup_cnt),"
            "expert_job_info=values(expert_job_info),"
            "expert_job_info_ex=values(expert_job_info_ex),"
            "recipe=values(recipe)",
            request.header.charac_no,
            static_cast<unsigned int>(
                request.desired_expert_job.expert_job_giveup_cnt),
            request.desired_expert_job.expert_job_info,
            request.desired_expert_job.expert_job_info_ex,
            escaped_recipe) ||
        !database->exec(true)) {
        return false;
    }
    return true;
}

bool WriteDatabase3Projection(MySQL* database,
                              const ApplyRequest& request,
                              const Database3Projection& desired) {
    char* first_tree_blob = 0;
    char* second_tree_blob = 0;
    char* command_blob = 0;
    const char* const skill_table = get_skill_table_name(0u);
    // The preserved 0828 compression ABI takes char*, although its source
    // path is read-only all the way through compress_zip.  Keep that ABI and
    // remove constness only at this narrow call boundary.
    if (!database || !skill_table ||
        put_compressed_blob_data(
            database, 0,
            const_cast<char*>(
                reinterpret_cast<const char*>(desired.skill.first_tree)),
            sizeof(desired.skill.first_tree), &first_tree_blob) != 1 ||
        put_compressed_blob_data(
            database, 1,
            const_cast<char*>(
                reinterpret_cast<const char*>(desired.skill.second_tree)),
            sizeof(desired.skill.second_tree), &second_tree_blob) != 1 ||
        put_compressed_blob_data(
            database, 4,
            const_cast<char*>(
                reinterpret_cast<const char*>(desired.skill.skill_commands)),
            sizeof(desired.skill.skill_commands), &command_blob) != 1 ||
        !first_tree_blob || !second_tree_blob || !command_blob ||
        std::strlen(first_tree_blob) + std::strlen(second_tree_blob) +
                std::strlen(command_blob) + kSkillUpdateSqlEnvelopeBytes >=
            kLegacySqlBufferBytes ||
        !database->set_query(
            "upDate inventory set money=%u where charac_no=%u",
            request.desired_money, request.header.charac_no) ||
        !database->exec(true) ||
        !database->set_query(
            "upDate %s set remain_sp=%u,skill_slot='%s',"
            "remain_sp_2nd=%u,skill_slot_2nd='%s',remain_sfp_1st=%u,"
            "remain_sfp_2nd=%u,skill_command='%s',script_version=%u where "
            "charac_no=%u",
            skill_table, desired.skill.remain_sp_first, first_tree_blob,
            desired.skill.remain_sp_second, second_tree_blob,
            desired.skill.remain_sfp_first,
            desired.skill.remain_sfp_second, command_blob,
            static_cast<unsigned int>(desired.skill.script_version),
            request.header.charac_no) ||
        !database->exec(true)) {
        return false;
    }
    return true;
}

bool VerifyDesiredDatabase2(MySQL* database,
                            const ApplyRequest& request) {
    Database2Projection current;
    uint8_t quest_sha[32] = {};
    return ReadDatabase2Projection(database, request.header.charac_no,
                                   current) &&
           current.expert_job_type == request.desired_expert_job_type &&
           current.expert_job_exp == request.desired_expert_job_exp &&
           SameExpertJob(current.expert_job,
                         request.desired_expert_job) &&
           MakeSha256(current.clear_quest, sizeof(current.clear_quest),
                      quest_sha) &&
           std::memcmp(quest_sha, request.desired_quest_sha256, 32u) == 0;
}

bool VerifyDesiredDatabase3(MySQL* database,
                            const ApplyRequest& request) {
    Database3Projection current;
    uint8_t skill_sha[32] = {};
    return ReadDatabase3Projection(database, request.header.charac_no,
                                   current) &&
           current.money == request.desired_money &&
           MakeSha256(&current.skill, sizeof(current.skill), skill_sha) &&
           std::memcmp(skill_sha, request.desired_skill_sha256, 32u) == 0;
}

bool ReadIntent(MySQL* database,
                const RequestHeader& header,
                ApplyRequest& stored,
                unsigned int& state,
                bool& exists) {
    exists = false;
    state = 0u;
    std::memset(&stored, 0, sizeof(stored));
    if (!database || !database->set_query(
            "seLect state,request_blob from %s where server_group=%d and "
            "operation_token=%llu limit 2", kOutboxTable,
            header.server_group,
            static_cast<unsigned long long>(header.operation_token)) ||
        !database->exec(true)) {
        return false;
    }
    if (database->get_n_rows() == 0) return true;
    if (database->get_n_rows() != 1 || !database->fetch() ||
        !database->get_uint(0, state) || state > 3u ||
        !database->is_valid_data(1) ||
        database->get_binary_length(1) != static_cast<int>(sizeof(stored)) ||
        !database->get_binary(1, &stored, sizeof(stored))) {
        return false;
    }
    exists = true;
    return true;
}

bool InsertDurableIntent(MySQL* database, const ApplyRequest& request) {
    char* const request_blob = database
        ? database->blob_to_str(0, const_cast<ApplyRequest*>(&request),
                                sizeof(request))
        : 0;
    if (!request_blob ||
        std::strlen(request_blob) + kOutboxInsertSqlEnvelopeBytes >=
            kLegacySqlBufferBytes ||
        !database->set_query(
            "inSert ignore into %s(server_group,operation_token,m_id,"
            "charac_no,command_id,state,request_blob,created_at,updated_at) "
            "values(%d,%llu,%u,%u,%u,0,'%s',now(),now())",
            kOutboxTable, request.header.server_group,
            static_cast<unsigned long long>(request.header.operation_token),
            request.header.account_id, request.header.charac_no,
            static_cast<unsigned int>(request.header.command_id),
            request_blob) || !database->exec(true)) {
        return false;
    }
    ApplyRequest stored;
    unsigned int state = 0u;
    bool exists = false;
    return ReadIntent(database, request.header, stored, state, exists) &&
           exists && state <= 2u &&
           std::memcmp(&stored, &request, sizeof(request)) == 0;
}

bool UpdateIntentState(MySQL* database,
                       const RequestHeader& header,
                       unsigned int state) {
    if (!database || state > 3u || !database->set_query(
            "upDate %s set state=%u,applied_at=case when %u>=2 then "
            "coalesce(applied_at,now()) else applied_at end,finalized_at=case "
            "when %u=3 then coalesce(finalized_at,now()) else finalized_at "
            "end,updated_at=now() where server_group=%d and "
            "operation_token=%llu and state<=%u",
            kOutboxTable, state, state, state, header.server_group,
            static_cast<unsigned long long>(header.operation_token), state) ||
        !database->exec(true)) {
        return false;
    }
    ApplyRequest stored;
    unsigned int actual_state = 0u;
    bool exists = false;
    return ReadIntent(database, header, stored, actual_state, exists) &&
           exists && actual_state == state;
}

bool SameIntentIdentity(const RequestHeader& stored,
                        const RequestHeader& requested) {
    return stored.magic == kMessageMagic &&
           stored.version == kMessageVersion &&
           stored.operation == kOperationApply &&
           stored.operation_token == requested.operation_token &&
           stored.server_group == requested.server_group &&
           stored.owner_user_idx == requested.owner_user_idx &&
           stored.session_unique_id == requested.session_unique_id &&
           stored.account_id == requested.account_id &&
           stored.charac_no == requested.charac_no &&
           stored.command_id == requested.command_id;
}

bool FinalizeIntent(MySQL* database, const RequestHeader& header) {
    ApplyRequest stored;
    unsigned int state = 0u;
    bool exists = false;
    if (!ReadIntent(database, header, stored, state, exists) || !exists ||
        !IsValidApplyRequest(stored) ||
        !SameIntentIdentity(stored.header, header)) {
        return false;
    }
    if (state == 3u) return true;
    if (state != 2u || !database->set_query(
            "upDate %s set state=3,finalized_at=coalesce(finalized_at,now()),"
            "updated_at=now() where server_group=%d and "
            "operation_token=%llu and state=2",
            kOutboxTable, header.server_group,
            static_cast<unsigned long long>(header.operation_token)) ||
        !database->exec(true)) {
        return false;
    }
    ApplyRequest verified;
    unsigned int verified_state = 0u;
    bool verified_exists = false;
    return ReadIntent(database, header, verified, verified_state,
                      verified_exists) &&
           verified_exists && verified_state == 3u &&
           IsValidApplyRequest(verified) &&
           SameIntentIdentity(verified.header, header) &&
           std::memcmp(&verified, &stored, sizeof(verified)) == 0;
}

bool ApplyDurableIntent(MySQL* database2, MySQL* database3, const ApplyRequest& request) {
  gm_web_job_legacy::WriteGuard write_guard;
  if (!write_guard.AcquireExact(database2,
                                request.header.server_group,
                                request.header.account_id,
                                request.header.charac_no) ||
      !write_guard.CoversDatabase(database3))
    return false;
  Database2Projection current2;
  if (!ReadDatabase2Projection(database2, request.header.charac_no, current2)) {
    return false;
  }
  const bool job_type_valid = current2.expert_job_type == request.expected_expert_job_type ||
                              current2.expert_job_type == request.desired_expert_job_type;
  const bool job_exp_valid = current2.expert_job_exp == request.expected_expert_job_exp ||
                             current2.expert_job_exp == request.desired_expert_job_exp;
  const bool expert_valid = SameExpertJob(current2.expert_job, request.expected_expert_job) ||
                            SameExpertJob(current2.expert_job, request.desired_expert_job);
  if (!job_type_valid || !job_exp_valid || !expert_valid || !ProjectQuest(request, current2) ||
      !WriteDatabase2Projection(database2, request, current2) ||
      !VerifyDesiredDatabase2(database2, request) ||
      !UpdateIntentState(database2, request.header, 1u)) {
    return false;
  }

  Database3Projection current3;
  if (!ReadDatabase3Projection(database3, request.header.charac_no, current3) ||
      (current3.money != request.expected_money && current3.money != request.desired_money) ||
      !ProjectSkill(request, current3) || !WriteDatabase3Projection(database3, request, current3) ||
      !VerifyDesiredDatabase3(database3, request) ||
      !UpdateIntentState(database2, request.header, 2u)) {
    return false;
  }
  return write_guard.Finish(true);
}


ResultCode BeginDurableApply(MySQL* database2,
                             MySQL* database3,
                             const ApplyRequest& request) {
    Database2Projection current2;
    Database3Projection current3;
    if (!database2 || !database3 ||
        !ReadDatabase2Projection(database2, request.header.charac_no,
                                 current2) ||
        !ReadDatabase3Projection(database3, request.header.charac_no,
                                 current3)) {
        return kResultDatabaseFailure;
    }
    if (!SameExpectedDatabase2(current2, request) ||
        !SameExpectedDatabase3(current3, request)) {
        return kResultStateConflict;
    }
    // Validate the exact desired quest UPDATE against the legacy fixed SQL
    // buffers before creating state 0.  An unencodable post-image must not
    // become a durable poison intent that every future select retries.
    Database2Projection planned2 = current2;
    std::vector<char> preflight_quest_blob;
    char* preflight_escaped_quest = 0;
    if (!ProjectQuest(request, planned2) ||
        !PrepareQuestUpdate(database2, planned2.clear_quest,
                            preflight_quest_blob,
                            preflight_escaped_quest)) {
        return kResultDatabaseFailure;
    }
    if (!InsertDurableIntent(database2, request)) {
        return kResultDatabaseFailure;
    }
    return ApplyDurableIntent(database2, database3, request)
        ? kResultSuccess : kResultRecoveryPending;
}

ResultCode ResumeOrBeginDurableApply(MySQL* database2,
                                     MySQL* database3,
                                     const ApplyRequest& request) {
    if (!database2 || !database3) return kResultDatabaseFailure;
    ApplyRequest stored;
    unsigned int state = 0u;
    bool exists = false;
    if (!ReadIntent(database2, request.header, stored, state, exists)) {
        return kResultDatabaseFailure;
    }
    if (!exists) {
        return BeginDurableApply(database2, database3, request);
    }
    if (!IsValidApplyRequest(stored) ||
        std::memcmp(&stored, &request, sizeof(request)) != 0 ||
        !SameIntentIdentity(stored.header, request.header)) {
        return kResultStateConflict;
    }
    if (state < 2u && !ApplyDurableIntent(database2, database3, stored)) {
        return kResultRecoveryPending;
    }
    return VerifyDesiredDatabase2(database2, stored) &&
                   VerifyDesiredDatabase3(database3, stored)
               ? kResultSuccess
               : kResultRecoveryPending;
}

Stream* AcquireResultStream() {
    // Result is only 44 bytes including the Taiwan envelope.  Prefer the
    // independent small pool so a DB worker holding a BigStream can still ACK
    // while the default pool is exhausted, then fall back across both pools.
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

bool QueueResult(const Result& result) {
    MsgQueueMgr* const queues = GlobalData::msgq_mgr();
    if (!queues) return false;
    Stream* const stream = AcquireResultStream();
    if (!stream) return false;
    CStreamGuard guard(stream, true);
    Taiwan::internal_stream(guard, kTaiwanInnerCode, -1);
    Result* const output = reinterpret_cast<Result*>(
        guard.GetInBufferUntyped(static_cast<int>(sizeof(Result))));
    if (!output) return false;
    *output = result;
    return queues->put(MsgQueueMgr::DISPATCH_Q, guard) == 1;
}

bool QueueLegacyRequest(const void* request,
                        int bytes,
                        int owner_user_idx) {
    BigStreamPool* const pool = GlobalData::big_stream_pool();
    MsgQueueMgr* const queues = GlobalData::msgq_mgr();
    if (!pool || !queues || !request || bytes <= 0 || owner_user_idx < 0) {
        return false;
    }
    Stream* const stream = pool->Acquire(__FILE__, __LINE__);
    if (!stream) return false;
    CStreamGuard guard(stream, true);
    *guard << static_cast<int>(kLegacyBarrierSignal);
    *guard << owner_user_idx;
    void* const output = guard.GetInBufferUntyped(bytes);
    if (!output) return false;
    std::memcpy(output, request, static_cast<size_t>(bytes));
    return queues->put(MsgQueueMgr::DB_Q, guard) == 1;
}

bool QueueFeatureRequest(const FinalizeRequest& request) {
    BigStreamPool* const pool = GlobalData::big_stream_pool();
    MsgQueueMgr* const queues = GlobalData::msgq_mgr();
    if (!pool || !queues) return false;
    Stream* const stream = pool->Acquire(__FILE__, __LINE__);
    if (!stream) return false;
    CStreamGuard guard(stream, true);
    Taiwan::internal_stream(guard, kTaiwanInnerCode,
                            request.header.owner_user_idx);
    FinalizeRequest* const output = reinterpret_cast<FinalizeRequest*>(
        guard.GetInBufferUntyped(static_cast<int>(sizeof(request))));
    if (!output) return false;
    *output = request;
    return queues->put(MsgQueueMgr::FEATURE_DB_Q, guard) == 1;
}

bool QueueResultOrReplay(const Result& result,
                         const void* original_request,
                         int original_request_bytes,
                         int owner_user_idx) {
    // State 2 plus request_blob is the durable ACK source.  A transient
    // DISPATCH_Q rejection is retried immediately; if it remains congested,
    // replay the original signal-820 request so the DB worker re-reads state
    // 0/1/2 and attempts the same ACK again without reapplying effects.
    for (unsigned int attempt = 0u; attempt < 3u; ++attempt) {
        if (QueueResult(result)) return true;
    }
    for (unsigned int attempt = 0u; attempt < 3u; ++attempt) {
        if (QueueLegacyRequest(original_request, original_request_bytes,
                               owner_user_idx)) {
            return true;
        }
    }
    return false;
}

bool LoadNextRecoveryIntent(MySQL* database,
                            int server_group,
                            uint32_t account_id,
                            uint32_t charac_no,
                            ApplyRequest& request,
                            unsigned int& state,
                            bool& found) {
    found = false;
    state = 0u;
    std::memset(&request, 0, sizeof(request));
    if (!database || !database->set_query(
            "seLect state,request_blob from %s where server_group=%d and "
            "m_id=%u and charac_no=%u and state in (0,1,2) "
            "order by operation_token "
            "limit 1",
            kOutboxTable, server_group, account_id, charac_no) ||
        !database->exec(true)) {
        return false;
    }
    if (database->get_n_rows() == 0) return true;
    if (database->get_n_rows() != 1 || !database->fetch() ||
        !database->get_uint(0, state) || state > 2u ||
        !database->is_valid_data(1) ||
        database->get_binary_length(1) != static_cast<int>(sizeof(request)) ||
        !database->get_binary(1, &request, sizeof(request)) ||
        !IsValidApplyRequest(request) ||
        request.header.server_group != server_group ||
        request.header.account_id != account_id ||
        request.header.charac_no != charac_no) {
        return false;
    }
    found = true;
    return true;
}

}  // namespace

DBExpertJobGiveupBarrier::DBExpertJobGiveupBarrier() {}

DBExpertJobGiveupBarrier::~DBExpertJobGiveupBarrier() {}

bool DBExpertJobGiveupBarrier::dispatch(int signal,
                                        int user_idx,
                                        Stream* stream) {
    if (signal != kLegacyBarrierSignal || !stream || user_idx < 0) {
        return false;
    }
    Result result;
    std::memset(&result, 0, sizeof(result));
    result.magic = kMessageMagic;
    result.version = kMessageVersion;
    result.result = kResultInvalidRequest;

    if (stream->length() == static_cast<int>(sizeof(ApplyRequest))) {
        ApplyRequest request;
        std::memset(&request, 0, sizeof(request));
        if (stream->get_binary(&request, sizeof(request)) != 1 ||
            stream->length() != 0 || !IsValidApplyRequest(request) ||
            request.header.owner_user_idx != user_idx) {
            return false;
        }
        result.operation = kOperationApply;
        result.operation_token = request.header.operation_token;
        result.owner_user_idx = request.header.owner_user_idx;
        result.session_unique_id = request.header.session_unique_id;
        result.account_id = request.header.account_id;
        result.charac_no = request.header.charac_no;
        result.command_id = request.header.command_id;
        MySQL* const database2 = GlobalData::s_db_mgr
            ? GlobalData::s_db_mgr->GetDBHandleExact(
                  DB_HANDLE_2,
                  static_cast<ENUM_SERVER_GROUP>(request.header.server_group))
            : 0;
        MySQL* const database3 = GlobalData::s_db_mgr
            ? GlobalData::s_db_mgr->GetDBHandleExact(
                  DB_HANDLE_3,
                  static_cast<ENUM_SERVER_GROUP>(request.header.server_group))
            : 0;
        result.result = static_cast<uint8_t>(
            ResumeOrBeginDurableApply(database2, database3, request));
        return QueueResultOrReplay(result, &request, sizeof(request),
                                   request.header.owner_user_idx);
    }

    if (stream->length() == static_cast<int>(sizeof(PreflightRequest))) {
        PreflightRequest request;
        std::memset(&request, 0, sizeof(request));
        if (stream->get_binary(&request, sizeof(request)) != 1 ||
            stream->length() != 0 || !IsValidPreflightRequest(request) ||
            request.header.owner_user_idx != user_idx) {
            return false;
        }
        result.operation = kOperationSelectCharacterPreflight;
        result.operation_token = request.header.operation_token;
        result.owner_user_idx = request.header.owner_user_idx;
        result.session_unique_id = request.header.session_unique_id;
        result.account_id = request.header.account_id;
        result.charac_no = request.header.charac_no;
        result.command_id = request.header.command_id;
        result.result = RecoverPendingForCharacter(
                            request.header.server_group,
                            request.header.account_id,
                            request.header.charac_no)
            ? kResultSuccess : kResultRecoveryPending;
        return QueueResultOrReplay(result, &request, sizeof(request),
                                   request.header.owner_user_idx);
    }
    return false;
}

DBExpertJobGiveupOutbox::DBExpertJobGiveupOutbox()
    : TaiwanInterfaceDBDispatcher(
          static_cast<TaiwanInternalPack::T>(kTaiwanInnerCode)) {}

DBExpertJobGiveupOutbox::~DBExpertJobGiveupOutbox() {}

bool DBExpertJobGiveupOutbox::QueueApply(const ApplyRequest& request) {
    return IsValidApplyRequest(request) &&
           QueueLegacyRequest(&request, sizeof(request),
                              request.header.owner_user_idx);
}

bool DBExpertJobGiveupOutbox::QueueSelectCharacterPreflight(
    const PreflightRequest& request) {
    return IsValidPreflightRequest(request) &&
           QueueLegacyRequest(&request, sizeof(request),
                              request.header.owner_user_idx);
}

bool DBExpertJobGiveupOutbox::QueueFinalize(
    const RequestHeader& applied_header) {
    FinalizeRequest request;
    std::memset(&request, 0, sizeof(request));
    request.header = applied_header;
    request.header.operation = kOperationFinalize;
    return IsValidHeader(request.header, kOperationFinalize) &&
           request.header.command_id == 239u &&
           QueueFeatureRequest(request);
}

int DBExpertJobGiveupOutbox::dispatch(int signal,
                                      int user_idx,
                                      Stream* stream) {
    if (signal != kTaiwanEnvelopeSignal || !stream ||
        stream->length() != static_cast<int>(sizeof(FinalizeRequest))) {
        return 0;
    }
    FinalizeRequest request;
    std::memset(&request, 0, sizeof(request));
    if (stream->get_binary(&request, sizeof(request)) != 1 ||
        stream->length() != 0 ||
        !IsValidHeader(request.header, kOperationFinalize) ||
        request.header.command_id != 239u ||
        user_idx != request.header.owner_user_idx ||
        !GlobalData::s_db_mgr) {
        return 0;
    }
    MySQL* const database = GlobalData::s_db_mgr->GetDBHandleExact(
        DB_HANDLE_FEATURE_DB2,
        static_cast<ENUM_SERVER_GROUP>(request.header.server_group));
    return database && FinalizeIntent(database, request.header)
        ? 1 : 0;
}

bool RecoverPendingForCharacter(int server_group,
                                uint32_t account_id,
                                uint32_t charac_no) {
    if (!GlobalData::s_db_mgr || server_group < 0 ||
        server_group >= static_cast<int>(kServerGroupCount) ||
        account_id == 0u || charac_no == 0u) {
        return false;
    }
    MySQL* const database2 = GlobalData::s_db_mgr->GetDBHandleExact(
        DB_HANDLE_2, static_cast<ENUM_SERVER_GROUP>(server_group));
    MySQL* const database3 = GlobalData::s_db_mgr->GetDBHandleExact(
        DB_HANDLE_3, static_cast<ENUM_SERVER_GROUP>(server_group));
    if (!database2 || !database3) return false;
    for (unsigned int replay = 0u; replay < 64u; ++replay) {
        ApplyRequest request;
        unsigned int state = 0u;
        bool found = false;
        if (!LoadNextRecoveryIntent(database2, server_group, account_id,
                                    charac_no,
                                    request, state, found)) {
            return false;
        }
        if (!found) return true;
        // State 2 is itself the persisted proof that both DB2 and DB3 were
        // read back as desired.  The original live session may subsequently
        // have saved newer legitimate values while its finalize message was
        // lost, so re-comparing the old desired image here would reject valid
        // progress.  Only state 0/1 requires replay/readback.
        if (state < 2u &&
            !ApplyDurableIntent(database2, database3, request)) {
            return false;
        }
        if (!FinalizeIntent(database2, request.header)) {
            return false;
        }
    }
    return false;
}

}  // namespace expert_job_giveup_db
