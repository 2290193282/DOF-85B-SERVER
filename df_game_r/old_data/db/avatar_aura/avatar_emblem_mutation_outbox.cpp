#include "old_data/db/avatar_aura/avatar_emblem_mutation_outbox.h"
#include "old_data/db/character/gm_web_job/legacy_writer_gate.h"

#include "common/config.h"
#include "common/manager/db_mgr.h"
#include "common/manager/global_data.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/security/policy/checksum.h"
#include "infra/security/policy/service_restrict_manager_abi.h"
#include "infra/log/format/log_manager.h"
#include "old_data/db/avatar_aura/avatar_emblem_outbox_state.h"
#include "old_data/db/core/db_types.h"
#include "old_data/db/core/mysql.h"
#include "old_game/economy/inventory/inventory.h"

#include <cstring>
#include <vector>
#include <zlib.h>

extern int compress_zip(char* destination,
                        unsigned int& destination_length,
                        const char* source,
                        unsigned int source_length);

namespace avatar_emblem_mutation_db {
namespace {

const char kOutboxTable[] = "avatar_emblem_mutation_outbox";
const unsigned int kServerGroupCount = 18u;
const unsigned int kPrimaryRawBytes =
    oldsrv::config::kMainInventoryPrimaryItemCount * sizeof(Inven_Item);
const unsigned int kExpandedRawBytes =
    oldsrv::config::kMainInventoryExpandedItemCount * sizeof(Inven_Item);
const unsigned int kBlobPartBytes = 8000u;
const unsigned int kPrimaryPartCount = 3u;
const unsigned int kExpandedPartCount = 1u;
const uint32_t kCompressedBlobRawSizeMask = 0x3fffffffu;

static_assert(kPrimaryRawBytes + kExpandedRawBytes == kInventoryBytes,
              "outbox inventory projection must cover all 352 slots");
static_assert(sizeof(stAvatarEmblemInfo_t) == 0x1eu,
              "outbox avatar projection must preserve the DB blob width");

struct AvatarProjectionState {
    stAvatarEmblemInfo_t emblem;
    char ipg_agency_no[kIpgAgencyBytes];
    uint16_t slot;
    uint8_t stat;
};

struct EncodedInventoryPostImage {
    std::vector<char> primary;
    std::vector<char> expanded;
};

struct StoredOperation {
    bool exists;
    uint32_t account_id;
    uint32_t charac_no;
    uint32_t avatar_ui_id;
    uint16_t command_id;
    uint8_t mutation_kind;
    uint8_t state;
    uint8_t inventory_sha256[32];
    uint16_t desired_avatar_expansion_slot_count;
    AvatarProjectionState desired_avatar;
};

bool ExecuteLiteral(MySQL* database, const char* statement) {
    return database && database->set_query("%s", statement) &&
           database->exec(true);
}

bool Begin(MySQL* database) {
    return ExecuteLiteral(database, "start transaction");
}

void Rollback(MySQL* database) {
    if (database) (void)ExecuteLiteral(database, "rollback");
}

bool Commit(MySQL* database) {
    return ExecuteLiteral(database, "commit");
}

bool IsZeroBytes(const void* bytes, size_t count) {
    if (!bytes) return false;
    const uint8_t* const cursor = static_cast<const uint8_t*>(bytes);
    for (size_t index = 0u; index < count; ++index) {
        if (cursor[index] != 0u) return false;
    }
    return true;
}

bool IsValidHeader(const RequestHeader& header, Operation operation) {
    if (header.magic != kMessageMagic ||
        header.version != kMessageVersion ||
        header.operation != static_cast<uint8_t>(operation) ||
        header.operation_token == 0ULL || header.server_group < 0 ||
        header.server_group >= static_cast<int32_t>(kServerGroupCount) ||
        header.owner_user_idx < 0 || header.account_id == 0u ||
        header.charac_no == 0u || header.avatar_ui_id == 0u ||
        header.reserved != 0u) {
        return false;
    }
    if (header.command_id == 201u || header.command_id == 206u) {
        return header.avatar_mutation_kind == kAvatarMutationJewelSocket;
    }
    return header.command_id == 202u &&
           header.avatar_mutation_kind == kAvatarMutationDisjointHistory;
}

bool IsValidApplyRequest(const ApplyRequest& request) {
    if (!IsValidHeader(request.header, kOperationApply) ||
        !IsZeroBytes(request.reserved_tail,
                     sizeof(request.reserved_tail)) ||
        request.expected_avatar_expansion_slot_count !=
            request.desired_avatar_expansion_slot_count ||
        request.desired_avatar_expansion_slot_count >
            oldsrv::config::kAvatarInventoryMaximumExpansionSlotCount ||
        request.desired_avatar_expansion_slot_count %
                oldsrv::config::kAvatarInventoryExpansionSlotStep !=
            0u) {
        return false;
    }
    if (request.header.avatar_mutation_kind ==
        kAvatarMutationJewelSocket) {
        return request.expected_avatar_slot == 0u &&
               request.desired_avatar_slot == 0u &&
               request.expected_avatar_stat == 0u &&
               request.desired_avatar_stat == 0u &&
               IsZeroBytes(request.expected_ipg_agency_no,
                           sizeof(request.expected_ipg_agency_no)) &&
               IsZeroBytes(request.desired_ipg_agency_no,
                           sizeof(request.desired_ipg_agency_no));
    }
    return request.expected_avatar_slot == request.desired_avatar_slot &&
           request.desired_avatar_slot <= 0xffu &&
           request.expected_avatar_stat == 0u &&
           request.desired_avatar_stat == 5u;
}

bool MakeInventorySha256(const uint8_t* inventory, uint8_t digest[32]) {
    if (!inventory || !digest) return false;
    CNChecksumSha256 checksum;
    return checksum.MakeChecksumFromMemory(
               const_cast<uint8_t*>(inventory), kInventoryBytes,
               digest, 32) == CHECKSUM_RESULT_OK;
}

bool CompressExact(const uint8_t* raw,
                   unsigned int raw_size,
                   std::vector<char>& encoded) {
    if (!raw || raw_size == 0u) return false;
    encoded.assign(static_cast<size_t>(compressBound(raw_size)) + 4u, 0);
    unsigned int encoded_size =
        static_cast<unsigned int>(encoded.size());
    if (compress_zip(&encoded[0], encoded_size,
                     reinterpret_cast<const char*>(raw), raw_size) != 1 ||
        encoded_size < 4u || encoded_size > encoded.size()) {
        encoded.clear();
        return false;
    }
    encoded.resize(encoded_size);
    return true;
}

bool DecodeExact(const std::vector<char>& encoded,
                 unsigned int raw_size,
                 std::vector<uint8_t>& raw) {
    if (encoded.size() < 4u ||
        encoded.size() > static_cast<size_t>(compressBound(raw_size)) + 4u) {
        return false;
    }
    uint32_t declared_size = 0u;
    std::memcpy(&declared_size, &encoded[0], sizeof(declared_size));
    declared_size &= kCompressedBlobRawSizeMask;
    if (declared_size != raw_size) return false;
    raw.assign(raw_size, 0u);
    uLongf decoded_size = static_cast<uLongf>(raw_size);
    return ::uncompress(reinterpret_cast<Bytef*>(&raw[0]), &decoded_size,
                        reinterpret_cast<const Bytef*>(&encoded[4]),
                        static_cast<uLong>(encoded.size() - 4u)) == Z_OK &&
           decoded_size == static_cast<uLongf>(raw_size);
}

bool EncodePostImage(const uint8_t inventory[kInventoryBytes],
                     EncodedInventoryPostImage& encoded) {
    return CompressExact(inventory, kPrimaryRawBytes, encoded.primary) &&
           CompressExact(inventory + kPrimaryRawBytes,
                         kExpandedRawBytes, encoded.expanded) &&
           encoded.primary.size() <= kBlobPartBytes * kPrimaryPartCount &&
           encoded.expanded.size() <=
               kBlobPartBytes * kExpandedPartCount;
}

bool ReadExactCompressedBlob(MySQL* database,
                             int column,
                             unsigned int raw_size,
                             std::vector<uint8_t>& raw) {
    if (!database || !database->is_valid_data(column)) return false;
    const int encoded_length = database->get_binary_length(column);
    if (encoded_length < 4 ||
        static_cast<uLong>(encoded_length) > compressBound(raw_size) + 4u) {
        return false;
    }
    std::vector<char> encoded(static_cast<size_t>(encoded_length), 0);
    return database->get_binary(column, &encoded[0], encoded_length) &&
           DecodeExact(encoded, raw_size, raw);
}

bool ReadInventoryForUpdate(MySQL* database,
                            uint32_t charac_no,
                            std::vector<uint8_t>& full_inventory,
                            uint16_t& avatar_expansion_slot_count) {
    avatar_expansion_slot_count = 0u;
    if (!database || charac_no == 0u ||
        !database->set_query(
            "seLect i.inventory,e.jewel,"
            "i.avatar_inventory_expansion_slot_count from inventory i join "
            "charac_inven_expand e on e.charac_no=i.charac_no where "
            "i.charac_no=%u limit 2 for update", charac_no) ||
        !database->exec(true) || database->get_n_rows() != 1 ||
        !database->fetch()) {
        return false;
    }
    std::vector<uint8_t> primary;
    std::vector<uint8_t> expanded;
    unsigned int expansion_count = 0u;
    if (!ReadExactCompressedBlob(database, 0, kPrimaryRawBytes, primary) ||
        !ReadExactCompressedBlob(database, 1, kExpandedRawBytes, expanded) ||
        !database->get_uint(2, expansion_count) ||
        expansion_count >
            oldsrv::config::kAvatarInventoryMaximumExpansionSlotCount ||
        expansion_count %
                oldsrv::config::kAvatarInventoryExpansionSlotStep !=
            0u) {
        return false;
    }
    full_inventory.assign(kInventoryBytes, 0u);
    std::memcpy(&full_inventory[0], &primary[0], primary.size());
    std::memcpy(&full_inventory[primary.size()], &expanded[0],
                expanded.size());
    avatar_expansion_slot_count = static_cast<uint16_t>(expansion_count);
    return true;
}

bool ReadAvatarForUpdate(MySQL* database,
                         uint32_t charac_no,
                         uint32_t avatar_ui_id,
                         AvatarProjectionState& projection) {
    std::memset(&projection, 0, sizeof(projection));
    if (!database || charac_no == 0u || avatar_ui_id == 0u ||
        !database->set_query(
            "seLect jewel_socket,ipg_agency_no,slot,stat,to_ipg_agency_no from user_items "
            "where ui_id=%u and charac_no=%u limit 2 for update",
            avatar_ui_id, charac_no) ||
        !database->exec(true) || database->get_n_rows() != 1 ||
        !database->fetch()) {
        return false;
    }
    unsigned int slot = 0u;
    unsigned int stat = 0u;
    if (!database->get_uint(2, slot) || !database->get_uint(3, stat) ||
        slot > 0xffffu || stat > 0xffu) {
        return false;
    }
    // The live avatar manager is loaded from ipg_agency_no, whereas
    // to_ipg_agency_no is written only as the disjoint-history post-image.
    // Comparing an active avatar with the history field rejects a legitimate
    // nonempty source agency / empty history row and forces a disconnect.
    const int agency_column = stat == 0u ? 1 : 4;
    const int emblem_length = database->is_valid_data(0)
        ? database->get_binary_length(0) : 0;
    const int ipg_length = database->is_valid_data(agency_column)
        ? database->get_binary_length(agency_column) : 0;
    if (emblem_length < 0 ||
        emblem_length > static_cast<int>(sizeof(projection.emblem)) ||
        ipg_length < 0 ||
        (stat != 0u &&
         ipg_length > static_cast<int>(sizeof(projection.ipg_agency_no))) ||
        (emblem_length != 0 && !database->get_binary(
            0, &projection.emblem, sizeof(projection.emblem))) ||
        (ipg_length != 0 &&
         !(stat == 0u
               // Match DB_LoadInventory::_GetUserAvatar's get_str(...,24)
               // projection: 23 bytes plus NUL, not an unrelated DB field.
               ? database->get_str(agency_column, projection.ipg_agency_no,
                                    sizeof(projection.ipg_agency_no))
               : database->get_binary(agency_column, projection.ipg_agency_no,
                                      sizeof(projection.ipg_agency_no))))) {
        return false;
    }
    projection.slot = static_cast<uint16_t>(slot);
    projection.stat = static_cast<uint8_t>(stat);
    return true;
}

AvatarProjectionState ExpectedAvatar(const ApplyRequest& request) {
    AvatarProjectionState result;
    std::memset(&result, 0, sizeof(result));
    result.emblem = request.expected_emblem;
    std::memcpy(result.ipg_agency_no, request.expected_ipg_agency_no,
                sizeof(result.ipg_agency_no));
    result.slot = request.expected_avatar_slot;
    result.stat = request.expected_avatar_stat;
    return result;
}

AvatarProjectionState DesiredAvatar(const ApplyRequest& request) {
    AvatarProjectionState result;
    std::memset(&result, 0, sizeof(result));
    result.emblem = request.desired_emblem;
    std::memcpy(result.ipg_agency_no, request.desired_ipg_agency_no,
                sizeof(result.ipg_agency_no));
    result.slot = request.desired_avatar_slot;
    result.stat = request.desired_avatar_stat;
    return result;
}

bool SameAvatarProjection(uint8_t mutation_kind,
                          const AvatarProjectionState& lhs,
                          const AvatarProjectionState& rhs) {
    if (mutation_kind == kAvatarMutationJewelSocket) {
        return std::memcmp(&lhs.emblem, &rhs.emblem,
                           sizeof(lhs.emblem)) == 0;
    }
    return mutation_kind == kAvatarMutationDisjointHistory &&
           lhs.slot == rhs.slot && lhs.stat == rhs.stat &&
           std::memcmp(lhs.ipg_agency_no, rhs.ipg_agency_no,
                       sizeof(lhs.ipg_agency_no)) == 0;
}

bool CharacterBelongsToAccount(MySQL* database,
                               uint32_t account_id,
                               uint32_t charac_no) {
    return database && account_id != 0u && charac_no != 0u &&
           database->set_query(
               "seLect 1 from charac_info where cn12_creation_ready=1 AND charac_no=%u and m_id=%u and delete_flag=0 limit 2", charac_no, account_id) &&
           database->exec(true) && database->get_n_rows() == 1 &&
           database->fetch();
}

bool ReadStoredOperation(MySQL* database,
                         const RequestHeader& header,
                         StoredOperation& stored) {
    std::memset(&stored, 0, sizeof(stored));
    if (!database ||
        !database->set_query(
            "seLect m_id,charac_no,avatar_ui_id,command_id,mutation_kind,"
            "state,desired_inventory_sha,"
            "desired_avatar_expansion_slot_count,desired_emblem,"
            "desired_ipg_agency_no,desired_avatar_slot,desired_avatar_stat "
            "from %s where server_group=%d and operation_token=%llu "
            "limit 2 for update", kOutboxTable, header.server_group,
            static_cast<unsigned long long>(header.operation_token)) ||
        !database->exec(true)) {
        return false;
    }
    if (database->get_n_rows() == 0) return true;
    if (database->get_n_rows() != 1 || !database->fetch()) return false;
    unsigned int command = 0u;
    unsigned int kind = 0u;
    unsigned int state = 0u;
    unsigned int expansion_count = 0u;
    unsigned int slot = 0u;
    unsigned int stat = 0u;
    if (!database->get_uint(0, stored.account_id) ||
        !database->get_uint(1, stored.charac_no) ||
        !database->get_uint(2, stored.avatar_ui_id) ||
        !database->get_uint(3, command) ||
        !database->get_uint(4, kind) ||
        !database->get_uint(5, state) || command > 0xffffu ||
        kind > 0xffu || state > 0xffu ||
        database->get_binary_length(6) != 32 ||
        !database->get_binary(6, stored.inventory_sha256, 32) ||
        !database->get_uint(7, expansion_count) ||
        expansion_count >
            oldsrv::config::kAvatarInventoryMaximumExpansionSlotCount ||
        expansion_count %
                oldsrv::config::kAvatarInventoryExpansionSlotStep !=
            0u ||
        database->get_binary_length(8) >
            static_cast<int>(sizeof(stored.desired_avatar.emblem)) ||
        !database->get_binary(8, &stored.desired_avatar.emblem,
                              sizeof(stored.desired_avatar.emblem)) ||
        database->get_binary_length(9) >
            static_cast<int>(sizeof(stored.desired_avatar.ipg_agency_no)) ||
        !database->get_binary(9, stored.desired_avatar.ipg_agency_no,
                              sizeof(stored.desired_avatar.ipg_agency_no)) ||
        !database->get_uint(10, slot) || !database->get_uint(11, stat) ||
        slot > 0xffffu || stat > 0xffu) {
        return false;
    }
    stored.exists = true;
    stored.command_id = static_cast<uint16_t>(command);
    stored.mutation_kind = static_cast<uint8_t>(kind);
    stored.state = static_cast<uint8_t>(state);
    stored.desired_avatar_expansion_slot_count =
        static_cast<uint16_t>(expansion_count);
    stored.desired_avatar.slot = static_cast<uint16_t>(slot);
    stored.desired_avatar.stat = static_cast<uint8_t>(stat);
    return true;
}

bool StoredOperationMatches(const StoredOperation& stored,
                            const ApplyRequest& request,
                            const uint8_t desired_sha256[32]) {
    const AvatarProjectionState desired = DesiredAvatar(request);
    return stored.exists && stored.account_id == request.header.account_id &&
           stored.charac_no == request.header.charac_no &&
           stored.avatar_ui_id == request.header.avatar_ui_id &&
           stored.command_id == request.header.command_id &&
           stored.mutation_kind == request.header.avatar_mutation_kind &&
           stored.desired_avatar_expansion_slot_count ==
               request.desired_avatar_expansion_slot_count &&
           stored.state <= 2u &&
           std::memcmp(stored.inventory_sha256, desired_sha256, 32) == 0 &&
           SameAvatarProjection(stored.mutation_kind,
                                stored.desired_avatar, desired);
}

bool InsertOutboxRow(MySQL* database,
                     const ApplyRequest& request,
                     const uint8_t desired_sha256[32]) {
    AvatarProjectionState desired = DesiredAvatar(request);
    char* const sha = database->blob_to_str(0,
        const_cast<uint8_t*>(desired_sha256), 32);
    char* const emblem = database->blob_to_str(
        1, &desired.emblem, sizeof(desired.emblem));
    char* const ipg = database->blob_to_str(
        2, desired.ipg_agency_no, sizeof(desired.ipg_agency_no));
    return database->set_query(
               "inSert into %s (server_group,operation_token,m_id,charac_no,"
               "command_id,mutation_kind,avatar_ui_id,desired_inventory_sha,"
               "desired_avatar_expansion_slot_count,desired_emblem,"
               "desired_ipg_agency_no,desired_avatar_slot,"
               "desired_avatar_stat,state,created_at,updated_at) values "
               "(%d,%llu,%u,%u,%u,%u,%u,'%s',%u,'%s','%s',%u,%u,0,now(),now())",
               kOutboxTable, request.header.server_group,
               static_cast<unsigned long long>(
                   request.header.operation_token),
               request.header.account_id, request.header.charac_no,
               static_cast<unsigned int>(request.header.command_id),
               static_cast<unsigned int>(
                   request.header.avatar_mutation_kind),
               request.header.avatar_ui_id, sha,
               static_cast<unsigned int>(
                   request.desired_avatar_expansion_slot_count),
               emblem, ipg,
               static_cast<unsigned int>(desired.slot),
               static_cast<unsigned int>(desired.stat)) &&
           database->exec(true) &&
           database->getAffectedRowCount() == 1u;
}

bool StoreOutboxPart(MySQL* database,
                     const RequestHeader& header,
                     const char* column,
                     const std::vector<char>& encoded,
                     unsigned int part_index) {
    const size_t offset = static_cast<size_t>(part_index) * kBlobPartBytes;
    const size_t remaining = offset < encoded.size()
        ? encoded.size() - offset : 0u;
    const int part_size = static_cast<int>(
        remaining > kBlobPartBytes ? kBlobPartBytes : remaining);
    char empty = 0;
    void* const part = part_size > 0
        ? const_cast<char*>(&encoded[offset]) : static_cast<void*>(&empty);
    char* const escaped = database->blob_to_str(0, part, part_size);
    return database->set_query(
               "upDate %s set %s='%s',updated_at=now() where "
               "server_group=%d and operation_token=%llu and state=0",
               kOutboxTable, column, escaped, header.server_group,
               static_cast<unsigned long long>(header.operation_token)) &&
           database->exec(true) &&
           database->getAffectedRowCount() == 1u;
}

bool StoreEncodedPostImage(MySQL* database,
                           const RequestHeader& header,
                           const EncodedInventoryPostImage& encoded) {
    static const char* const kPrimaryColumns[kPrimaryPartCount] = {
        "desired_primary_0", "desired_primary_1", "desired_primary_2"};
    for (unsigned int part = 0u; part < kPrimaryPartCount; ++part) {
        if (!StoreOutboxPart(database, header, kPrimaryColumns[part],
                             encoded.primary, part)) {
            return false;
        }
    }
    return StoreOutboxPart(database, header, "desired_expanded_0",
                           encoded.expanded, 0u);
}

bool WriteEncodedColumn(MySQL* database,
                        const char* table,
                        const char* column,
                        uint32_t charac_no,
                        const std::vector<char>& encoded) {
    if (!database || !table || !column || charac_no == 0u ||
        encoded.empty()) {
        return false;
    }
    for (size_t offset = 0u; offset < encoded.size();
         offset += kBlobPartBytes) {
        const size_t remaining = encoded.size() - offset;
        const int part_size = static_cast<int>(
            remaining > kBlobPartBytes ? kBlobPartBytes : remaining);
        char* const escaped = database->blob_to_str(
            0, const_cast<char*>(&encoded[offset]), part_size);
        const bool query_ok = offset == 0u
            ? database->set_query(
                  "upDate %s set %s='%s' where charac_no=%u",
                  table, column, escaped, charac_no)
            : database->set_query(
                  "upDate %s set %s=concat(%s,'%s') where charac_no=%u",
                  table, column, column, escaped, charac_no);
        if (!query_ok || !database->exec(true)) return false;
    }
    return true;
}

bool WriteInventoryPostImage(MySQL* database,
                             uint32_t charac_no,
                             const EncodedInventoryPostImage& encoded,
                             uint16_t avatar_expansion_slot_count) {
    return WriteEncodedColumn(database, "inventory", "inventory",
                              charac_no, encoded.primary) &&
           database->set_query(
               "upDate inventory set "
               "avatar_inventory_expansion_slot_count=%u where charac_no=%u",
               static_cast<unsigned int>(avatar_expansion_slot_count),
               charac_no) &&
           database->exec(true) &&
           WriteEncodedColumn(database, "charac_inven_expand", "jewel",
                              charac_no, encoded.expanded);
}

bool WriteAvatarPostImage(MySQL* database,
                          uint32_t charac_no,
                          uint32_t avatar_ui_id,
                          uint8_t mutation_kind,
                          const AvatarProjectionState& desired) {
    if (!database || charac_no == 0u || avatar_ui_id == 0u) return false;
    if (mutation_kind == kAvatarMutationJewelSocket) {
        char* const emblem = database->blob_to_str(
            0, const_cast<stAvatarEmblemInfo_t*>(&desired.emblem),
            sizeof(desired.emblem));
        return database->set_query(
                   "upDate user_items set jewel_socket='%s' where "
                   "ui_id=%u and charac_no=%u", emblem, avatar_ui_id,
                   charac_no) && database->exec(true);
    }
    if (mutation_kind != kAvatarMutationDisjointHistory ||
        desired.slot > 0xffu || desired.stat != 5u) {
        return false;
    }
    char* const ipg = database->blob_to_str(
        0, const_cast<char*>(desired.ipg_agency_no),
        sizeof(desired.ipg_agency_no));
    return database->set_query(
               "upDate user_items set to_ipg_agency_no='%s',stat=%u,slot=%u,"
               "m_time=now() where ui_id=%u and charac_no=%u",
               ipg, static_cast<unsigned int>(desired.stat),
               static_cast<unsigned int>(desired.slot), avatar_ui_id,
               charac_no) && database->exec(true);
}

bool MarkApplied(MySQL* database, const RequestHeader& header) {
    if (!database->set_query(
               "upDate %s set state=1,applied_at=now(),updated_at=now() "
               "where server_group=%d and operation_token=%llu and state=0",
               kOutboxTable, header.server_group,
               static_cast<unsigned long long>(header.operation_token)) ||
        !database->exec(true)) {
        return false;
    }
    const unsigned long long affected = database->getAffectedRowCount();
    if (affected == 1u) return true;
    if (affected != 0u ||
        !database->set_query(
            "seLect state from %s where server_group=%d and "
            "operation_token=%llu limit 2", kOutboxTable,
            header.server_group,
            static_cast<unsigned long long>(header.operation_token)) ||
        !database->exec(true) || database->get_n_rows() != 1 ||
        !database->fetch()) {
        return false;
    }
    unsigned int state = 0u;
    return database->get_uint(0, state) &&
           (state == 1u || state == 2u);
}

ResultCode
ApplyDurableMutation(MySQL* identity_database, MySQL* database, const ApplyRequest& request) {
  gm_web_job_legacy::WriteGuard gm_guard;
  if (!gm_guard.AcquireExact(identity_database,
                             request.header.server_group,
                             request.header.account_id,
                             request.header.charac_no) ||
      !gm_guard.CoversDatabase(database))
    return kResultRecoveryPending;
  uint8_t desired_sha256[32] = {};
  EncodedInventoryPostImage encoded;
  if (!identity_database || !database ||
      !MakeInventorySha256(request.desired_inventory, desired_sha256) ||
      !EncodePostImage(request.desired_inventory, encoded) ||
      !CharacterBelongsToAccount(
          identity_database, request.header.account_id, request.header.charac_no) ||
      !Begin(database)) {
    return kResultDatabaseFailure;
  }

  StoredOperation stored;
  std::vector<uint8_t> current_inventory;
  uint16_t current_avatar_expansion_slot_count = 0u;
  AvatarProjectionState current_avatar;
  if (!ReadStoredOperation(database, request.header, stored) ||
      !ReadInventoryForUpdate(database,
                              request.header.charac_no,
                              current_inventory,
                              current_avatar_expansion_slot_count) ||
      !ReadAvatarForUpdate(
          database, request.header.charac_no, request.header.avatar_ui_id, current_avatar)) {
    Rollback(database);
    return kResultDatabaseFailure;
  }

  avatar_emblem_outbox_state::PersistedImageRelation inventory_relation =
      avatar_emblem_outbox_state::kImageConflict;
  if (std::memcmp(&current_inventory[0], request.expected_inventory, kInventoryBytes) == 0 &&
      current_avatar_expansion_slot_count == request.expected_avatar_expansion_slot_count) {
    inventory_relation = avatar_emblem_outbox_state::kImageMatchesExpected;
  } else if (std::memcmp(&current_inventory[0], request.desired_inventory, kInventoryBytes) == 0 &&
             current_avatar_expansion_slot_count == request.desired_avatar_expansion_slot_count) {
    inventory_relation = avatar_emblem_outbox_state::kImageMatchesDesired;
  }
  const AvatarProjectionState expected_avatar = ExpectedAvatar(request);
  const AvatarProjectionState desired_avatar = DesiredAvatar(request);
  const bool stored_matches = StoredOperationMatches(stored, request, desired_sha256);
  const avatar_emblem_outbox_state::ApplyDecision decision =
      avatar_emblem_outbox_state::DecideApply(
          stored.exists,
          stored_matches,
          static_cast<unsigned int>(stored.state),
          inventory_relation,
          SameAvatarProjection(
              request.header.avatar_mutation_kind, current_avatar, expected_avatar),
          SameAvatarProjection(
              request.header.avatar_mutation_kind, current_avatar, desired_avatar));
  if (decision == avatar_emblem_outbox_state::kAcceptAlreadyApplied) {
    if (!Commit(database)) {
      Rollback(database);
      // The durable state-1/2 row and its post-image still own the
      // operation even when this read-only commit is ambiguous.
      return kResultRecoveryPending;
    }
    return kResultSuccess;
  }
  if (decision == avatar_emblem_outbox_state::kRejectApply) {
    LogManager::logFormat(
        1,
        __FILE__,
        __FUNCTION__,
        __LINE__,
        "[AVATAR_TX][COMPARE_REJECT] cmd=%u charac=%u stored=%d inventory_relation=%d "
        "avatar_before=%d avatar_after=%d actual_slot=%u expected_slot=%u actual_stat=%u expected_stat=%u",
        static_cast<unsigned int>(request.header.command_id),
        request.header.charac_no,
        stored.exists ? 1 : 0,
        static_cast<int>(inventory_relation),
        SameAvatarProjection(request.header.avatar_mutation_kind, current_avatar, expected_avatar)
            ? 1
            : 0,
        SameAvatarProjection(request.header.avatar_mutation_kind, current_avatar, desired_avatar)
            ? 1
            : 0,
        static_cast<unsigned int>(current_avatar.slot),
        static_cast<unsigned int>(expected_avatar.slot),
        static_cast<unsigned int>(current_avatar.stat),
        static_cast<unsigned int>(expected_avatar.stat));
    Rollback(database);
    // A state-0 row is an already-owned durable intent.  It may not be
    // converted into a normal command error because login recovery is
    // obligated to finish that intent.
    return stored.exists ? kResultRecoveryPending : kResultStateConflict;
  }

  if (decision == avatar_emblem_outbox_state::kApplyDesiredImage) {
    // Only the outbox is required to be transactional/InnoDB.  The 0828
    // schemas may keep inventory/user_items as MyISAM, so first commit a
    // complete state-0 post-image and only then perform idempotent domain
    // writes.  Any later failure is recovered from that durable owner.
    if (!InsertOutboxRow(database, request, desired_sha256) ||
        !StoreEncodedPostImage(database, request.header, encoded) || !Commit(database)) {
      Rollback(database);
      // COMMIT can fail after the server accepted it.  Treat the result
      // as ambiguous/durable and force login recovery, never an error
      // response that would invite a duplicate retry.
      return kResultRecoveryPending;
    }
  } else if (decision == avatar_emblem_outbox_state::kResumeDurableIntent) {
    if (!Commit(database)) {
      Rollback(database);
      return kResultRecoveryPending;
    }
  } else {
    Rollback(database);
    return kResultRecoveryPending;
  }

  // The state-0 row is now the durable owner.  Apply each projection only
  // when it is still at the expected image; a partial previous attempt is
  // already accepted when it equals the desired image.
  if ((inventory_relation != avatar_emblem_outbox_state::kImageMatchesDesired &&
       (inventory_relation != avatar_emblem_outbox_state::kImageMatchesExpected ||
        !WriteInventoryPostImage(database,
                                 request.header.charac_no,
                                 encoded,
                                 request.desired_avatar_expansion_slot_count))) ||
      (!SameAvatarProjection(request.header.avatar_mutation_kind, current_avatar, desired_avatar) &&
       (!SameAvatarProjection(
            request.header.avatar_mutation_kind, current_avatar, expected_avatar) ||
        !WriteAvatarPostImage(database,
                              request.header.charac_no,
                              request.header.avatar_ui_id,
                              request.header.avatar_mutation_kind,
                              desired_avatar)))) {
    return kResultRecoveryPending;
  }

  // Do not acknowledge a write merely because the SQL call returned true.
  // Re-read both post-images exactly, then advance state 0 -> 1.
  std::vector<uint8_t> verified_inventory;
  uint16_t verified_avatar_expansion_slot_count = 0u;
  AvatarProjectionState verified_avatar;
  if (!ReadInventoryForUpdate(database,
                              request.header.charac_no,
                              verified_inventory,
                              verified_avatar_expansion_slot_count) ||
      !ReadAvatarForUpdate(
          database, request.header.charac_no, request.header.avatar_ui_id, verified_avatar) ||
      std::memcmp(&verified_inventory[0], request.desired_inventory, kInventoryBytes) != 0 ||
      verified_avatar_expansion_slot_count != request.desired_avatar_expansion_slot_count ||
      !SameAvatarProjection(request.header.avatar_mutation_kind, verified_avatar, desired_avatar) ||
      !MarkApplied(database, request.header)) {
    return kResultRecoveryPending;
  }
  return gm_guard.Finish(true) ? kResultSuccess : kResultRecoveryPending;
}


bool FinalizeDurableMutation(MySQL* database,
                             const RequestHeader& header) {
    if (!database || !Begin(database) ||
        !database->set_query(
            "upDate %s set state=2,acknowledged_at=now(),updated_at=now() "
            "where server_group=%d and operation_token=%llu and "
            "m_id=%u and charac_no=%u and command_id=%u and "
            "mutation_kind=%u and avatar_ui_id=%u and state=1",
            kOutboxTable, header.server_group,
            static_cast<unsigned long long>(header.operation_token),
            header.account_id, header.charac_no,
            static_cast<unsigned int>(header.command_id),
            static_cast<unsigned int>(header.avatar_mutation_kind),
            header.avatar_ui_id) ||
        !database->exec(true)) {
        Rollback(database);
        return false;
    }
    const unsigned long long affected = database->getAffectedRowCount();
    if (affected > 1u) {
        Rollback(database);
        return false;
    }
    if (affected == 0u) {
        if (!database->set_query(
                "seLect state from %s where server_group=%d and "
                "operation_token=%llu and m_id=%u and charac_no=%u and "
                "command_id=%u and mutation_kind=%u and avatar_ui_id=%u "
                "limit 2 for update", kOutboxTable,
                header.server_group,
                static_cast<unsigned long long>(header.operation_token),
                header.account_id, header.charac_no,
                static_cast<unsigned int>(header.command_id),
                static_cast<unsigned int>(header.avatar_mutation_kind),
                header.avatar_ui_id) ||
            !database->exec(true) || database->get_n_rows() != 1 ||
            !database->fetch()) {
            Rollback(database);
            return false;
        }
        unsigned int state = 0u;
        if (!database->get_uint(0, state) || state != 2u) {
            Rollback(database);
            return false;
        }
    }
    if (!Commit(database)) {
        Rollback(database);
        return false;
    }
    return true;
}

bool QueueResult(const Result& result) {
    StreamPool* const pool = GlobalData::stream_pool();
    MsgQueueMgr* const queues = GlobalData::msgq_mgr();
    if (!pool || !queues) return false;
    Stream* const stream = pool->Acquire(__FILE__, __LINE__);
    if (!stream) return false;
    CStreamGuard guard(stream, true);
    Taiwan::internal_stream(guard, kTaiwanInnerCode, -1);
    Result* const output = reinterpret_cast<Result*>(
        guard.GetInBufferUntyped(static_cast<int>(sizeof(Result))));
    if (!output) return false;
    *output = result;
    return queues->put(MsgQueueMgr::DISPATCH_Q, guard) == 1;
}

bool QueueFeatureRequestBytes(const void* request, int bytes, int user_idx) {
    BigStreamPool* const pool = GlobalData::big_stream_pool();
    MsgQueueMgr* const queues = GlobalData::msgq_mgr();
    if (!pool || !queues || !request || bytes <= 0) return false;
    Stream* const stream = pool->Acquire(__FILE__, __LINE__);
    if (!stream) return false;
    CStreamGuard guard(stream, true);
    Taiwan::internal_stream(guard, kTaiwanInnerCode, user_idx);
    void* const output = guard.GetInBufferUntyped(bytes);
    if (!output) return false;
    std::memcpy(output, request, static_cast<size_t>(bytes));
    return queues->put(MsgQueueMgr::FEATURE_DB_Q, guard) == 1;
}

bool QueueLegacyBarrier(const ApplyRequest& request) {
    BigStreamPool* const pool = GlobalData::big_stream_pool();
    MsgQueueMgr* const queues = GlobalData::msgq_mgr();
    if (!pool || !queues) return false;
    Stream* const stream = pool->Acquire(__FILE__, __LINE__);
    if (!stream) return false;
    CStreamGuard guard(stream, true);
    *guard << static_cast<int>(kLegacyBarrierSignal);
    *guard << request.header.owner_user_idx;
    void* const output = guard.GetInBufferUntyped(
        static_cast<int>(sizeof(request)));
    if (!output) return false;
    std::memcpy(output, &request, sizeof(request));
    // DB_Q is FIFO.  Reaching the barrier proves that all earlier generic
    // inventory saves have completed.  HasPendingUser simultaneously blocks
    // later generic saves until this mutation resolves.
    return queues->put(MsgQueueMgr::DB_Q, guard) == 1;
}

bool ReadOutboxParts(MySQL* database,
                     int first_column,
                     EncodedInventoryPostImage& encoded) {
    encoded.primary.clear();
    encoded.expanded.clear();
    bool saw_empty_primary = false;
    for (unsigned int part = 0u; part < kPrimaryPartCount; ++part) {
        const int column = first_column + static_cast<int>(part);
        const int length = database->is_valid_data(column)
            ? database->get_binary_length(column) : 0;
        if (length < 0 || length > static_cast<int>(kBlobPartBytes) ||
            (saw_empty_primary && length != 0)) {
            return false;
        }
        if (length == 0) {
            saw_empty_primary = true;
            continue;
        }
        const size_t old_size = encoded.primary.size();
        encoded.primary.resize(old_size + static_cast<size_t>(length));
        if (!database->get_binary(column, &encoded.primary[old_size],
                                  length)) {
            return false;
        }
    }
    const int expanded_column =
        first_column + static_cast<int>(kPrimaryPartCount);
    const int expanded_length = database->is_valid_data(expanded_column)
        ? database->get_binary_length(expanded_column) : 0;
    if (encoded.primary.empty() || expanded_length <= 0 ||
        expanded_length > static_cast<int>(kBlobPartBytes)) {
        return false;
    }
    encoded.expanded.resize(static_cast<size_t>(expanded_length));
    return database->get_binary(expanded_column, &encoded.expanded[0],
                                expanded_length);
}

bool RecoverOne(MySQL* database, int server_group, uint32_t charac_no, bool& found) {
  found = false;
  gm_web_job_legacy::WriteGuard gm_guard;
  if (!gm_guard.AcquireForCharacter(server_group, charac_no) || !gm_guard.CoversDatabase(database))
    return false;
  if (!database || !Begin(database) ||
      !database->set_query("seLect operation_token,mutation_kind,avatar_ui_id,"
                           "desired_inventory_sha,desired_avatar_expansion_slot_count,"
                           "desired_emblem,desired_ipg_agency_no,"
                           "desired_avatar_slot,desired_avatar_stat,desired_primary_0,"
                           "desired_primary_1,desired_primary_2,desired_expanded_0 from %s "
                           "where server_group=%d and charac_no=%u and state in (0,1) "
                           "order by "
                           "operation_token limit 1 for update",
                           kOutboxTable,
                           server_group,
                           charac_no) ||
      !database->exec(true)) {
    Rollback(database);
    return false;
  }
  if (database->get_n_rows() == 0) {
    if (!Commit(database)) {
      Rollback(database);
      return false;
    }
    return true;
  }
  if (database->get_n_rows() != 1 || !database->fetch()) {
    Rollback(database);
    return false;
  }
  unsigned long long operation_token = 0ULL;
  unsigned int mutation_kind = 0u;
  unsigned int avatar_ui_id = 0u;
  unsigned int avatar_expansion_slot_count = 0u;
  unsigned int avatar_slot = 0u;
  unsigned int avatar_stat = 0u;
  uint8_t stored_sha[32] = {};
  AvatarProjectionState desired_avatar;
  std::memset(&desired_avatar, 0, sizeof(desired_avatar));
  EncodedInventoryPostImage encoded;
  if (!database->get_ulonglong(0, operation_token) || operation_token == 0ULL ||
      !database->get_uint(1, mutation_kind) || !database->get_uint(2, avatar_ui_id) ||
      mutation_kind > 0xffu || avatar_ui_id == 0u || database->get_binary_length(3) != 32 ||
      !database->get_binary(3, stored_sha, 32) ||
      !database->get_uint(4, avatar_expansion_slot_count) ||
      avatar_expansion_slot_count > oldsrv::config::kAvatarInventoryMaximumExpansionSlotCount ||
      avatar_expansion_slot_count % oldsrv::config::kAvatarInventoryExpansionSlotStep != 0u ||
      database->get_binary_length(5) > static_cast<int>(sizeof(desired_avatar.emblem)) ||
      !database->get_binary(5, &desired_avatar.emblem, sizeof(desired_avatar.emblem)) ||
      database->get_binary_length(6) > static_cast<int>(sizeof(desired_avatar.ipg_agency_no)) ||
      !database->get_binary(
          6, desired_avatar.ipg_agency_no, sizeof(desired_avatar.ipg_agency_no)) ||
      !database->get_uint(7, avatar_slot) || !database->get_uint(8, avatar_stat) ||
      avatar_slot > 0xffffu || avatar_stat > 0xffu || !ReadOutboxParts(database, 9, encoded)) {
    Rollback(database);
    return false;
  }
  desired_avatar.slot = static_cast<uint16_t>(avatar_slot);
  desired_avatar.stat = static_cast<uint8_t>(avatar_stat);
  std::vector<uint8_t> primary;
  std::vector<uint8_t> expanded;
  uint8_t desired_inventory[kInventoryBytes] = {};
  uint8_t actual_sha[32] = {};
  if (!DecodeExact(encoded.primary, kPrimaryRawBytes, primary) ||
      !DecodeExact(encoded.expanded, kExpandedRawBytes, expanded)) {
    Rollback(database);
    return false;
  }
  std::memcpy(desired_inventory, &primary[0], primary.size());
  std::memcpy(desired_inventory + primary.size(), &expanded[0], expanded.size());
  if (!MakeInventorySha256(desired_inventory, actual_sha) ||
      std::memcmp(actual_sha, stored_sha, 32) != 0) {
    Rollback(database);
    return false;
  }

  // Never require the current mixed-engine image to be decodable here.  A
  // previous chunked inventory UPDATE may have failed after replacing only
  // the first chunk; the durable post-image is precisely the repair source.
  // Rewriting both projections is idempotent and is followed by exact
  // decode/readback before the outbox can advance to state 2.
  if (!WriteInventoryPostImage(
          database, charac_no, encoded, static_cast<uint16_t>(avatar_expansion_slot_count)) ||
      !WriteAvatarPostImage(
          database, charac_no, avatar_ui_id, static_cast<uint8_t>(mutation_kind), desired_avatar)) {
    // The outbox remains state 0/1.  MyISAM domain writes may have
    // partially succeeded, but the next recovery pass is idempotent.
    Rollback(database);
    return false;
  }
  std::vector<uint8_t> verified_inventory;
  uint16_t verified_avatar_expansion_slot_count = 0u;
  AvatarProjectionState verified_avatar;
  if (!ReadInventoryForUpdate(
          database, charac_no, verified_inventory, verified_avatar_expansion_slot_count) ||
      !ReadAvatarForUpdate(database, charac_no, avatar_ui_id, verified_avatar) ||
      std::memcmp(&verified_inventory[0], desired_inventory, kInventoryBytes) != 0 ||
      verified_avatar_expansion_slot_count != avatar_expansion_slot_count ||
      !SameAvatarProjection(static_cast<uint8_t>(mutation_kind), verified_avatar, desired_avatar) ||
      !database->set_query("upDate %s set state=2,applied_at=coalesce(applied_at,now()),"
                           "replayed_at=now(),updated_at=now() where server_group=%d and "
                           "operation_token=%llu and state in (0,1)",
                           kOutboxTable,
                           server_group,
                           operation_token) ||
      !database->exec(true) || database->getAffectedRowCount() != 1u || !Commit(database)) {
    Rollback(database);
    return false;
  }
  found = true;
  return gm_guard.Finish(true);
}


}  // namespace

DBAvatarEmblemMutationOutbox::DBAvatarEmblemMutationOutbox()
    : TaiwanInterfaceDBDispatcher(
          static_cast<TaiwanInternalPack::T>(kTaiwanInnerCode)) {}

DBAvatarEmblemMutationOutbox::~DBAvatarEmblemMutationOutbox() {}

DBAvatarEmblemMutationBarrier::DBAvatarEmblemMutationBarrier() {}

DBAvatarEmblemMutationBarrier::~DBAvatarEmblemMutationBarrier() {}

bool DBAvatarEmblemMutationBarrier::dispatch(int signal,
                                             int user_idx,
                                             Stream* stream) {
    if (signal != kLegacyBarrierSignal || !stream || user_idx < 0 ||
        stream->length() != static_cast<int>(sizeof(ApplyRequest))) {
        return false;
    }
    ApplyRequest request;
    std::memset(&request, 0, sizeof(request));
    if (stream->get_binary(&request, sizeof(request)) != 1 ||
        stream->length() != 0 || !IsValidApplyRequest(request) ||
        request.header.owner_user_idx != user_idx) {
        return false;
    }
    Result result;
    std::memset(&result, 0, sizeof(result));
    result.magic = kMessageMagic;
    result.version = kMessageVersion;
    result.result = kResultDatabaseFailure;
    result.operation = kOperationApply;
    result.operation_token = request.header.operation_token;
    result.owner_user_idx = request.header.owner_user_idx;
    result.account_id = request.header.account_id;
    result.charac_no = request.header.charac_no;
    result.command_id = request.header.command_id;
    // Execute the durable apply inside the legacy DB_Q FIFO owner.  A later
    // disconnect/login signal-8 request is therefore guaranteed to observe
    // either the complete state-0/1 row or the final domain post-image; it can
    // never overtake a merely-forwarded feature-worker request.
    MySQL* const identity_database = GlobalData::s_db_mgr
        ? GlobalData::s_db_mgr->GetDBHandleExact(
              DB_HANDLE_2,
              static_cast<ENUM_SERVER_GROUP>(request.header.server_group))
        : 0;
    MySQL* const database = GlobalData::s_db_mgr
        ? GlobalData::s_db_mgr->GetDBHandleExact(
              DB_HANDLE_3,
              static_cast<ENUM_SERVER_GROUP>(request.header.server_group))
        : 0;
    if (identity_database && database) {
        result.result = static_cast<uint8_t>(ApplyDurableMutation(
            identity_database, database, request));
    }
    return QueueResult(result);
}

bool DBAvatarEmblemMutationOutbox::QueueApply(
    const ApplyRequest& request) {
    return IsValidApplyRequest(request) &&
           QueueLegacyBarrier(request);
}

bool DBAvatarEmblemMutationOutbox::QueueFinalize(
    const RequestHeader& applied_header) {
    FinalizeRequest request;
    std::memset(&request, 0, sizeof(request));
    request.header = applied_header;
    request.header.operation = kOperationFinalize;
    return IsValidHeader(request.header, kOperationFinalize) &&
           QueueFeatureRequestBytes(
               &request, static_cast<int>(sizeof(request)),
               request.header.owner_user_idx);
}

int DBAvatarEmblemMutationOutbox::dispatch(int signal,
                                           int user_idx,
                                           Stream* stream) {
    (void)signal;
    (void)user_idx;
    if (!stream) return 0;
    if (stream->length() == static_cast<int>(sizeof(FinalizeRequest))) {
        FinalizeRequest request;
        std::memset(&request, 0, sizeof(request));
        if (stream->get_binary(&request, sizeof(request)) != 1 ||
            stream->length() != 0 ||
            !IsValidHeader(request.header, kOperationFinalize)) {
            return 0;
        }
        MySQL* const database = GlobalData::s_db_mgr
            ? GlobalData::s_db_mgr->GetDBHandleExact(
                  DB_HANDLE_FEATURE_DB3,
                  static_cast<ENUM_SERVER_GROUP>(
                      request.header.server_group))
            : 0;
        return database && FinalizeDurableMutation(database, request.header)
            ? 1 : 0;
    }
    return 0;
}

bool RecoverPendingForCharacter(int server_group, uint32_t charac_no) {
    if (!GlobalData::s_db_mgr || server_group < 0 ||
        server_group >= static_cast<int>(kServerGroupCount) ||
        charac_no == 0u) {
        return false;
    }
    // Login runs on the legacy DB worker.  Its own DB_HANDLE_3 connection is
    // intentionally used here; sharing the feature worker's handle across
    // threads would violate the native MySQL owner boundary.
    MySQL* const database = GlobalData::s_db_mgr->GetDBHandleExact(
        DB_HANDLE_3, static_cast<ENUM_SERVER_GROUP>(server_group));
    if (!database) return false;
    for (unsigned int replay = 0u; replay < 64u; ++replay) {
        bool found = false;
        if (!RecoverOne(database, server_group, charac_no, found)) {
            return false;
        }
        if (!found) return true;
    }
    return false;
}

}  // namespace avatar_emblem_mutation_db
