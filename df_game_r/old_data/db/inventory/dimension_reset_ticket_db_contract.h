#ifndef OLDSRV_DIMENSION_RESET_TICKET_DB_CONTRACT_H_
#define OLDSRV_DIMENSION_RESET_TICKET_DB_CONTRACT_H_

#include <stdint.h>

namespace dimension_reset_ticket_db {

enum {
    kInnerCode = 42,
    kMagic = 0x52544443u,  // CDTR
    kVersion = 1,
    kBasicItem = 10000681,
    kAdvancedItem = 10000682
};

enum Operation { kLoad = 1, kClaim = 2, kRelease = 3, kFinalize = 4 };
enum Code { kSuccess = 0, kDailyUsed = 1, kInvalid = 2,
            kDatabaseFailure = 3 };

#pragma pack(push, 1)
struct Request {
    uint32_t magic;
    uint32_t version;
    uint32_t operation;
    uint64_t token;
    int32_t user_idx;
    int32_t server_group;
    uint32_t account_id;
    uint32_t charac_no;
    uint32_t unique_id;
    uint32_t item_id;
    uint32_t game_day;
    int32_t source_slot;
    uint8_t item_space;
    uint8_t reserved[3];
};
struct Result {
    Request request;
    uint32_t code;
    uint32_t used_mask;  // bit 0: beginner; bit 1: advanced, only for kLoad
};
#pragma pack(pop)

static_assert(sizeof(Request) == 56u && sizeof(Result) == 64u,
              "dimension reset DB wire ABI changed");

inline bool IsVoucher(uint32_t item_id) {
    return item_id == kBasicItem || item_id == kAdvancedItem;
}
inline bool ValidRequest(const Request& request) {
    if (request.magic != kMagic || request.version != kVersion ||
        request.operation < kLoad || request.operation > kFinalize ||
        !request.token || request.user_idx < 0 ||
        request.server_group < 0 || request.server_group >= 18 ||
        !request.account_id || !request.charac_no || !request.unique_id ||
        request.game_day < 2000001u || request.game_day > 2100366u ||
        request.reserved[0] || request.reserved[1] || request.reserved[2]) {
        return false;
    }
    return request.operation == kLoad
        ? request.item_id == 0u && request.source_slot == -1 &&
              request.item_space == 0u
        : IsVoucher(request.item_id) && request.source_slot >= 3 &&
              request.source_slot < 352 && request.item_space == 0u;
}
inline bool ValidResult(const Result& result) {
    return ValidRequest(result.request) && result.code <= kDatabaseFailure &&
           result.used_mask <= 3u &&
           (result.request.operation == kLoad || result.used_mask == 0u) &&
           (result.request.operation != kLoad ||
            result.code != kDailyUsed);
}

}  // namespace dimension_reset_ticket_db

#endif  // OLDSRV_DIMENSION_RESET_TICKET_DB_CONTRACT_H_
