#include "old_game/progression/career/expert_job_store_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/PacketHeader.h"
#include "infra/network/packet/interface_packet_buf.h"
#include "infra/network/packet/packet_buf.h"

#include <limits.h>

namespace expert_job {
namespace {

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

bool ReadTitle(PacketBuf& packet, std::string* title) {
    unsigned int byte_length = 0u;
    if (!title || packet.get_int(byte_length) != 1 ||
        byte_length > kMaximumExpertJobStoreTitleBytes ||
        packet.is_len_end(static_cast<int>(byte_length))) {
        return false;
    }

    std::string value(byte_length, '\0');
    if (byte_length != 0u &&
        packet.get_binary(&value[0], static_cast<int>(byte_length)) != 1) {
        return false;
    }
    title->swap(value);
    return true;
}

bool CanAppendBytes(InterfacePacketBuf& packet, int byte_count) {
    PacketBuf* const storage = packet.get();
    if (!storage || byte_count < 0 ||
        packet.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    const int index = packet.get_index();
    return index >= 0 &&
           index <= PacketBuf::PACKET_BUFFER_LIMIT - byte_count;
}

bool CommitEnterResult(InterfacePacketBuf& packet,
                       const EnterExpertJobStoreResultBody& result) {
    const int body_size = result.mode == 3u ? 7 : (result.mode == 0u ? 10 : 1);
    if (!CanAppendBytes(packet, body_size)) {
        return false;
    }

    int write_index = packet.get_index();
    if (packet.put_byte(write_index, result.mode) != 1) {
        return false;
    }
    if (result.mode == 3u) {
        if (packet.put_short(write_index, result.store_unique_id) != 1 ||
            packet.put_int(write_index, static_cast<int>(result.value)) != 1) {
            return false;
        }
    } else if (result.mode == 0u) {
        if (packet.put_byte(write_index, result.state) != 1 ||
            packet.put_int(write_index, static_cast<int>(result.value)) != 1 ||
            packet.put_int(write_index,
                           static_cast<int>(result.timestamp)) != 1) {
            return false;
        }
    }
    packet.set_index(write_index);
    return true;
}

void AppendByte(std::vector<uint8_t>* body, uint8_t value) {
    body->push_back(value);
}

void AppendShort(std::vector<uint8_t>* body, uint16_t value) {
    body->push_back(static_cast<uint8_t>(value & 0xffu));
    body->push_back(static_cast<uint8_t>((value >> 8) & 0xffu));
}

void AppendInt(std::vector<uint8_t>* body, int32_t value) {
    const uint32_t wire_value = static_cast<uint32_t>(value);
    body->push_back(static_cast<uint8_t>(wire_value & 0xffu));
    body->push_back(static_cast<uint8_t>((wire_value >> 8) & 0xffu));
    body->push_back(static_cast<uint8_t>((wire_value >> 16) & 0xffu));
    body->push_back(static_cast<uint8_t>((wire_value >> 24) & 0xffu));
}

void AppendTitle(std::vector<uint8_t>* body, const std::string& title) {
    AppendInt(body, static_cast<int32_t>(title.size()));
    std::string::const_iterator byte = title.begin();
    while (byte != title.end()) {
        body->push_back(static_cast<uint8_t>(
            static_cast<unsigned char>(*byte)));
        ++byte;
    }
}

bool ValidateType3Entries(uint8_t store_type,
                          const std::vector<uint8_t>& entries) {
    if (store_type != 3u) {
        return entries.empty();
    }
    return entries.size() <= static_cast<size_t>(UCHAR_MAX);
}

bool BuildNotification(InterfacePacketBuf& packet,
                       int packet_id,
                       const std::vector<uint8_t>& body) {
    PacketBuf* const storage = packet.get();
    if (!storage || packet.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        body.empty() ||
        body.size() > static_cast<size_t>(
                          PacketBuf::PACKET_BUFFER_LIMIT -
                          PacketBuf::PACKET_HEADER_SIZE)) {
        return false;
    }

    // Every input and the complete body size has been checked before clear().
    // For these bounded frames the following PacketBuf operations cannot
    // overflow, so a rejected write never exposes a partial replacement.
    if (packet.clear() == 0 ||
        packet.put_header(ENUM_PACKETCLASS_NOTIPACKET, packet_id) != 1 ||
        packet.put_binary(
            reinterpret_cast<const char*>(&body[0]),
            static_cast<int>(body.size())) != 1 ||
        packet.finalize(true) == 0) {
        return false;
    }
    return packet.is_finallized() &&
           packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace

bool ReadCreateExpertJobStoreRequest(
    PacketBuf& packet,
    CreateExpertJobStoreRequest* request) {
    if (!request) {
        return false;
    }

    PacketCursorRollback cursor_rollback(packet);
    unsigned char store_type = 0u;
    std::string title_cp936;
    int cost = 0;
    unsigned short position_x = 0u;
    unsigned short position_y = 0u;
    unsigned short direction = 0u;
    if (packet.get_byte(store_type) != 1 ||
        (store_type != 0u && store_type != 3u) ||
        !ReadTitle(packet, &title_cp936) ||
        packet.get_int(cost) != 1 ||
        packet.get_short(position_x) != 1 ||
        packet.get_short(position_y) != 1 ||
        packet.get_short(direction) != 1 ||
        !packet.is_business_read_complete()) {
        return false;
    }

    request->store_type = static_cast<uint8_t>(store_type);
    request->title_cp936.swap(title_cp936);
    request->cost = static_cast<int32_t>(cost);
    request->position_x = static_cast<uint16_t>(position_x);
    request->position_y = static_cast<uint16_t>(position_y);
    request->direction = static_cast<uint16_t>(direction);
    cursor_rollback.Commit();
    return true;
}

bool ReadEnterExpertJobStoreRequest(
    PacketBuf& packet,
    EnterExpertJobStoreRequest* request) {
    if (!request) {
        return false;
    }

    PacketCursorRollback cursor_rollback(packet);
    unsigned short store_unique_id = 0u;
    if (packet.get_short(store_unique_id) != 1 ||
        !packet.is_business_read_complete()) {
        return false;
    }
    request->store_unique_id = static_cast<uint16_t>(store_unique_id);
    cursor_rollback.Commit();
    return true;
}

bool ReadUseEnchantStoreRequest(
    PacketBuf& packet,
    UseEnchantStoreRequest* request) {
    if (!request) {
        return false;
    }

    PacketCursorRollback cursor_rollback(packet);
    unsigned short store_unique_id = 0u;
    int recipe_item_id = 0;
    unsigned char operation_mode = 0u;
    unsigned char target_item_space = 0u;
    unsigned short target_slot = 0u;
    unsigned char card_item_space = 0u;
    unsigned short card_slot = 0u;
    if (packet.get_short(store_unique_id) != 1 ||
        packet.get_int(recipe_item_id) != 1 ||
        packet.get_byte(operation_mode) != 1 || operation_mode != 2u ||
        packet.get_byte(target_item_space) != 1 || target_item_space != 0u ||
        packet.get_short(target_slot) != 1 ||
        packet.get_byte(card_item_space) != 1 || card_item_space != 0u ||
        packet.get_short(card_slot) != 1 ||
        !packet.is_business_read_complete()) {
        return false;
    }

    request->store_unique_id = static_cast<uint16_t>(store_unique_id);
    request->recipe_item_id = static_cast<int32_t>(recipe_item_id);
    request->operation_mode = static_cast<uint8_t>(operation_mode);
    request->target_item_space = static_cast<uint8_t>(target_item_space);
    request->target_slot = static_cast<uint16_t>(target_slot);
    request->card_item_space = static_cast<uint8_t>(card_item_space);
    request->card_slot = static_cast<uint16_t>(card_slot);
    cursor_rollback.Commit();
    return true;
}

bool IsExactEmptyRepairExpertJobStoreRequest(PacketBuf& packet) {
    if (packet.get_index() != static_cast<int>(sizeof(CS_Header))) {
        return false;
    }
    const CS_Header* const header =
        reinterpret_cast<const CS_Header*>(packet.get_packet(0));
    return header && header->cmd == ENUM_PACKETCLASS_CMDPACKET &&
           header->type == ENUM_CMDPACKET_REPAIR_EXPERT_JOB_STORE &&
           header->length == sizeof(CS_Header);
}

bool AppendCreateExpertJobStoreResultBody(InterfacePacketBuf& packet) {
    return CanAppendBytes(packet, 0);
}

bool AppendEnterExpertJobStoreResultBody(
    InterfacePacketBuf& packet,
    const EnterExpertJobStoreResultBody& result) {
    return CommitEnterResult(packet, result);
}

bool AppendUseEnchantStoreResultBody(
    InterfacePacketBuf& packet,
    const UseEnchantStoreResultBody& result) {
    const int body_size = 10;
    if (!CanAppendBytes(packet, body_size)) {
        return false;
    }

    int write_index = packet.get_index();
    if (packet.put_byte(write_index, result.state) != 1 ||
        packet.put_int(write_index, static_cast<int>(result.value)) != 1 ||
        packet.put_byte(write_index, result.result) != 1 ||
        packet.put_int(write_index, static_cast<int>(result.detail)) != 1) {
        return false;
    }
    packet.set_index(write_index);
    return true;
}

bool AppendRepairExpertJobStoreResultBody(InterfacePacketBuf& packet) {
    return CanAppendBytes(packet, 0);
}

bool BuildExpertJobStoreCommandFailure(InterfacePacketBuf& packet,
                                       int command_id,
                                       uint8_t error_code) {
    if (command_id != ENUM_CMDPACKET_CREATE_EXPERT_JOB_STORE &&
        command_id != ENUM_CMDPACKET_ENTER_EXPERT_JOB_STORE &&
        command_id != ENUM_CMDPACKET_USE_ENCHANT_STORE &&
        command_id != ENUM_CMDPACKET_REPAIR_EXPERT_JOB_STORE) {
        return false;
    }
    PacketBuf* const destination = packet.get();
    if (!destination) {
        return false;
    }
    PacketBuf staged;
    if (staged.put_header(ENUM_PACKETCLASS_CMDPACKET, command_id) != 1 ||
        staged.put_byte(0) != 1 ||
        staged.put_byte(static_cast<int>(error_code)) != 1 ||
        staged.finalize(true) == 0 || !staged.is_finallized() ||
        staged.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination->clear();
    destination->copy(staged);
    return destination->is_finallized() &&
           destination->getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           destination->get_len() == staged.get_len();
}

bool BuildUseEnchantStoreNotification(
    InterfacePacketBuf& packet,
    const UseEnchantStoreNotification& notification) {
    std::vector<uint8_t> body;
    body.reserve(8u);
    AppendInt(&body, notification.value0);
    AppendInt(&body, notification.value1);
    return BuildNotification(
        packet, ENUM_NOTIPACKET_USE_ENCHANT_STORE, body);
}

bool BuildCreateExpertJobStoreNotification(
    InterfacePacketBuf& packet,
    const CreateExpertJobStoreNotification& notification) {
    if (notification.title_cp936.size() >
            static_cast<size_t>(kMaximumExpertJobStoreTitleBytes) ||
        !ValidateType3Entries(notification.store_type,
                              notification.type3_entries)) {
        return false;
    }

    std::vector<uint8_t> body;
    body.reserve(18u + notification.title_cp936.size() +
                 (notification.store_type == 3u
                      ? 1u + notification.type3_entries.size()
                      : 0u));
    AppendByte(&body, notification.store_type);
    AppendShort(&body, notification.store_unique_id);
    AppendTitle(&body, notification.title_cp936);
    AppendByte(&body, notification.flag_a);
    AppendByte(&body, notification.flag_b);
    AppendShort(&body, notification.value_a);
    AppendShort(&body, notification.value_b);
    AppendInt(&body, notification.value_c);
    AppendByte(&body, notification.state);
    if (notification.store_type == 3u) {
        AppendByte(&body,
                   static_cast<uint8_t>(notification.type3_entries.size()));
        body.insert(body.end(), notification.type3_entries.begin(),
                    notification.type3_entries.end());
    }
    return BuildNotification(
        packet, ENUM_NOTIPACKET_CREATE_EXPERT_JOB_STORE, body);
}

bool BuildCloseExpertJobStoreNotification(
    InterfacePacketBuf& packet,
    uint16_t store_unique_id) {
    std::vector<uint8_t> body;
    body.reserve(2u);
    AppendShort(&body, store_unique_id);
    return BuildNotification(
        packet, ENUM_NOTIPACKET_CLOSE_EXPERT_JOB_STORE, body);
}

bool BuildUpdateExpertJobStoreNotification(
    InterfacePacketBuf& packet,
    const UpdateExpertJobStoreNotification& notification) {
    if (notification.title_cp936.size() >
            static_cast<size_t>(kMaximumExpertJobStoreTitleBytes) ||
        !ValidateType3Entries(notification.store_type,
                              notification.type3_entries)) {
        return false;
    }

    std::vector<uint8_t> body;
    body.reserve(7u + notification.title_cp936.size() +
                 (notification.store_type == 3u
                      ? 1u + notification.type3_entries.size()
                      : 0u));
    AppendByte(&body, notification.store_type);
    AppendShort(&body, notification.store_unique_id);
    AppendTitle(&body, notification.title_cp936);
    if (notification.store_type == 3u) {
        AppendByte(&body,
                   static_cast<uint8_t>(notification.type3_entries.size()));
        body.insert(body.end(), notification.type3_entries.begin(),
                    notification.type3_entries.end());
    }
    return BuildNotification(
        packet, ENUM_NOTIPACKET_UPDATE_EXPERT_JOB_STORE, body);
}

}  // namespace expert_job
