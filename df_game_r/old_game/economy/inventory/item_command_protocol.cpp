#include "old_game/economy/inventory/item_command_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <limits.h>
#include <new>

namespace item_command_protocol {
namespace {

enum {
    kMaximumWireCount = UCHAR_MAX,
    kDeletedItemWireBytes = 7,
    kCompoundAddedItemFixedWireBytes = 18,
};

static_assert(ENUM_CMDPACKET_DELETE_ITEM == 18,
              "delete-item command id changed");
static_assert(ENUM_CMDPACKET_MOVE_ITEMSPACE == 19,
              "move-item-space command id changed");
static_assert(ENUM_CMDPACKET_SORT_ITEM == 20,
              "sort-item command id changed");
static_assert(ENUM_CMDPACKET_BUY_ITEM == 21,
              "buy-item command id changed");
static_assert(ENUM_CMDPACKET_SELL_ITEM == 22,
              "sell-item command id changed");
static_assert(ENUM_CMDPACKET_REPAIR_EQUIPMENT == 23,
              "repair-equipment command id changed");
static_assert(ENUM_CMDPACKET_SET_ITEMTRADE_STATE == 24,
              "item-trade-state command id changed");
static_assert(ENUM_CMDPACKET_COMPOUND_ITEM == 25,
              "compound-item command id changed");
static_assert(ENUM_CMDPACKET_COMPOUND_ITEM_BY_EXPERT_JOB == 238,
              "expert-job compound command id changed");

bool IsPlainFailureCommand(int command_id) {
    return command_id == ENUM_CMDPACKET_BUY_ITEM ||
           command_id == ENUM_CMDPACKET_SELL_ITEM ||
           command_id == ENUM_CMDPACKET_REPAIR_EQUIPMENT ||
           command_id == ENUM_CMDPACKET_SET_ITEMTRADE_STATE ||
           command_id == ENUM_CMDPACKET_COMPOUND_ITEM;
}

bool BeginCommand(PacketBuf& candidate, int command_id) {
    return candidate.clear() != 0 &&
           candidate.put_header(ENUM_PACKETCLASS_CMDPACKET, command_id) == 1;
}

bool FinalizeCandidate(PacketBuf& candidate) {
    return candidate.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           candidate.finalize(true) != 0 && candidate.is_finallized() &&
           candidate.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool CommitCandidate(PacketBuf& destination, const PacketBuf& candidate) {
    // PacketBuf::copy deliberately preserves the destination error flag.
    // Clear only after the scratch frame is known-good, then commit once.
    if (destination.clear() == 0) {
        return false;
    }
    destination.copy(candidate);
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

template <typename Writer>
bool BuildCandidate(PacketBuf& destination, Writer writer) {
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built = writer(*candidate) && FinalizeCandidate(*candidate);
    const bool committed = built && CommitCandidate(destination, *candidate);
    delete candidate;
    return committed;
}

struct PlainFailureWriter {
    int command_id;
    uint8_t error;

    bool operator()(PacketBuf& packet) const {
        return BeginCommand(packet, command_id) &&
               packet.put_byte(0) == 1 &&
               packet.put_byte(static_cast<int>(error)) == 1;
    }
};

struct DeleteSuccessWriter {
    uint8_t item_space;
    const DeleteItemResult* results;
    size_t count;

    bool operator()(PacketBuf& packet) const {
        bool wrote = BeginCommand(packet, ENUM_CMDPACKET_DELETE_ITEM) &&
                     packet.put_byte(1) == 1 &&
                     packet.put_byte(static_cast<int>(item_space)) == 1 &&
                     packet.put_byte(static_cast<int>(count)) == 1;
        for (size_t index = 0u; wrote && index < count; ++index) {
            wrote = packet.put_short(static_cast<int>(results[index].slot)) == 1 &&
                    packet.put_int(static_cast<int>(results[index].deleted_count)) == 1 &&
                    packet.put_short(static_cast<int>(results[index].delete_type)) == 1;
        }
        return wrote;
    }
};

struct DeleteFailureWriter {
    uint8_t error;
    uint8_t item_space;

    bool operator()(PacketBuf& packet) const {
        return BeginCommand(packet, ENUM_CMDPACKET_DELETE_ITEM) &&
               packet.put_byte(0) == 1 &&
               packet.put_byte(static_cast<int>(error)) == 1 &&
               packet.put_byte(static_cast<int>(item_space)) == 1;
    }
};

struct MoveSuccessWriter {
    uint8_t source_space;
    uint16_t source_slot;
    uint32_t source_add_info;
    uint8_t destination_space;
    uint16_t destination_slot;

    bool operator()(PacketBuf& packet) const {
        return BeginCommand(packet, ENUM_CMDPACKET_MOVE_ITEMSPACE) &&
               packet.put_byte(1) == 1 &&
               packet.put_byte(static_cast<int>(source_space)) == 1 &&
               packet.put_short(static_cast<int>(source_slot)) == 1 &&
               packet.put_int(static_cast<int>(source_add_info)) == 1 &&
               packet.put_byte(static_cast<int>(destination_space)) == 1 &&
               packet.put_short(static_cast<int>(destination_slot)) == 1;
    }
};

struct MoveFailureWriter {
    uint8_t error;
    uint8_t source_space;
    uint8_t destination_space;

    bool operator()(PacketBuf& packet) const {
        return BeginCommand(packet, ENUM_CMDPACKET_MOVE_ITEMSPACE) &&
               packet.put_byte(0) == 1 &&
               packet.put_byte(static_cast<int>(error)) == 1 &&
               packet.put_byte(static_cast<int>(source_space)) == 1 &&
               packet.put_byte(static_cast<int>(destination_space)) == 1;
    }
};

struct SortWriter {
    bool success;
    uint8_t error;
    uint8_t sort_type;

    bool operator()(PacketBuf& packet) const {
        if (!BeginCommand(packet, ENUM_CMDPACKET_SORT_ITEM) ||
            packet.put_byte(success ? 1 : 0) != 1) {
            return false;
        }
        if (!success && packet.put_byte(static_cast<int>(error)) != 1) {
            return false;
        }
        return packet.put_byte(static_cast<int>(sort_type)) == 1;
    }
};

struct BuySuccessWriter {
    const BuyItemResult& result;

    bool operator()(PacketBuf& packet) const {
        return result.item_tail &&
               BeginCommand(packet, ENUM_CMDPACKET_BUY_ITEM) &&
               packet.put_byte(1) == 1 &&
               packet.put_int(static_cast<int>(result.character_money)) == 1 &&
               packet.put_int(static_cast<int>(result.remaining_win_point)) == 1 &&
               packet.put_int(static_cast<int>(result.remaining_finish_point)) == 1 &&
               packet.put_int(static_cast<int>(result.remaining_cera)) == 1 &&
               packet.put_short(static_cast<int>(result.inserted_slot)) == 1 &&
               packet.put_int(static_cast<int>(result.item_id)) == 1 &&
               packet.put_int(static_cast<int>(result.add_info)) == 1 &&
               packet.put_short(static_cast<int>(result.avatar_select)) == 1 &&
               packet.put_byte(static_cast<int>(result.amplify_type)) == 1 &&
               packet.put_byte(static_cast<int>(result.amplify_lock)) == 1 &&
               packet.put_short(static_cast<int>(result.amplify_value)) == 1 &&
               packet.put_buy_item_result_tail(*result.item_tail) == 1 &&
               packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
               packet.put_int(static_cast<int>(result.material_item_id)) == 1 &&
               packet.put_int(static_cast<int>(result.material_remaining_count)) == 1;
    }
};

struct SellSuccessWriter {
    uint32_t character_money;
    uint8_t item_space;
    uint16_t slot;
    uint16_t sold_count;

    bool operator()(PacketBuf& packet) const {
        return BeginCommand(packet, ENUM_CMDPACKET_SELL_ITEM) &&
               packet.put_byte(1) == 1 &&
               packet.put_int(static_cast<int>(character_money)) == 1 &&
               packet.put_byte(static_cast<int>(item_space)) == 1 &&
               packet.put_short(static_cast<int>(slot)) == 1 &&
               packet.put_short(static_cast<int>(sold_count)) == 1;
    }
};

struct RepairSuccessWriter {
    uint32_t character_money;
    uint8_t item_space;
    uint16_t slot;
    uint16_t repair_cost;

    bool operator()(PacketBuf& packet) const {
        return BeginCommand(packet, ENUM_CMDPACKET_REPAIR_EQUIPMENT) &&
               packet.put_byte(1) == 1 &&
               packet.put_int(static_cast<int>(character_money)) == 1 &&
               packet.put_byte(static_cast<int>(item_space)) == 1 &&
               packet.put_short(static_cast<int>(slot)) == 1 &&
               packet.put_short(static_cast<int>(repair_cost)) == 1;
    }
};

struct CompoundSuccessWriter {
    const CompoundDeletedItem* deleted_items;
    size_t deleted_count;
    const CompoundAddedItem* added_items;
    size_t added_count;

    bool operator()(PacketBuf& packet) const {
        bool wrote = BeginCommand(packet, ENUM_CMDPACKET_COMPOUND_ITEM) &&
                     packet.put_byte(1) == 1 &&
                     packet.put_byte(static_cast<int>(deleted_count)) == 1;
        for (size_t index = 0u; wrote && index < deleted_count; ++index) {
            wrote = packet.put_byte(static_cast<int>(deleted_items[index].item_space)) == 1 &&
                    packet.put_short(static_cast<int>(deleted_items[index].slot)) == 1 &&
                    packet.put_int(static_cast<int>(deleted_items[index].deleted_count)) == 1;
        }
        if (!wrote || packet.put_byte(static_cast<int>(added_count)) != 1) {
            return false;
        }
        for (size_t index = 0u; index < added_count; ++index) {
            const CompoundAddedItem& item = added_items[index];
            if (!item.item_tail ||
                packet.put_byte(static_cast<int>(item.item_space)) != 1 ||
                packet.put_short(static_cast<int>(item.slot)) != 1 ||
                packet.put_int(static_cast<int>(item.item_id)) != 1 ||
                packet.put_int(static_cast<int>(item.add_info)) != 1 ||
                packet.put_byte(static_cast<int>(item.upgrade)) != 1 ||
                 packet.put_short(static_cast<int>(item.avatar_select)) != 1 ||
                 packet.put_byte(static_cast<int>(item.amplify_type)) != 1 ||
                 packet.put_byte(static_cast<int>(item.amplify_lock)) != 1 ||
                 packet.put_short(static_cast<int>(item.amplify_value)) != 1 ||
                packet.put_byte(static_cast<int>(item.seal_state)) != 1 ||
                packet.put_compound_item_result_tail(*item.item_tail) != 1 ||
                packet.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
                return false;
            }
        }
        return true;
    }
};

struct ExpertJobCompoundSuccessWriter {
    const ExpertJobCompoundAttemptedItem* attempted_items;
    size_t attempted_count;
    uint32_t success_count;
    uint32_t failure_count;
    uint8_t extra_success_count;
    const CompoundDeletedItem* deleted_items;
    size_t deleted_count;
    const CompoundAddedItem* added_items;
    size_t added_count;

    bool operator()(PacketBuf& packet) const {
        bool wrote = BeginCommand(
                         packet,
                         ENUM_CMDPACKET_COMPOUND_ITEM_BY_EXPERT_JOB) &&
                     packet.put_byte(1) == 1 &&
                     packet.put_byte(static_cast<int>(attempted_count)) == 1;
        for (size_t index = 0u; wrote && index < attempted_count; ++index) {
            wrote = packet.put_int(static_cast<int>(
                        attempted_items[index].item_id)) == 1 &&
                    packet.put_int(static_cast<int>(
                        attempted_items[index].base_count)) == 1;
        }
        // The DNF12 CMD238 success handler ends after these three aggregate
        // values.  Inventory deltas are published through their normal NOTI14
        // owner; appending CMD25 deleted/added rows here shifts the exact tail.
        return wrote &&
               packet.put_int(static_cast<int>(success_count)) == 1 &&
               packet.put_int(static_cast<int>(failure_count)) == 1 &&
               packet.put_byte(static_cast<int>(extra_success_count)) == 1;
    }
};

}  // namespace

bool ReadDeleteItemRequest(PacketBuf& packet, DeleteItemRequest& request) {
    DeleteItemRequest candidate = {};
    if (packet.get_byte(candidate.item_space) != 1 ||
        packet.get_byte(candidate.item_count) != 1 ||
        candidate.item_count == 0u ||
        candidate.item_count > kMaximumDeleteItemRequestCount) {
        return false;
    }
    for (uint8_t index = 0u; index < candidate.item_count; ++index) {
        if (packet.get_short(candidate.delete_type[index]) != 1 ||
            packet.get_short(candidate.slots[index]) != 1 ||
            packet.get_int(candidate.item_ids[index]) != 1 ||
            packet.get_int(candidate.counts[index]) != 1 ||
            candidate.counts[index] <= 0) {
            return false;
        }
    }
    if (packet.get_int(candidate.inventory_checksum) != 1) {
        return false;
    }

    // The clean target has two concrete CMD18 producers.  sub_99BC70 ends at
    // the checksum; sub_1079150 appends exactly controller[+0x4A].  Accept
    // precisely those two shapes.  An all-zero controller is semantically the
    // same as the framework's zero padding, so it may normalize to absent;
    // no downstream business path observes the presence bit separately.
    if (packet.is_business_read_complete()) {
        candidate.controller_state_present = 0u;
        candidate.controller_state = 0u;
    } else if (!packet.is_len_end(1) &&
               packet.get_byte(candidate.controller_state) == 1 &&
               packet.is_business_read_complete()) {
        candidate.controller_state_present = 1u;
    } else {
        return false;
    }
    if (!packet.is_business_read_complete()) {
        return false;
    }
    request = candidate;
    return true;
}

bool ReadSortItemRequest(PacketBuf& packet, SortItemRequest& request) {
    SortItemRequest candidate = {};
    if (packet.get_byte(candidate.space_category) != 1 ||
        packet.get_byte(candidate.sort_opcode) != 1 ||
        packet.get_byte(candidate.secondary_option) != 1 ||
        !packet.is_business_read_complete()) {
        return false;
    }
    request = candidate;
    return true;
}

bool ReadBuyItemRequest(PacketBuf& packet, BuyItemRequest& request) {
    BuyItemRequest candidate = {};
    if (packet.get_int(candidate.item_id) != 1 ||
        packet.get_int(candidate.count_or_seed) != 1 ||
        packet.get_int(candidate.shop_list_id) != 1 ||
        packet.get_int(candidate.interaction_object_id) != 1 ||
        !packet.is_business_read_complete()) {
        return false;
    }
    request = candidate;
    return true;
}

bool ReadSellItemRequest(PacketBuf& packet, SellItemRequest& request) {
    SellItemRequest candidate = {};
    if (packet.get_byte(candidate.item_space) != 1 ||
        packet.get_short(candidate.slot) != 1 ||
        packet.get_short(candidate.count) != 1 ||
        packet.get_int(candidate.interaction_object_id) != 1 ||
        packet.get_int(candidate.inventory_checksum) != 1 ||
        !packet.is_business_read_complete()) {
        return false;
    }
    request = candidate;
    return true;
}

bool ReadRepairEquipmentRequest(PacketBuf& packet,
                                RepairEquipmentRequest& request) {
    RepairEquipmentRequest candidate = {};
    if (packet.get_byte(candidate.inventory_type) != 1 ||
        packet.get_short(candidate.slot) != 1 ||
        packet.get_short(candidate.repair_ticket_slot) != 1 ||
        packet.get_short(candidate.mode) != 1 ||
        !packet.is_business_read_complete() || candidate.mode > 1u) {
        return false;
    }
    request = candidate;
    return true;
}

bool BuildPlainItemCommandFailure(PacketBuf& destination,
                                  int command_id,
                                  uint8_t error) {
    return IsPlainFailureCommand(command_id) &&
           BuildCandidate(destination, PlainFailureWriter{command_id, error});
}

bool BuildDeleteItemSuccess(PacketBuf& destination,
                            uint8_t item_space,
                            const DeleteItemResult* results,
                            size_t result_count) {
    if ((result_count != 0u && !results) ||
        result_count > static_cast<size_t>(kMaximumWireCount) ||
        result_count > static_cast<size_t>(
            (PacketBuf::PACKET_BUFFER_LIMIT - PacketBuf::PACKET_HEADER_SIZE - 3) /
            kDeletedItemWireBytes)) {
        return false;
    }
    return BuildCandidate(destination,
                          DeleteSuccessWriter{item_space, results, result_count});
}

bool BuildDeleteItemFailure(PacketBuf& destination,
                            uint8_t error,
                            uint8_t item_space) {
    return BuildCandidate(destination, DeleteFailureWriter{error, item_space});
}

bool BuildMoveItemSpaceSuccess(PacketBuf& destination,
                               uint8_t source_space,
                               uint16_t source_slot,
                               uint32_t source_add_info,
                               uint8_t destination_space,
                               uint16_t destination_slot) {
    return BuildCandidate(destination,
                          MoveSuccessWriter{source_space,
                                            source_slot,
                                            source_add_info,
                                            destination_space,
                                            destination_slot});
}

bool BuildMoveItemSpaceFailure(PacketBuf& destination,
                               uint8_t error,
                               uint8_t source_space,
                               uint8_t destination_space) {
    return BuildCandidate(destination,
                          MoveFailureWriter{error,
                                            source_space,
                                            destination_space});
}

bool BuildSortItemResult(PacketBuf& destination,
                         bool success,
                         uint8_t error,
                         uint8_t sort_type) {
    return BuildCandidate(destination, SortWriter{success, error, sort_type});
}

bool BuildBuyItemSuccess(PacketBuf& destination,
                         const BuyItemResult& result) {
    return BuildCandidate(destination, BuySuccessWriter{result});
}

bool BuildSellItemSuccess(PacketBuf& destination,
                          uint32_t character_money,
                          uint8_t item_space,
                          uint16_t slot,
                          uint16_t sold_count) {
    return BuildCandidate(destination,
                          SellSuccessWriter{character_money,
                                            item_space,
                                            slot,
                                            sold_count});
}

bool BuildRepairEquipmentSuccess(PacketBuf& destination,
                                 uint32_t character_money,
                                 uint8_t item_space,
                                 uint16_t slot,
                                 uint16_t repair_cost) {
    return BuildCandidate(destination,
                          RepairSuccessWriter{character_money,
                                              item_space,
                                              slot,
                                              repair_cost});
}

bool BuildCompoundItemSuccess(PacketBuf& destination,
                              const CompoundDeletedItem* deleted_items,
                              size_t deleted_count,
                              const CompoundAddedItem* added_items,
                              size_t added_count) {
    if ((deleted_count != 0u && !deleted_items) ||
        (added_count != 0u && !added_items) ||
        deleted_count > static_cast<size_t>(kMaximumWireCount) ||
        added_count > static_cast<size_t>(kMaximumWireCount) ||
        deleted_count > static_cast<size_t>(
            (PacketBuf::PACKET_BUFFER_LIMIT - PacketBuf::PACKET_HEADER_SIZE - 3) /
            kDeletedItemWireBytes) ||
        added_count > static_cast<size_t>(
            (PacketBuf::PACKET_BUFFER_LIMIT - PacketBuf::PACKET_HEADER_SIZE - 3) /
            kCompoundAddedItemFixedWireBytes)) {
        return false;
    }
    return BuildCandidate(destination,
                          CompoundSuccessWriter{deleted_items,
                                                deleted_count,
                                                added_items,
                                                added_count});
}

bool BuildExpertJobCompoundSuccess(
    PacketBuf& destination,
    const ExpertJobCompoundAttemptedItem* attempted_items,
    size_t attempted_count,
    uint32_t success_count,
    uint32_t failure_count,
    uint8_t extra_success_count,
    const CompoundDeletedItem* deleted_items,
    size_t deleted_count,
    const CompoundAddedItem* added_items,
    size_t added_count) {
    if ((attempted_count != 0u && !attempted_items) ||
        (deleted_count != 0u && !deleted_items) ||
        (added_count != 0u && !added_items) ||
        attempted_count == 0u ||
        attempted_count > static_cast<size_t>(kMaximumWireCount) ||
        deleted_count > static_cast<size_t>(kMaximumWireCount) ||
        added_count > static_cast<size_t>(kMaximumWireCount) ||
        extra_success_count > success_count ||
        attempted_count > static_cast<size_t>(
            (PacketBuf::PACKET_BUFFER_LIMIT - PacketBuf::PACKET_HEADER_SIZE -
             13) / 8) ||
        deleted_count > static_cast<size_t>(
            (PacketBuf::PACKET_BUFFER_LIMIT - PacketBuf::PACKET_HEADER_SIZE -
             13) / kDeletedItemWireBytes) ||
        added_count > static_cast<size_t>(
            (PacketBuf::PACKET_BUFFER_LIMIT - PacketBuf::PACKET_HEADER_SIZE -
             13) / kCompoundAddedItemFixedWireBytes)) {
        return false;
    }
    return BuildCandidate(
        destination,
        ExpertJobCompoundSuccessWriter{attempted_items,
                                       attempted_count,
                                       success_count,
                                       failure_count,
                                       extra_success_count,
                                       deleted_items,
                                       deleted_count,
                                       added_items,
                                       added_count});
}

}  // namespace item_command_protocol
