#include "common/types/compiler_symbol.h"
#include "old_data/db/skill/db_save_skill.h"
#include "old_data/db/character/gm_web_job/legacy_writer_gate.h"
#include "old_game/progression/quest/gm_web_job/legacy_save_ack.h"

#include "old_data/db/character/load_etc_payload.h"
#include "old_data/db/core/mysql.h"
#include "common/types/compressed_blob.h"
#include "common/manager/db_mgr.h"
#include "common/manager/global_data.h"
#include "infra/log/format/trace.h"
#include "infra/network/packet/stream.h"

#include <stdint.h>
#include <cstring>
#include <string>
#include <vector>


extern const char* get_skill_table_name(unsigned char table_index)
    __asm__(DNF_COMPILER_SYMBOL("_Z20get_skill_table_nameh"));

namespace {

struct SkillSqlBlob {
    std::string bytes;
    std::string literal;
};

bool EncodeSkillSqlBlob(const void* data, unsigned int size, SkillSqlBlob* out) {
    if (!out) return false;
    out->bytes.clear();
    out->literal.clear();
    // Learned trees are 408 bytes and optional commands are 200 bytes.
    // Bound allocation/SQL growth even if a future caller changes the ABI.
    if (!data || size == 0u || size > 4096u) return false;
    unsigned int compressed_size = size + size / 5u + 12u;
    std::vector<char> buffer(compressed_size);
    if (compress_zip(&buffer[0], compressed_size,
                     static_cast<const char*>(data), size) != 1 ||
        compressed_size < 4u || compressed_size > buffer.size()) return false;
    out->bytes.assign(&buffer[0], compressed_size);
    static const char hex[] = "0123456789ABCDEF";
    out->literal.reserve(compressed_size * 2u + 3u);
    out->literal = "X'";
    for (unsigned int i = 0; i < compressed_size; ++i) {
        const unsigned char value = static_cast<unsigned char>(buffer[i]);
        out->literal += hex[value >> 4];
        out->literal += hex[value & 15u];
    }
    out->literal += '\'';
    return true;
}

bool SkillBlobMatches(MySQL* db, int column, const SkillSqlBlob& expected) {
    if (!db || !db->is_valid_data(column) ||
        db->get_binary_length(column) != static_cast<int>(expected.bytes.size()))
        return false;
    std::vector<char> actual(expected.bytes.size());
    return !actual.empty() &&
           db->get_binary(column, &actual[0], static_cast<int>(actual.size())) == true &&
           std::memcmp(&actual[0], expected.bytes.data(), actual.size()) == 0;
}

bool VerifySavedSkill(MySQL* db, const char* table, const SIG_LOAD_SKILL& input,
                      const SkillSqlBlob& first, const SkillSqlBlob& second,
                      const SkillSqlBlob& commands) {
    if (!db->set_query(
            "seLect remain_sp,remain_sp_2nd,remain_sfp_1st,remain_sfp_2nd,"
            "script_version,skill_slot,skill_slot_2nd,skill_command "
            "from %s where charac_no=%u", table, input.charac_no) ||
        !db->exec(true) || db->get_n_rows() != 1u || !db->fetch()) return false;
    unsigned int actual[5] = {};
    const unsigned int expected[5] = {input.remain_sp, input.remain_sp_second,
        input.remain_sfp_first, input.remain_sfp_second, input.script_version};
    for (int i = 0; i < 5; ++i) {
        if (!db->is_valid_data(i) || !db->get_uint(i, actual[i]) ||
            actual[i] != expected[i]) return false;
    }
    return SkillBlobMatches(db, 5, first) && SkillBlobMatches(db, 6, second) &&
           SkillBlobMatches(db, 7, commands);
}

void CountPersistedSkills(const _Mastered_skill* tree,
                          unsigned int count,
                          unsigned int* indexed_slots,
                          unsigned int* positive_levels,
                          unsigned int* level_sum) {
    *indexed_slots = 0u;
    *positive_levels = 0u;
    *level_sum = 0u;
    for (unsigned int index = 0; index < count; ++index) {
        if (!tree[index].skill_index) continue;
        ++*indexed_slots;
        const unsigned int level =
            static_cast<unsigned char>(tree[index].skill_level);
        if (level) ++*positive_levels;
        *level_sum += level;
    }
}

}  // namespace

// IDA_EA: 0x8417770
// IDA_NAME: _ZN12DB_SaveSkillC2Ev
// DEMANGLED: DB_SaveSkill::DB_SaveSkill(void)
DB_SaveSkill::DB_SaveSkill() {}

// IDA_EA: 0x841778C
// IDA_NAME: _ZN12DB_SaveSkillD2Ev
// DEMANGLED: DB_SaveSkill::~DB_SaveSkill()
// IDA_EA: 0x84177BC
// IDA_NAME: _ZN12DB_SaveSkillD0Ev
// DEMANGLED: DB_SaveSkill::~DB_SaveSkill() deleting destructor
// NOTE: The D0 wrapper calls this D2 body and then operator delete.
DB_SaveSkill::~DB_SaveSkill() {}

// IDA_EA: 0x84177DA
// IDA_NAME: _ZN12DB_SaveSkill8dispatchEiiP6Stream
// DEMANGLED: DB_SaveSkill::dispatch(int,int,Stream *)
bool DB_SaveSkill::dispatch(int signal, int user_idx, Stream* stream) {
  (void)signal;
  (void)user_idx;

  SIG_LOAD_SKILL payload;
  if (stream->get_binary(&payload, sizeof(payload)) != 1) {
    return false;
  }
  gm_web_job_legacy::WriteGuard write_guard;
  gm_legacy_save_ack::DatabaseReceipt ack(stream, signal, user_idx, &payload, sizeof(payload));
  if (!ack.Allowed())
    return false;
  if (!write_guard.AcquireRouted(user_idx, 0, payload.charac_no))
    return false;
  ack.BeforeWrite();
  const bool saved = write_guard.Finish(SaveSkill(&payload) == true);
  return ack.Finish(saved && write_guard.StorageCommitted());
}


// IDA_EA: 0x841782A
// IDA_NAME: _ZN12DB_SaveSkill9SaveSkillEP14SIG_LOAD_SKILL
// DEMANGLED: DB_SaveSkill::SaveSkill(SIG_LOAD_SKILL *)
bool DB_SaveSkill::SaveSkill(SIG_LOAD_SKILL* payload_data) {
    if (!payload_data || !payload_data->charac_no || !GlobalData::s_db_mgr)
        return false;
    MySQL* db_handle = GlobalData::s_db_mgr->GetDBHandle(
        DB_HANDLE_3, SERVER_GROUP_DEFAULT);
    if (!db_handle) return false;
    SkillSqlBlob first, second, commands;
    if (!EncodeSkillSqlBlob(payload_data->first_tree,
                            sizeof(payload_data->first_tree), &first) ||
        !EncodeSkillSqlBlob(payload_data->second_tree,
                            sizeof(payload_data->second_tree), &second) ||
        !EncodeSkillSqlBlob(payload_data->skill_commands,
                            sizeof(payload_data->skill_commands), &commands)) {
        return false;
    }

    const char* skill_table =
        get_skill_table_name(payload_data->skill_table_index);
    if (!skill_table || !*skill_table) return false;
    // SQL consists only of ASCII: no GBK character can consume a backslash
    // escape inside compressed binary. Keep the shared text charset intact.
    const bool prepared = db_handle->set_query(
        "upDate %s set remain_sp=%u,skill_slot=%s,remain_sp_2nd=%u, skill_slot_2nd=%s, remain_sfp_1st=%u, remain_sfp_2nd=%u, skill_command=%s,script_version=%u where charac_no=%u",
        skill_table,
        payload_data->remain_sp,
        first.literal.c_str(),
        payload_data->remain_sp_second,
        second.literal.c_str(),
        payload_data->remain_sfp_first,
        payload_data->remain_sfp_second,
        commands.literal.c_str(),
        static_cast<unsigned int>(payload_data->script_version),
        payload_data->charac_no);
    const bool written = prepared && db_handle->exec(true) == true;
    const unsigned long long affected = written ? db_handle->getAffectedRowCount() : 0u;
    // An unchanged UPDATE can legitimately affect zero rows. Require one
    // exact readback, rather than treating SQL success as byte-level success.
    const bool saved = written && VerifySavedSkill(db_handle, skill_table,
        *payload_data, first, second, commands);
    unsigned int first_slots = 0u;
    unsigned int first_positive = 0u;
    unsigned int first_levels = 0u;
    unsigned int second_slots = 0u;
    unsigned int second_positive = 0u;
    unsigned int second_levels = 0u;
    CountPersistedSkills(payload_data->first_tree, 204u, &first_slots,
                         &first_positive, &first_levels);
    CountPersistedSkills(payload_data->second_tree, 204u, &second_slots,
                         &second_positive, &second_levels);
    LogManager::logFormat(
        1, "skill_persistence_diag.cpp", "DB_SaveSkill::SaveSkill", 0,
        "[SKILL_PERSIST][DB_SAVE] table=%u script_version=%u "
        "tree0_slots=%u tree0_positive=%u tree0_levels=%u "
        "tree1_slots=%u tree1_positive=%u tree1_levels=%u "
        "sp0=%u sp1=%u sfp0=%u sfp1=%u result=%d affected=%llu "
        "charac_no=%u hex_write=1 write=%d readback=%d",
        static_cast<unsigned int>(payload_data->skill_table_index),
        static_cast<unsigned int>(payload_data->script_version),
        first_slots, first_positive, first_levels,
        second_slots, second_positive, second_levels,
        payload_data->remain_sp, payload_data->remain_sp_second,
        payload_data->remain_sfp_first, payload_data->remain_sfp_second,
        saved ? 1 : 0,
        affected, payload_data->charac_no, written ? 1 : 0, saved ? 1 : 0);
    return saved;
}

// IDA_EA: 0x8417A08
// IDA_NAME: _ZN12DB_SaveSkill10SendResultEiiP14SIG_LOAD_SKILL
// DEMANGLED: DB_SaveSkill::SendResult(int,int,SIG_LOAD_SKILL *)
bool DB_SaveSkill::SendResult(int signal,
                              int user_idx,
                              SIG_LOAD_SKILL* payload) {
    (void)signal;
    (void)user_idx;
    (void)payload;
    return true;
}
