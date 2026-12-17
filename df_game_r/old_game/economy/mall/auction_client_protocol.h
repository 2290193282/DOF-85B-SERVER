#ifndef OLDSRV_OLD_GAME_ECONOMY_MALL_AUCTION_CLIENT_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ECONOMY_MALL_AUCTION_CLIENT_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketBuf;

namespace auction_client_protocol {

enum {
    kAuctionRegistrationKeySize = 8,
    kAuctionCharacterNameSize = 13,
    kAuctionSearchMaximumItemKeyCount = 20,
    // Exact DNF12 C2S body widths recovered from the registered client
    // writers.  Variable-width CMD186 adds count * sizeof(uint32_t) to the
    // fixed prefix and two category bytes only for the normal-gold route.
    kAuctionAskAveragePricePointRequestSize = 6,
    kAuctionAskAveragePriceGoldRequestSize = 19,
    kAuctionRegistItemRequestSize = 28,
    kAuctionRegistItemGoldRequestSize = 37,
    kAuctionRegistCancelRequestSize = 9,
    kAuctionBiddingPointRequestSize = 13,
    kAuctionBiddingPointWithItemRequestSize = 17,
    kAuctionBiddingGoldRequestSize = 26,
    kAuctionSearchByItemKeyFixedRequestSize = 10,
    kAuctionSearchByItemKeyGoldCategorySize = 2,
    kAuctionMyRegistedItemInfoRequestSize = 1,
    kAuctionMyBiddingInfoRequestSize = 1,
    kAuctionServiceItemInfoSize = 0x35,
    kAuctionClientItemInfoSize = 0x53,
    kAuctionServiceSearchResultRowSize = 0x89,
    kAuctionServiceMyRegistedResultRowSize = 0x75,
    kAuctionServiceMyBiddingResultRowSize = 0x7d,
    kAuctionSearchResultRowSize = 0xa7,
    kAuctionMyRegistedResultRowSize = 0x93,
    kAuctionMyBiddingResultRowSize = 0x9b,
    kAuctionClientGrowthProgressOffset = 0x34,
    kAuctionClientGrowthFatigueOffset = 0x3d,
};

struct AskAveragePriceRequest {
    uint8_t payment_type;
    uint32_t item_index;
    uint8_t item_attribute_0;
    bool item_attribute_1_present;
    uint8_t item_attribute_1;
    uint8_t option_id[3];
    uint16_t option_category[3];
    uint8_t option_grade[3];
};

struct RegistItemRequest {
    uint8_t payment_type;
    uint8_t item_space;
    uint16_t item_slot;
    uint32_t item_index;
    uint32_t item_count;
    int32_t starting_bid_total;
    int32_t buyout_total;
    int32_t unit_buyout_value;
    uint32_t registration_duration_hours;
    uint16_t option_category[3];
    uint8_t option_grade[3];
};

struct RegistCancelRequest {
    uint8_t payment_type;
    uint8_t registration_key[kAuctionRegistrationKeySize];
};

struct BiddingRequest {
    uint8_t payment_type;
    uint32_t bid_value;
    uint8_t registration_key[kAuctionRegistrationKeySize];
    bool item_index_present;
    uint32_t item_index;
    uint8_t source_character_name[kAuctionCharacterNameSize];
};

struct SearchByItemKeyRequest {
    uint8_t payment_type;
    uint32_t query_value;
    uint8_t filter_value_0;
    uint8_t filter_value_1;
    uint8_t item_key_count;
    uint16_t filter_value_2;
    uint32_t item_keys[kAuctionSearchMaximumItemKeyCount];
    bool category_filters_present;
    uint8_t category_filter_0;
    uint8_t category_filter_1;
};

struct MyRegistedItemInfoRequest {
    uint8_t payment_type;
};

struct MyBiddingInfoRequest {
    uint8_t reserved_zero;
};

// Each reader is an exact target-client C2S contract.  On failure it restores
// the PacketBuf cursor and leaves the destination object unchanged.
bool ReadAskAveragePriceRequest(PacketBuf& packet,
                                AskAveragePriceRequest* request);
bool ReadRegistItemRequest(PacketBuf& packet, RegistItemRequest* request);
// CN sends aggregate prices plus the independently encoded unit buyout.
// Check their consistency before projecting the legacy service request.
bool ValidateRegistItemPricing(const RegistItemRequest& request);
bool ReadRegistCancelRequest(PacketBuf& packet,
                             RegistCancelRequest* request);
bool ReadBiddingRequest(PacketBuf& packet, BiddingRequest* request);
bool ReadSearchByItemKeyRequest(PacketBuf& packet,
                                SearchByItemKeyRequest* request);
bool ReadMyRegistedItemInfoRequest(PacketBuf& packet,
                                   MyRegistedItemInfoRequest* request);
bool ReadMyBiddingInfoRequest(PacketBuf& packet,
                              MyBiddingInfoRequest* request);

bool BuildAskAveragePriceSuccess(PacketBuf& destination,
                                 uint8_t payment_type,
                                 int32_t representative_price,
                                 const int32_t first_price_values[3],
                                 const int32_t second_price_values[3]);
bool BuildSimpleAuctionResult(PacketBuf& destination,
                              int command_id,
                              bool success,
                              uint8_t error_code,
                              uint8_t payment_type);
bool BuildAuctionFailure(PacketBuf& destination,
                         int command_id,
                         uint8_t error_code,
                         uint8_t payment_type);

// The list bodies start immediately after the Inter charac_no.  Validation is
// performed against the target client's exact row width before a scratch
// response is committed to destination.
bool ValidateSearchResultBody(const char* body, size_t body_size);
bool ValidateMyRegistedResultBody(const char* body, size_t body_size);
bool ValidateMyBiddingResultBody(const char* body, size_t body_size);
bool BuildSearchResultSuccess(PacketBuf& destination,
                              const char* body,
                              size_t body_size);
bool BuildMyRegistedResultSuccess(PacketBuf& destination,
                                  const char* body,
                                  size_t body_size);
bool BuildMyBiddingResultSuccess(PacketBuf& destination,
                                  const char* body,
                                  size_t body_size);

// The restored auction service still returns the earlier 0x35-byte item
// object, while the target client embeds the 0x53-byte object in all three
// result rows.  These projections preserve every common field, relocate the
// proven RandomOption/upgrade/reserved members to their target offsets, derive
// the two packed option values with the shared item-notification rule, and
// initialize only genuinely target-only state to its constructor defaults.
bool ProjectAuctionSearchResultRows(const char* service_rows,
                                    size_t service_rows_size,
                                    char* client_rows,
                                    size_t client_rows_size);
bool ProjectAuctionMyRegistedResultRows(const char* service_rows,
                                        size_t service_rows_size,
                                        char* client_rows,
                                        size_t client_rows_size);
bool ProjectAuctionMyBiddingResultRows(const char* service_rows,
                                       size_t service_rows_size,
                                       char* client_rows,
                                       size_t client_rows_size);

// Applies the target-only growth sidecar after the immutable 0x35 -> 0x53
// projection.  Keeping this write in the protocol provider makes the two
// cross-version offsets independently testable and prevents bridge callers
// from treating the new fields as an append-only tail.
bool SetAuctionProjectedItemGrowth(char* client_item,
                                   size_t client_item_size,
                                   uint16_t growth_progress,
                                   uint8_t growth_fatigue);

}  // namespace auction_client_protocol

#endif  // OLDSRV_OLD_GAME_ECONOMY_MALL_AUCTION_CLIENT_PROTOCOL_H_
