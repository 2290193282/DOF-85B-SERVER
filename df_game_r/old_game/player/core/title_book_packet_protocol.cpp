#include "old_game/player/core/title_book_packet_protocol.h"

#include <limits.h>
#include <new>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

namespace title_book_packet_protocol {
namespace {

static_assert(ENUM_CMDPACKET_TITLE_BOOK_PUT == 412,
              "title-book put command id changed");
static_assert(ENUM_CMDPACKET_TITLE_BOOK_GET == 413,
              "title-book get command id changed");
static_assert(ENUM_NOTIPACKET_TITLE_BOOK_LIST == 358,
              "title-book list notification id changed");

bool IsTitleBookCommand(int command_id) {
    return command_id == ENUM_CMDPACKET_TITLE_BOOK_PUT ||
           command_id == ENUM_CMDPACKET_TITLE_BOOK_GET;
}

bool BeginPacket(PacketBuf& packet, int packet_class, int packet_id) {
    return packet.clear() != 0 &&
           packet.put_header(packet_class, packet_id) == 1;
}

bool FinalizeCandidate(PacketBuf& candidate) {
    return candidate.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           candidate.finalize(true) != 0 && candidate.is_finallized() &&
           candidate.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool CommitCandidate(PacketBuf& destination, const PacketBuf& candidate) {
    if (destination.clear() == 0) {
        return false;
    }
    destination.copy(candidate);
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           destination.get_len() == candidate.get_len();
}

template <typename Writer>
bool BuildCandidate(PacketBuf& destination, const Writer& writer) {
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built = writer(*candidate) && FinalizeCandidate(*candidate);
    const bool committed = built && CommitCandidate(destination, *candidate);
    delete candidate;
    return committed;
}

struct CommandSuccessWriter {
    CommandSuccessWriter(int command,
                         int32_t space,
                         int32_t slot,
                         int32_t title_category,
                         int32_t book_slot)
        : command_id(command),
          item_space(space),
          inventory_slot(slot),
          category(title_category),
          title_slot(book_slot) {}

    bool operator()(PacketBuf& packet) const {
        return BeginPacket(packet,
                           ENUM_PACKETCLASS_CMDPACKET,
                           command_id) &&
               packet.put_byte(1) == 1 &&
               packet.put_int(static_cast<int>(item_space)) == 1 &&
               packet.put_int(static_cast<int>(inventory_slot)) == 1 &&
               packet.put_int(static_cast<int>(category)) == 1 &&
               packet.put_int(static_cast<int>(title_slot)) == 1;
    }

    int command_id;
    int32_t item_space;
    int32_t inventory_slot;
    int32_t category;
    int32_t title_slot;
};

struct CommandFailureWriter {
    CommandFailureWriter(int command,
                         uint8_t error,
                         int32_t space,
                         int32_t title_category)
        : command_id(command),
          error_code(error),
          item_space(space),
          category(title_category) {}

    bool operator()(PacketBuf& packet) const {
        return BeginPacket(packet,
                           ENUM_PACKETCLASS_CMDPACKET,
                           command_id) &&
               packet.put_byte(0) == 1 &&
               packet.put_byte(static_cast<int>(error_code)) == 1 &&
               packet.put_int(static_cast<int>(item_space)) == 1 &&
               packet.put_int(static_cast<int>(category)) == 1;
    }

    int command_id;
    uint8_t error_code;
    int32_t item_space;
    int32_t category;
};

bool AppendTitleBookListItem(PacketBuf& packet,
                             const TitleBookListItem& item) {
    return packet.put_short(static_cast<int>(item.slot)) == 1 &&
           packet.put_int(static_cast<int>(item.item_id)) == 1 &&
           packet.put_int(static_cast<int>(item.add_info)) == 1 &&
           packet.put_byte(static_cast<int>(item.pvp_attribute)) == 1 &&
           packet.put_short(static_cast<int>(item.durability)) == 1 &&
           packet.put_byte(static_cast<int>(item.seal_state)) == 1 &&
           packet.put_int(static_cast<int>(item.expire_time)) == 1 &&
           packet.put_byte(static_cast<int>(item.amplify_type)) == 1 &&
           packet.put_byte(static_cast<int>(item.amplify_lock)) == 1 &&
           packet.put_short(static_cast<int>(item.amplify_value)) == 1;
}

struct ListNotificationWriter {
    ListNotificationWriter(uint8_t list_type,
                           uint16_t owner_id,
                           int32_t title_category,
                           const TitleBookListItem* list_items,
                           size_t count)
        : info_type(list_type),
          unique_id(owner_id),
          category(title_category),
          items(list_items),
          item_count(count) {}

    bool operator()(PacketBuf& packet) const {
        if (!BeginPacket(packet,
                         ENUM_PACKETCLASS_NOTIPACKET,
                         ENUM_NOTIPACKET_TITLE_BOOK_LIST) ||
            packet.put_byte(static_cast<int>(info_type)) != 1 ||
            packet.put_short(static_cast<int>(unique_id)) != 1 ||
            packet.put_int(static_cast<int>(category)) != 1 ||
            packet.put_int(static_cast<int>(item_count)) != 1) {
            return false;
        }
        for (size_t index = 0; index < item_count; ++index) {
            if (!AppendTitleBookListItem(packet, items[index])) {
                return false;
            }
        }
        return true;
    }

    uint8_t info_type;
    uint16_t unique_id;
    int32_t category;
    const TitleBookListItem* items;
    size_t item_count;
};

}  // namespace

TitleBookCommandReadResult ReadTitleBookCommandRequest(
    PacketBuf& packet,
    TitleBookCommandRequest& request) {
    const int starting_index = packet.get_index();
    TitleBookCommandRequest candidate = {};
    if (packet.get_int(candidate.item_space) != 1) {
        packet.set_index(starting_index);
        return TITLE_BOOK_COMMAND_READ_MISSING_ITEM_SPACE;
    }
    if (packet.get_int(candidate.inventory_slot) != 1) {
        packet.set_index(starting_index);
        return TITLE_BOOK_COMMAND_READ_MISSING_INVENTORY_SLOT;
    }
    if (packet.get_int(candidate.item_id) != 1) {
        packet.set_index(starting_index);
        return TITLE_BOOK_COMMAND_READ_MISSING_ITEM_ID;
    }
    if (packet.get_int(candidate.category) != 1) {
        packet.set_index(starting_index);
        return TITLE_BOOK_COMMAND_READ_MISSING_CATEGORY;
    }
    if (packet.get_int(candidate.title_slot) != 1) {
        packet.set_index(starting_index);
        return TITLE_BOOK_COMMAND_READ_MISSING_TITLE_SLOT;
    }
    if (!packet.is_business_read_complete()) {
        packet.set_index(starting_index);
        return TITLE_BOOK_COMMAND_READ_TRAILING_DATA;
    }
    request = candidate;
    return TITLE_BOOK_COMMAND_READ_SUCCESS;
}

bool BuildTitleBookCommandSuccess(PacketBuf& destination,
                                  int command_id,
                                  int32_t item_space,
                                  int32_t inventory_slot,
                                  int32_t category,
                                  int32_t title_slot) {
    return IsTitleBookCommand(command_id) &&
           BuildCandidate(destination,
                          CommandSuccessWriter(command_id,
                                               item_space,
                                               inventory_slot,
                                               category,
                                               title_slot));
}

bool BuildTitleBookCommandFailure(PacketBuf& destination,
                                  int command_id,
                                  uint8_t error_code,
                                  int32_t item_space,
                                  int32_t category) {
    return IsTitleBookCommand(command_id) &&
           BuildCandidate(destination,
                          CommandFailureWriter(command_id,
                                               error_code,
                                               item_space,
                                               category));
}

PreparedTitleBookCommandResponse::PreparedTitleBookCommandResponse(
    int command_id)
    : command_id_(command_id),
      scratch_(0),
      ready_(false) {
    if (!IsTitleBookCommand(command_id_)) {
        return;
    }
    scratch_ = new (std::nothrow) PacketBuf;
    if (!scratch_) {
        return;
    }
    ready_ = CommandSuccessWriter(command_id_, 0, 0, 0, 0)(*scratch_) &&
             FinalizeCandidate(*scratch_);
    if (!ready_) {
        delete scratch_;
        scratch_ = 0;
    }
}

PreparedTitleBookCommandResponse::~PreparedTitleBookCommandResponse() {
    delete scratch_;
}

bool PreparedTitleBookCommandResponse::is_ready() const {
    return ready_ && scratch_ != 0;
}

bool PreparedTitleBookCommandResponse::BuildSuccess(
    PacketBuf& destination,
    int32_t item_space,
    int32_t inventory_slot,
    int32_t category,
    int32_t title_slot) {
    return is_ready() &&
           CommandSuccessWriter(command_id_,
                                item_space,
                                inventory_slot,
                                category,
                                title_slot)(*scratch_) &&
           FinalizeCandidate(*scratch_) &&
           CommitCandidate(destination, *scratch_);
}

bool PreparedTitleBookCommandResponse::BuildFailure(
    PacketBuf& destination,
    uint8_t error_code,
    int32_t item_space,
    int32_t category) {
    return is_ready() &&
           CommandFailureWriter(command_id_,
                                error_code,
                                item_space,
                                category)(*scratch_) &&
           FinalizeCandidate(*scratch_) &&
           CommitCandidate(destination, *scratch_);
}

bool BuildTitleBookListNotification(PacketBuf& destination,
                                    uint8_t info_type,
                                    uint16_t unique_id,
                                    int32_t category,
                                    const TitleBookListItem* items,
                                    size_t item_count) {
    if (item_count > static_cast<size_t>(INT_MAX) ||
        (item_count != 0 && items == 0)) {
        return false;
    }
    return BuildCandidate(destination,
                          ListNotificationWriter(info_type,
                                                 unique_id,
                                                 category,
                                                 items,
                                                 item_count));
}

}  // namespace title_book_packet_protocol
