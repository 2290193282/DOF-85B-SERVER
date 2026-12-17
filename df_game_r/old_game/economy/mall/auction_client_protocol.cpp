#include "old_game/economy/mall/auction_client_protocol.h"

#include "infra/log/format/trace.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "old_game/economy/equipment/fixed_item_info_client_protocol.h"

#include <limits.h>
#include <new>
#include <string.h>

namespace auction_client_protocol {
namespace {

static_assert(ENUM_CMDPACKET_AUCTION_ASK_AVERAGE_PRICE == 182 &&
                  ENUM_CMDPACKET_AUCTION_REGIST_ITEM == 183 &&
                  ENUM_CMDPACKET_AUCTION_REGIST_CANCEL == 184 &&
                  ENUM_CMDPACKET_AUCTION_BIDDING == 185 &&
                  ENUM_CMDPACKET_AUCTION_SEARCH_BY_ITEMKEY == 186 &&
                  ENUM_CMDPACKET_AUCTION_MY_REGISTED_ITEM_INFO == 188 &&
                  ENUM_CMDPACKET_AUCTION_MY_BIDDING_INFO == 189,
              "DNF12 registered auction command ids must not drift");

static_assert(kAuctionServiceItemInfoSize ==
                      fixed_item_info_client_protocol::kServiceItemInfoSize &&
                  kAuctionClientItemInfoSize ==
                      fixed_item_info_client_protocol::kClientItemInfoSize &&
                  kAuctionClientGrowthProgressOffset ==
                      fixed_item_info_client_protocol::
                          kClientGrowthProgressOffset &&
                  kAuctionClientGrowthFatigueOffset ==
                      fixed_item_info_client_protocol::
                          kClientGrowthFatigueOffset,
              "auction and shared fixed-item projections diverged");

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

bool BeginCommand(PacketBuf& packet, int command_id) {
    return packet.clear() != 0 &&
           packet.put_header(ENUM_PACKETCLASS_CMDPACKET, command_id) == 1;
}

bool FinalizeCandidate(PacketBuf& packet) {
    return packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           packet.finalize(true) != 0 && packet.is_finallized() &&
           packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool CommitCandidate(PacketBuf& destination, const PacketBuf& candidate) {
    if (destination.clear() == 0) {
        return false;
    }
    destination.copy(candidate);
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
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

bool ReadPaymentType(PacketBuf& packet, unsigned char* payment_type) {
    return payment_type && packet.get_byte(*payment_type) == 1 &&
           *payment_type <= 1u;
}

bool IsAuctionCommand(int command_id) {
    return command_id == ENUM_CMDPACKET_AUCTION_ASK_AVERAGE_PRICE ||
           command_id == ENUM_CMDPACKET_AUCTION_REGIST_ITEM ||
           command_id == ENUM_CMDPACKET_AUCTION_REGIST_CANCEL ||
           command_id == ENUM_CMDPACKET_AUCTION_BIDDING ||
           command_id == ENUM_CMDPACKET_AUCTION_SEARCH_BY_ITEMKEY ||
           command_id == ENUM_CMDPACKET_AUCTION_MY_REGISTED_ITEM_INFO ||
           command_id == ENUM_CMDPACKET_AUCTION_MY_BIDDING_INFO;
}

bool FailureIncludesPaymentType(int command_id, uint8_t error_code) {
    if (error_code == 126u || error_code == 206u || error_code == 123u ||
        error_code == 137u) {
        return false;
    }
    if (command_id >= ENUM_CMDPACKET_AUCTION_ASK_AVERAGE_PRICE &&
        command_id <= ENUM_CMDPACKET_AUCTION_SEARCH_BY_ITEMKEY &&
        (error_code == 210u || error_code == 105u)) {
        return false;
    }
    return true;
}

uint16_t ReadU16(const unsigned char* bytes) {
    return static_cast<uint16_t>(bytes[0]) |
           static_cast<uint16_t>(static_cast<uint16_t>(bytes[1]) << 8u);
}

bool ValidateCountedBody(const char* body,
                         size_t body_size,
                         size_t count_offset,
                         size_t count_width,
                         size_t row_offset,
                         size_t row_size) {
    if (!body || (count_width != 1u && count_width != 2u) ||
        count_offset > body_size || count_width > body_size - count_offset ||
        row_offset > body_size || row_size == 0u) {
        return false;
    }

    const unsigned char* const bytes =
        reinterpret_cast<const unsigned char*>(body);
    const size_t count = count_width == 1u
                             ? static_cast<size_t>(bytes[count_offset])
                             : static_cast<size_t>(ReadU16(bytes + count_offset));
    if (count > (SIZE_MAX - row_offset) / row_size) {
        return false;
    }
    const size_t exact_size = row_offset + count * row_size;
    const size_t response_prefix =
        static_cast<size_t>(PacketBuf::PACKET_HEADER_SIZE) + 1u;
    return exact_size == body_size &&
           response_prefix <=
               static_cast<size_t>(PacketBuf::PACKET_BUFFER_LIMIT) &&
           exact_size <=
               static_cast<size_t>(PacketBuf::PACKET_BUFFER_LIMIT) -
                   response_prefix;
}

bool ProjectAuctionRows(const char* service_rows,
                        size_t service_rows_size,
                        size_t service_row_size,
                        size_t item_offset,
                        char* client_rows,
                        size_t client_rows_size,
                        size_t client_row_size) {
    if ((!service_rows && service_rows_size != 0u) ||
        (!client_rows && client_rows_size != 0u) || service_row_size == 0u ||
        client_row_size !=
            service_row_size + kAuctionClientItemInfoSize -
                                   kAuctionServiceItemInfoSize ||
        item_offset > service_row_size ||
        kAuctionServiceItemInfoSize > service_row_size - item_offset ||
        service_rows_size % service_row_size != 0u) {
        return false;
    }
    const size_t row_count = service_rows_size / service_row_size;
    if (row_count > SIZE_MAX / client_row_size ||
        row_count * client_row_size != client_rows_size) {
        return false;
    }

    const size_t service_suffix_offset =
        item_offset + kAuctionServiceItemInfoSize;
    const size_t client_suffix_offset = item_offset + kAuctionClientItemInfoSize;
    const size_t suffix_size = service_row_size - service_suffix_offset;
    for (size_t row_index = 0u; row_index < row_count; ++row_index) {
        const unsigned char* const source =
            reinterpret_cast<const unsigned char*>(service_rows) +
            row_index * service_row_size;
        unsigned char* const destination =
            reinterpret_cast<unsigned char*>(client_rows) +
            row_index * client_row_size;
        memcpy(destination, source, item_offset);
        if (!fixed_item_info_client_protocol::ProjectClientFixedItemInfo(
                source + item_offset,
                kAuctionServiceItemInfoSize,
                destination + item_offset,
                kAuctionClientItemInfoSize)) {
            return false;
        }
        memcpy(destination + client_suffix_offset,
               source + service_suffix_offset,
               suffix_size);
    }
    return true;
}

struct AskAveragePriceSuccessWriter {
    uint8_t payment_type;
    int32_t representative_price;
    const int32_t* first_price_values;
    const int32_t* second_price_values;

    bool operator()(PacketBuf& packet) const {
        if (!first_price_values || !second_price_values ||
            !BeginCommand(packet, ENUM_CMDPACKET_AUCTION_ASK_AVERAGE_PRICE) ||
            packet.put_byte(1) != 1 ||
            packet.put_byte(static_cast<int>(payment_type)) != 1 ||
            packet.put_int(representative_price) != 1) {
            return false;
        }
        for (int index = 0; index < 3; ++index) {
            if (packet.put_int(first_price_values[index]) != 1) {
                return false;
            }
        }
        for (int index = 0; index < 3; ++index) {
            if (packet.put_int(second_price_values[index]) != 1) {
                return false;
            }
        }
        return true;
    }
};

struct SimpleAuctionResultWriter {
    int command_id;
    bool success;
    uint8_t error_code;
    uint8_t payment_type;
    bool include_failure_payment;

    bool operator()(PacketBuf& packet) const {
        if (!BeginCommand(packet, command_id) ||
            packet.put_byte(success ? 1 : 0) != 1) {
            return false;
        }
        if (!success && packet.put_byte(static_cast<int>(error_code)) != 1) {
            return false;
        }
        return success || include_failure_payment
                   ? packet.put_byte(static_cast<int>(payment_type)) == 1
                   : true;
    }
};

struct ListSuccessWriter {
    int command_id;
    const char* body;
    size_t body_size;

    bool operator()(PacketBuf& packet) const {
        return body_size <= static_cast<size_t>(INT_MAX) &&
               BeginCommand(packet, command_id) &&
               packet.put_byte(1) == 1 &&
               (body_size == 0u ||
                packet.put_binary(body, static_cast<int>(body_size)) == 1);
    }
};

}  // namespace

// CLIENT_IDA_EVIDENCE: CMD182 writers 0x00DE98A0 and 0x01AC1040.
// Cera emits payment/u32/u8. Normal calls 0x1ACC8F0 between its two
// attribute bytes: three (option:u8, category:u16, grade:u8) records.
bool ReadAskAveragePriceRequest(PacketBuf& packet,
                                AskAveragePriceRequest* request) {
    if (!request) {
        return false;
    }
    PacketCursorRollback rollback(packet);
    AskAveragePriceRequest decoded = {};
    unsigned char payment_type = 0u;
    unsigned int item_index = 0u;
    unsigned char attribute_0 = 0u;
    unsigned char attribute_1 = 0u;
    if (!ReadPaymentType(packet, &payment_type) ||
        packet.get_int(item_index) != 1 || packet.get_byte(attribute_0) != 1) {
        return false;
    }
    if (payment_type == 0u) {
        for (unsigned int index = 0; index < 3u; ++index) {
            if (packet.get_byte(decoded.option_id[index]) != 1 ||
                packet.get_short(decoded.option_category[index]) != 1 ||
                packet.get_byte(decoded.option_grade[index]) != 1 ||
                decoded.option_category[index] > 30000u) return false;
        }
        if (packet.get_byte(attribute_1) != 1) return false;
    }
    if (!packet.is_business_read_complete()) return false;
    decoded.payment_type = payment_type;
    decoded.item_index = item_index;
    decoded.item_attribute_0 = attribute_0;
    decoded.item_attribute_1_present = payment_type == 0u;
    decoded.item_attribute_1 = attribute_1;
    *request = decoded;
    rollback.Commit();
    return true;
}

// CLIENT_IDA_EVIDENCE: CMD183 Cera writer 0x00DEA450 writes its six u32
// fields at 0x00DEA525/533/541/54E/55C/56F.  Normal writer 0x01AC0320
// writes its six u32 fields at 0x01AC04ED/0507/0514/0521/0531/0544.
// Normal additionally calls 0x1ACC8F0 after the sixth value, appending
// three (category:u16, grade:u8) records. Cera has no option suffix.
bool ReadRegistItemRequest(PacketBuf& packet, RegistItemRequest* request) {
    if (!request) {
        return false;
    }
    PacketCursorRollback rollback(packet);
    RegistItemRequest decoded = {};
    unsigned char payment_type = 0u;
    unsigned char item_space = 0u;
    unsigned short item_slot = 0u;
    unsigned int item_index = 0u;
    unsigned int item_count = 0u;
    int starting_bid_total = 0;
    int buyout_total = 0;
    int unit_buyout_value = 0;
    unsigned int duration_hours = 0u;
    if (!ReadPaymentType(packet, &payment_type) ||
        packet.get_byte(item_space) != 1 || packet.get_short(item_slot) != 1 ||
        packet.get_int(item_index) != 1 || packet.get_int(item_count) != 1 ||
        packet.get_int(starting_bid_total) != 1 ||
        packet.get_int(buyout_total) != 1 ||
        packet.get_int(unit_buyout_value) != 1 ||
        packet.get_int(duration_hours) != 1) {
        return false;
    }
    if (payment_type == 0u) {
        for (unsigned int index = 0; index < 3u; ++index) {
            if (packet.get_short(decoded.option_category[index]) != 1 ||
                packet.get_byte(decoded.option_grade[index]) != 1 ||
                decoded.option_category[index] > 30000u) return false;
        }
    }
    if (!packet.is_business_read_complete()) return false;
    decoded.payment_type = payment_type;
    decoded.item_space = item_space;
    decoded.item_slot = item_slot;
    decoded.item_index = item_index;
    decoded.item_count = item_count;
    decoded.starting_bid_total = starting_bid_total;
    decoded.buyout_total = buyout_total;
    decoded.unit_buyout_value = unit_buyout_value;
    decoded.registration_duration_hours = duration_hours;
    *request = decoded;
    rollback.Commit();
    return true;
}

bool ValidateRegistItemPricing(const RegistItemRequest& request) {
    if (request.payment_type > 1u ||
        (request.registration_duration_hours != 24u &&
         request.registration_duration_hours != 48u) ||
        !request.item_count || request.item_count > static_cast<uint32_t>(INT_MAX))
        return false;
    if (request.payment_type == 1u)
        return request.item_count == 1u && request.unit_buyout_value == 0;
    if (request.unit_buyout_value < 0) return false;
    if (request.buyout_total == -1) return request.unit_buyout_value == 0;
    return request.buyout_total > 0 && request.unit_buyout_value > 0 &&
        static_cast<uint64_t>(request.unit_buyout_value) * request.item_count ==
            static_cast<uint64_t>(request.buyout_total);
}

bool ReadRegistCancelRequest(PacketBuf& packet,
                             RegistCancelRequest* request) {
    if (!request) {
        return false;
    }
    PacketCursorRollback rollback(packet);
    RegistCancelRequest decoded = {};
    unsigned char payment_type = 0u;
    if (!ReadPaymentType(packet, &payment_type) ||
        packet.get_binary(
            reinterpret_cast<char*>(decoded.registration_key),
            kAuctionRegistrationKeySize) != 1 ||
        !packet.is_business_read_complete()) {
        return false;
    }
    decoded.payment_type = payment_type;
    *request = decoded;
    rollback.Commit();
    return true;
}

bool ReadBiddingRequest(PacketBuf& packet, BiddingRequest* request) {
    if (!request) {
        return false;
    }
    PacketCursorRollback rollback(packet);
    BiddingRequest decoded = {};
    unsigned char payment_type = 0u;
    unsigned int bid_value = 0u;
    if (!ReadPaymentType(packet, &payment_type) ||
        packet.get_int(bid_value) != 1 ||
        packet.get_binary(reinterpret_cast<char*>(decoded.registration_key),
                          kAuctionRegistrationKeySize) != 1) {
        return false;
    }
    decoded.payment_type = payment_type;
    decoded.bid_value = bid_value;
    if (payment_type == 1u) {
        // Point bidding has either no tail or one complete optional u32.  Do
        // not use get_len(): inbound PacketBuf instances are not finalized.
        if (!packet.is_business_read_complete()) {
            unsigned int item_index = 0u;
            if (packet.is_len_end(static_cast<int>(sizeof(item_index))) ||
                packet.get_int(item_index) != 1 ||
                !packet.is_business_read_complete()) {
                return false;
            }
            decoded.item_index_present = true;
            decoded.item_index = item_index;
        }
    } else {
        if (packet.is_len_end(kAuctionCharacterNameSize) ||
            packet.get_binary(
                reinterpret_cast<char*>(decoded.source_character_name),
                kAuctionCharacterNameSize) != 1) {
            return false;
        }
    }
    if (!packet.is_business_read_complete()) {
        return false;
    }
    *request = decoded;
    rollback.Commit();
    return true;
}

namespace {

bool ReadSearchByItemKeyLegacyContract(PacketBuf& packet,
                                       SearchByItemKeyRequest* request) {
    PacketCursorRollback rollback(packet);
    SearchByItemKeyRequest decoded = {};
    unsigned char payment_type = 0u;
    unsigned int query_value = 0u;
    unsigned char filter_value_0 = 0u;
    unsigned char filter_value_1 = 0u;
    unsigned char item_key_count = 0u;
    unsigned short filter_value_2 = 0u;
    if (!ReadPaymentType(packet, &payment_type) ||
        packet.get_int(query_value) != 1 ||
        packet.get_byte(filter_value_0) != 1 ||
        packet.get_byte(filter_value_1) != 1 ||
        packet.get_byte(item_key_count) != 1 ||
        item_key_count > kAuctionSearchMaximumItemKeyCount ||
        packet.get_short(filter_value_2) != 1) {
        return false;
    }
    decoded.payment_type = payment_type;
    decoded.query_value = query_value;
    decoded.filter_value_0 = filter_value_0;
    decoded.filter_value_1 = filter_value_1;
    decoded.item_key_count = item_key_count;
    decoded.filter_value_2 = filter_value_2;
    for (unsigned int index = 0u; index < item_key_count; ++index) {
        unsigned int item_key = 0u;
        if (packet.get_int(item_key) != 1) {
            return false;
        }
        decoded.item_keys[index] = item_key;
    }
    if (payment_type == 0u) {
        unsigned char category_filter_0 = 0u;
        unsigned char category_filter_1 = 0u;
        if (packet.is_len_end(kAuctionSearchByItemKeyGoldCategorySize) ||
            packet.get_byte(category_filter_0) != 1 ||
            packet.get_byte(category_filter_1) != 1) {
            return false;
        }
        decoded.category_filters_present = true;
        decoded.category_filter_0 = category_filter_0;
        decoded.category_filter_1 = category_filter_1;
    }
    if (!packet.is_business_read_complete()) {
        return false;
    }
    *request = decoded;
    rollback.Commit();
    return true;
}

// CN12 wire capture (2026-09-25, 61-byte frame): the search body carries a
// 16-byte prefix (payment, query, two filter bytes, a reserved byte, a u16
// filter and an opaque eight-byte block), then the item keys at offset 16
// with the element count implied by the frame length, then a trailing filter
// block padded with cipher zeros.  Recover the keys from the non-zero u32
// run at offset 16; the trailing block stays uninterpreted so the refine and
// category filters keep their zero (unfiltered) defaults.
bool ReadSearchByItemKeyCn16Prefix(PacketBuf& packet,
                                   SearchByItemKeyRequest* request) {
    PacketCursorRollback rollback(packet);
    const int base = packet.get_index();
    const int body_size = packet.get_len() - base;
    const int key_block_offset = 16;
    if (body_size <
        key_block_offset + static_cast<int>(sizeof(unsigned int))) {
        return false;
    }
    unsigned char payment_type = 0u;
    unsigned int query_value = 0u;
    unsigned char filter_value_0 = 0u;
    unsigned char filter_value_1 = 0u;
    unsigned short filter_value_2 = 0u;
    if (!ReadPaymentType(packet, &payment_type) ||
        packet.get_int(query_value) != 1 ||
        packet.get_byte(filter_value_0) != 1 ||
        packet.get_byte(filter_value_1) != 1) {
        return false;
    }
    packet.set_index(base + 8);
    if (packet.get_short(filter_value_2) != 1) {
        return false;
    }
    packet.set_index(base + key_block_offset);
    unsigned int item_key_count = 0u;
    unsigned int item_keys[kAuctionSearchMaximumItemKeyCount];
    while (item_key_count < kAuctionSearchMaximumItemKeyCount) {
        unsigned int item_key = 0u;
        if (packet.get_int(item_key) != 1 || item_key == 0u) {
            break;
        }
        item_keys[item_key_count++] = item_key;
    }
    if (item_key_count == 0u) {
        return false;
    }
    SearchByItemKeyRequest decoded = {};
    decoded.payment_type = payment_type;
    decoded.query_value = query_value;
    decoded.filter_value_0 = filter_value_0;
    decoded.filter_value_1 = filter_value_1;
    decoded.item_key_count = static_cast<unsigned char>(item_key_count);
    decoded.filter_value_2 = filter_value_2;
    for (unsigned int index = 0u; index < item_key_count; ++index) {
        decoded.item_keys[index] = item_keys[index];
    }
    decoded.category_filters_present = payment_type == 0u;
    decoded.category_filter_0 = 0u;
    decoded.category_filter_1 = 0u;
    LogManager::logFormat(1,
                          "auction_client_protocol.cpp",
                          "ReadSearchByItemKeyCn16Prefix",
                          0,
                          "[AUCTION186][CN16] pay=%u query=%u f0=%u f1=%u "
                          "f2=%u body=%d keys=%u first=%u last=%u",
                          static_cast<unsigned int>(payment_type),
                          query_value,
                          static_cast<unsigned int>(filter_value_0),
                          static_cast<unsigned int>(filter_value_1),
                          static_cast<unsigned int>(filter_value_2),
                          body_size,
                          item_key_count,
                          item_keys[0],
                          item_keys[item_key_count - 1u]);
    *request = decoded;
    rollback.Commit();
    return true;
}

void LogRejectedSearchByItemKeyBody(PacketBuf& packet) {
    const int base = packet.get_index();
    int body_size = packet.get_len() - base;
    if (body_size < 0) {
        body_size = 0;
    }
    if (body_size > 96) {
        body_size = 96;
    }
    char hex[96 * 2 + 1];
    const char digits[] = "0123456789ABCDEF";
    unsigned char value = 0u;
    int count = 0;
    while (count < body_size && packet.get_byte(value) == 1) {
        hex[2 * count] = digits[value >> 4];
        hex[2 * count + 1] = digits[value & 15];
        ++count;
    }
    hex[2 * count] = 0;
    LogManager::logFormat(1,
                          "auction_client_protocol.cpp",
                          "ReadSearchByItemKeyRequest",
                          0,
                          "[AUCTION186][REJECT] base=%d body=%d hex=%s",
                          base,
                          packet.get_len() - base,
                          hex);
}

}  // namespace

bool ReadSearchByItemKeyRequest(PacketBuf& packet,
                                SearchByItemKeyRequest* request) {
    if (!request) {
        return false;
    }
    if (ReadSearchByItemKeyLegacyContract(packet, request) ||
        ReadSearchByItemKeyCn16Prefix(packet, request)) {
        return true;
    }
    LogRejectedSearchByItemKeyBody(packet);
    return false;
}

bool ReadMyRegistedItemInfoRequest(PacketBuf& packet,
                                   MyRegistedItemInfoRequest* request) {
    if (!request) {
        return false;
    }
    PacketCursorRollback rollback(packet);
    MyRegistedItemInfoRequest decoded = {};
    unsigned char payment_type = 0u;
    if (!ReadPaymentType(packet, &payment_type) ||
        !packet.is_business_read_complete()) {
        return false;
    }
    decoded.payment_type = payment_type;
    *request = decoded;
    rollback.Commit();
    return true;
}

bool ReadMyBiddingInfoRequest(PacketBuf& packet,
                              MyBiddingInfoRequest* request) {
    if (!request) {
        return false;
    }
    PacketCursorRollback rollback(packet);
    MyBiddingInfoRequest decoded = {};
    unsigned char reserved_zero = 0u;
    if (packet.get_byte(reserved_zero) != 1 || reserved_zero != 0u ||
        !packet.is_business_read_complete()) {
        return false;
    }
    decoded.reserved_zero = reserved_zero;
    *request = decoded;
    rollback.Commit();
    return true;
}

bool BuildAskAveragePriceSuccess(PacketBuf& destination,
                                 uint8_t payment_type,
                                 int32_t representative_price,
                                 const int32_t first_price_values[3],
                                 const int32_t second_price_values[3]) {
    if (payment_type > 1u) {
        return false;
    }
    AskAveragePriceSuccessWriter writer = {
        payment_type,
        representative_price,
        first_price_values,
        second_price_values,
    };
    return BuildCandidate(destination, writer);
}

bool BuildSimpleAuctionResult(PacketBuf& destination,
                              int command_id,
                              bool success,
                              uint8_t error_code,
                              uint8_t payment_type) {
    if ((command_id != ENUM_CMDPACKET_AUCTION_REGIST_ITEM &&
         command_id != ENUM_CMDPACKET_AUCTION_REGIST_CANCEL &&
         command_id != ENUM_CMDPACKET_AUCTION_BIDDING) ||
        payment_type > 1u) {
        return false;
    }
    SimpleAuctionResultWriter writer = {
        command_id,
        success,
        error_code,
        payment_type,
        success || FailureIncludesPaymentType(command_id, error_code),
    };
    return BuildCandidate(destination, writer);
}

bool BuildAuctionFailure(PacketBuf& destination,
                         int command_id,
                         uint8_t error_code,
                         uint8_t payment_type) {
    if (!IsAuctionCommand(command_id) || payment_type > 1u) {
        return false;
    }
    const SimpleAuctionResultWriter writer = {
        command_id,
        false,
        error_code,
        payment_type,
        FailureIncludesPaymentType(command_id, error_code),
    };
    return BuildCandidate(destination, writer);
}

bool ValidateSearchResultBody(const char* body, size_t body_size) {
    return ValidateCountedBody(body,
                               body_size,
                               5u,
                               2u,
                               7u,
                               kAuctionSearchResultRowSize);
}

bool ValidateMyRegistedResultBody(const char* body, size_t body_size) {
    return ValidateCountedBody(body,
                               body_size,
                               1u,
                               1u,
                               2u,
                               kAuctionMyRegistedResultRowSize);
}

bool ValidateMyBiddingResultBody(const char* body, size_t body_size) {
    return ValidateCountedBody(body,
                               body_size,
                               1u,
                               2u,
                               3u,
                               kAuctionMyBiddingResultRowSize);
}

bool BuildSearchResultSuccess(PacketBuf& destination,
                              const char* body,
                              size_t body_size) {
    if (!ValidateSearchResultBody(body, body_size)) {
        return false;
    }
    const ListSuccessWriter writer = {
        ENUM_CMDPACKET_AUCTION_SEARCH_BY_ITEMKEY, body, body_size};
    return BuildCandidate(destination, writer);
}

bool BuildMyRegistedResultSuccess(PacketBuf& destination,
                                  const char* body,
                                  size_t body_size) {
    if (!ValidateMyRegistedResultBody(body, body_size)) {
        return false;
    }
    const ListSuccessWriter writer = {
        ENUM_CMDPACKET_AUCTION_MY_REGISTED_ITEM_INFO, body, body_size};
    return BuildCandidate(destination, writer);
}

bool BuildMyBiddingResultSuccess(PacketBuf& destination,
                                 const char* body,
                                 size_t body_size) {
    if (!ValidateMyBiddingResultBody(body, body_size)) {
        return false;
    }
    const ListSuccessWriter writer = {
        ENUM_CMDPACKET_AUCTION_MY_BIDDING_INFO, body, body_size};
    return BuildCandidate(destination, writer);
}

bool ProjectAuctionSearchResultRows(const char* service_rows,
                                    size_t service_rows_size,
                                    char* client_rows,
                                    size_t client_rows_size) {
    return ProjectAuctionRows(service_rows,
                              service_rows_size,
                              kAuctionServiceSearchResultRowSize,
                              0x2au,
                              client_rows,
                              client_rows_size,
                              kAuctionSearchResultRowSize);
}

bool ProjectAuctionMyRegistedResultRows(const char* service_rows,
                                        size_t service_rows_size,
                                        char* client_rows,
                                        size_t client_rows_size) {
    return ProjectAuctionRows(service_rows,
                              service_rows_size,
                              kAuctionServiceMyRegistedResultRowSize,
                              0x1eu,
                              client_rows,
                              client_rows_size,
                              kAuctionMyRegistedResultRowSize);
}

bool ProjectAuctionMyBiddingResultRows(const char* service_rows,
                                       size_t service_rows_size,
                                       char* client_rows,
                                       size_t client_rows_size) {
    return ProjectAuctionRows(service_rows,
                              service_rows_size,
                              kAuctionServiceMyBiddingResultRowSize,
                              0x26u,
                              client_rows,
                              client_rows_size,
                              kAuctionMyBiddingResultRowSize);
}

bool SetAuctionProjectedItemGrowth(char* client_item,
                                   size_t client_item_size,
                                   uint16_t growth_progress,
                                   uint8_t growth_fatigue) {
    return fixed_item_info_client_protocol::SetClientFixedItemGrowth(
        client_item, client_item_size, growth_progress, growth_fatigue);
}

}  // namespace auction_client_protocol
