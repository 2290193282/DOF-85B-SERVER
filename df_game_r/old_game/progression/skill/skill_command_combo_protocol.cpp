#include "old_game/progression/skill/skill_command_combo_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace skill_command_combo_protocol {
namespace {

enum {
    kComboSkillTreeCount = 2,
};

static_assert(ENUM_CMDPACKET_CHANGE_ANOTHER_SKILL_TREE == 260,
              "change-another-skill-tree command id changed");
static_assert(ENUM_CMDPACKET_SKILL_COMMAND_CUSTOMIZING == 331,
              "skill-command-customizing command id changed");
static_assert(ENUM_CMDPACKET_SKILL_COMMAND_ALL_DEFAULT == 332,
              "skill-command-all-default command id changed");
static_assert(ENUM_CMDPACKET_REFUND_SKILL == 427,
              "refund-skill command id changed");
static_assert(ENUM_CMDPACKET_COMBO_SKILL_EXTENSION_QUICK_SLOT_RESET == 511,
              "combo quick-slot reset command id changed");
static_assert(ENUM_NOTIPACKET_SKILL_INIT == 426,
              "skill-init notification id changed");
static_assert(ENUM_NOTIPACKET_COMBO_SKILL_INFO == 446,
              "combo-skill-info notification id changed");

class PacketCursorRollback {
public:
    explicit PacketCursorRollback(PacketBuf& packet)
        : packet_(packet), original_index_(packet.get_index()), committed_(false) {}

    ~PacketCursorRollback() {
        if (!committed_) {
            packet_.set_index(original_index_);
        }
    }

    void Commit() { committed_ = true; }

private:
    PacketCursorRollback(const PacketCursorRollback&);
    PacketCursorRollback& operator=(const PacketCursorRollback&);

    PacketBuf& packet_;
    int original_index_;
    bool committed_;
};

bool FinalizeAndCommit(PacketGuard& destination,
                       PacketGuard& scratch,
                       int expected_body_size) {
    if (!destination.get() || !scratch.get() || expected_body_size < 0 ||
        scratch.get_index() !=
            PacketBuf::PACKET_HEADER_SIZE + expected_body_size ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }

    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool IsCommonSkillCommand(int command) {
    return command == ENUM_CMDPACKET_SKILL_COMMAND_CUSTOMIZING ||
           command == ENUM_CMDPACKET_SKILL_COMMAND_ALL_DEFAULT ||
           command ==
               ENUM_CMDPACKET_COMBO_SKILL_EXTENSION_QUICK_SLOT_RESET;
}

}  // namespace

bool ReadChangeAnotherSkillTreeRequest(
    PacketBuf& packet,
    ChangeAnotherSkillTreeRequest* request) {
    if (!request) {
        return false;
    }
    PacketCursorRollback cursor(packet);
    unsigned char skill_tree_index = 0u;
    if (packet.get_byte(skill_tree_index) != 1 ||
        !packet.is_business_read_complete(4)) {
        return false;
    }
    request->skill_tree_index = static_cast<uint8_t>(skill_tree_index);
    cursor.Commit();
    return true;
}

bool ReadSkillCommandCustomizingRequest(PacketBuf& packet,
                                        SkillCommandCustomizingRequest* request) {
    if (!request) {
        return false;
    }
    PacketCursorRollback cursor(packet);
    unsigned char request_count = 0u;
    if (packet.get_byte(request_count) != 1 ||
        request_count > kMaximumSkillCommandRequests) {
        return false;
    }

    SkillCommandCustomizingRequest parsed = {};
    parsed.request_count = static_cast<uint8_t>(request_count);
    for (unsigned int index = 0u; index < request_count; ++index) {
        unsigned short skill_index = 0u;
        unsigned char command_length = 0u;
        if (packet.get_short(skill_index) != 1 ||
            packet.get_byte(command_length) != 1 ||
            command_length > kMaximumSkillCommandLength) {
            return false;
        }
        parsed.requests[index].skill_index =
            static_cast<uint16_t>(skill_index);
        parsed.requests[index].command_length =
            static_cast<uint8_t>(command_length);
        for (unsigned int command_index = 0u;
             command_index < command_length;
             ++command_index) {
            unsigned char command_key = 0u;
            if (packet.get_byte(command_key) != 1) {
                return false;
            }
            parsed.requests[index].command[command_index] =
                static_cast<uint8_t>(command_key);
        }
    }
    if (!packet.is_business_read_complete()) {
        return false;
    }

    *request = parsed;
    cursor.Commit();
    return true;
}

bool ReadEmptySkillCommandRequest(PacketBuf& packet) {
    return packet.is_business_read_complete();
}

bool ReadRefundSkillRequest(PacketBuf& packet, RefundSkillRequest* request) {
    if (!request) {
        return false;
    }
    PacketCursorRollback cursor(packet);
    unsigned int refund_item_id = 0u;
    unsigned char skill_tree_index = 0u;
    unsigned char skill_index = 0u;
    unsigned char refund_count = 0u;
    if (packet.get_int(refund_item_id) != 1 ||
        packet.get_byte(skill_tree_index) != 1 ||
        packet.get_byte(skill_index) != 1 ||
        packet.get_byte(refund_count) != 1 ||
        !packet.is_business_read_complete()) {
        return false;
    }

    request->refund_item_id = static_cast<uint32_t>(refund_item_id);
    request->skill_tree_index = static_cast<uint8_t>(skill_tree_index);
    request->skill_index = static_cast<uint8_t>(skill_index);
    request->refund_count = static_cast<uint8_t>(refund_count);
    cursor.Commit();
    return true;
}

bool ReadComboSkillQuickSlotResetRequest(
    PacketBuf& packet,
    ComboSkillQuickSlotResetRequest* request) {
    if (!request) {
        return false;
    }
    PacketCursorRollback cursor(packet);
    unsigned char skill_tree_index = 0u;
    if (packet.get_byte(skill_tree_index) != 1 ||
        !packet.is_business_read_complete()) {
        return false;
    }
    request->skill_tree_index = static_cast<uint8_t>(skill_tree_index);
    cursor.Commit();
    return true;
}

bool BuildChangeAnotherSkillTreeResponse(PacketGuard& destination,
                                         bool success,
                                         uint8_t error_code,
                                         uint8_t skill_tree_index) {
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_CMDPACKET,
                           ENUM_CMDPACKET_CHANGE_ANOTHER_SKILL_TREE) != 1 ||
        scratch.put_byte(success ? 1 : 0) != 1 ||
        scratch.put_byte(static_cast<int>(
            success ? skill_tree_index : error_code)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch, 2);
}

bool BuildCommonSkillCommandResponse(PacketGuard& destination,
                                     int command,
                                     bool success,
                                     uint8_t error_code) {
    if (!IsCommonSkillCommand(command)) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_CMDPACKET, command) != 1 ||
        scratch.put_byte(success ? 1 : 0) != 1 ||
        (!success &&
         scratch.put_byte(static_cast<int>(error_code)) != 1)) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch, success ? 1 : 2);
}

bool BuildRefundSkillResponse(PacketGuard& destination,
                              const RefundSkillResponse& result) {
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_CMDPACKET,
                           ENUM_CMDPACKET_REFUND_SKILL) != 1) {
        return false;
    }
    if (!result.success) {
        if (scratch.put_byte(0) != 1 ||
            scratch.put_byte(result.error_code) != 1) {
            return false;
        }
        return FinalizeAndCommit(destination, scratch, 2);
    }

    if (scratch.put_byte(1) != 1 ||
        scratch.put_byte(static_cast<int>(result.special_skill)) != 1 ||
        scratch.put_byte(static_cast<int>(result.skill_tree_index)) != 1 ||
        scratch.put_short(static_cast<int>(result.remaining_points)) != 1 ||
        scratch.put_byte(result.skill_slot) != 1 ||
        scratch.put_byte(static_cast<int>(result.skill_index)) != 1 ||
        scratch.put_byte(static_cast<int>(result.skill_level)) != 1 ||
        scratch.put_int(static_cast<int>(result.refund_item_id)) != 1 ||
        scratch.put_byte(static_cast<int>(result.refund_count)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch, 13);
}

bool BuildSkillInitNotification(PacketGuard& destination) {
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_SKILL_INIT) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch, 0);
}

bool BuildComboSkillInfoNotification(PacketGuard& destination,
                                     bool replace_existing_state,
                                     AppendComboSkillTrees append_trees,
                                     const void* context) {
    if (!append_trees || !context) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_COMBO_SKILL_INFO) != 1 ||
        scratch.put_byte(replace_existing_state ? 1 : 0) != 1 ||
        scratch.put_byte(kComboSkillTreeCount) != 1 ||
        append_trees(scratch, context) != 1) {
        return false;
    }
    const int body_size =
        scratch.get_index() - PacketBuf::PACKET_HEADER_SIZE;
    return FinalizeAndCommit(destination, scratch, body_size);
}

}  // namespace skill_command_combo_protocol
