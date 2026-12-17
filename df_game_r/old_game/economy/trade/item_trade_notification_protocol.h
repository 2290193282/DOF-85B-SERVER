#ifndef OLDSRV_OLD_GAME_ECONOMY_TRADE_ITEM_TRADE_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ECONOMY_TRADE_ITEM_TRADE_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketBuf;
class PacketGuard;
class CInventory;
class CUser;
struct Inven_Item;

namespace item_trade_notification {

enum { kMaximumRandomOptionValues = 2 };

enum ItemNotificationRawOptionProfile {
    ITEM_NOTIFICATION_RAW_OPTION_FULL = 0,
    // CMD215 reads count + raw triples + initial seed only.  It does not
    // consume the changed-slot selector/override suffix used by sub_A86350.
    ITEM_NOTIFICATION_RAW_OPTION_COMPACT = 1,
};

// These are C++ ABI owners, not packed wire overlays.  The CN projection grew
// when the equipment-effect/raw-option fields were added.  Keep a version in
// each real type name so a stale object file cannot link to a writer/reader
// built for the larger owner.  The aliases below are source conveniences only;
// they do not retain the old mangled linker symbols.
struct RawRandomOptionWireCnV2 {
    uint8_t option_count;
    uint8_t option_index[3];
    uint8_t first_value[3];
    uint8_t second_value[3];
    uint8_t initial_seed;
    uint8_t changed_slot;
    uint8_t changed_seed;
    uint8_t changed_option_index;
    uint8_t changed_first_value;
    uint8_t changed_second_value;
};
typedef RawRandomOptionWireCnV2 RawRandomOptionWire;

// The optional period has three semantically different outcomes.  Do not
// collapse Reject into Absent: doing so changes the length of the remainder
// of a target-client item record after an unresolved positive prototype.
enum CreaturePeriodResolution {
    CREATURE_PERIOD_REJECT = 0,
    CREATURE_PERIOD_ABSENT = 1,
    CREATURE_PERIOD_PRESENT = 2,
};

// Target-client projection shared by NOTI13, NOTI14 and NOTI15.  The wire
// count is u8, but the clean client gives the reader only two i32 slots.
struct ItemNotificationTailCnV2 {
    int32_t chronicle_random_value;
    uint8_t random_option_count;
    int32_t random_option_values[kMaximumRandomOptionValues];
    // Every clean-client full-item reader consumes these immediately after
    // ReadItemRandomOptionValueList.  The u16 is the persisted equipment
    // effect id; the following counted block is the canonical 14-byte
    // RandomOption owner serialized by put_packet_random_option().
    uint16_t equipment_effect_id;
    RawRandomOptionWire raw_random_option;
    uint8_t upgrade_separate;
    uint8_t trade_restriction;
    uint8_t reserved0;
    uint16_t growth_progress;
    uint8_t growth_fatigue;
    uint8_t reserved4;
};
typedef ItemNotificationTailCnV2 ItemNotificationTail;

struct ChangeItemTradeItemRecordCnV2 {
    uint16_t trade_slot;
    int32_t item_id;
    int32_t item_value;
    uint8_t item_attr;
    uint16_t avatar_select;
    int32_t extend_info;
    uint8_t amplify_type;
    uint8_t amplify_lock;
    uint16_t amplify_value;
    bool has_creature_period;
    int32_t creature_period;
    ItemNotificationTail tail;
};
typedef ChangeItemTradeItemRecordCnV2 ChangeItemTradeItemRecord;

// Pin the native owner layout as well as its name.  A future field change
// requires a new ABI version and rebuilding every caller that owns storage.
static_assert(sizeof(RawRandomOptionWireCnV2) == 16,
              "CN V2 raw-option owner ABI changed; bump its ABI version");
static_assert(sizeof(ItemNotificationTailCnV2) == 44 &&
                  offsetof(ItemNotificationTailCnV2, equipment_effect_id) == 16 &&
                  offsetof(ItemNotificationTailCnV2, raw_random_option) == 18 &&
                  offsetof(ItemNotificationTailCnV2, growth_progress) == 38 &&
                  offsetof(ItemNotificationTailCnV2, reserved4) == 41,
              "CN V2 item-tail owner ABI changed; bump its ABI version");
static_assert(sizeof(ChangeItemTradeItemRecordCnV2) == 76 &&
                  offsetof(ChangeItemTradeItemRecordCnV2, tail) == 32,
              "CN V2 trade-record owner ABI changed; bump its ABI version");

struct CancelItemTradeEntry {
    uint16_t trade_slot;
    uint8_t destination_item_space;
    uint16_t destination_slot;
};

struct FinishItemTradeEntry {
    uint16_t source_trade_slot;
    uint16_t destination_inventory_slot;
};

// Maps the official fixed Inven_Item owner plus its GUID sidecar to the
// target-only wire projection.  A missing growth sidecar is the proven zero
// state; an unavailable runtime policy owner is a hard failure.
bool ProjectItemNotificationTail(const Inven_Item& item,
                                 ItemNotificationTail* tail);

// The DNF12 client decides whether an item record contains the optional
// creature-period i32 from its own PVF prototype.  Positive item ids whose
// prototype or creature manager cannot be resolved must therefore fail
// closed instead of silently choosing the shorter non-creature shape.
CreaturePeriodResolution ResolveItemNotificationCreaturePeriod(
    const CInventory* inventory,
    const Inven_Item& item,
    int current_tick,
    int32_t* creature_period);

// Validates every owner dereferenced by the official Third-Chronicle writer
// before a record starts.  The append helper then requires at least the count
// byte and a clean PacketBuf state, because the 0828 ABI return value is zero
// for both a valid empty list and an early failure.
bool PreflightItemNotificationThirdChronicle(const CUser* user,
                                             const Inven_Item& item);
bool AppendItemNotificationThirdChronicle(PacketGuard& packet,
                                          CUser* user,
                                          const Inven_Item& item);

bool AppendProjectedItemNotificationTail(PacketBuf& packet,
                                         const Inven_Item& item);
bool AppendProjectedItemNotificationTail(
    PacketBuf& packet,
    const Inven_Item& item,
    ItemNotificationRawOptionProfile profile);

bool AppendRawRandomOption(
    PacketBuf& packet,
    const RawRandomOptionWire& raw,
    ItemNotificationRawOptionProfile profile =
        ITEM_NOTIFICATION_RAW_OPTION_FULL);

// Appends only the exact shared tail.  The caller owns the already-open
// NOTI13/14 record and must check the return value before finalizing/sending.
bool AppendItemNotificationTail(PacketBuf& packet,
                                const ItemNotificationTail& tail);
bool AppendItemNotificationTail(
    PacketBuf& packet,
    const ItemNotificationTail& tail,
    ItemNotificationRawOptionProfile profile);

bool AppendEmptyItemNotificationRecord(PacketBuf& packet,
                                       uint16_t item_slot,
                                       int32_t item_id,
                                       int32_t item_value,
                                       const ItemNotificationTail& tail);
bool AppendEmptyItemNotificationRecord(
    PacketBuf& packet,
    uint16_t item_slot,
    int32_t item_id,
    int32_t item_value,
    const ItemNotificationTail& tail,
    ItemNotificationRawOptionProfile profile);

bool AppendProjectedEmptyItemNotificationRecord(PacketBuf& packet,
                                                uint16_t item_slot,
                                                int32_t item_id,
                                                int32_t item_value,
                                                const Inven_Item& empty_item);

// A scratch record starts at PacketBuf::PACKET_HEADER_SIZE.  This performs one
// capacity-checked body append, so a failed row never leaves a partial record
// in a NOTI13/14 aggregate.
bool CommitItemNotificationRecord(PacketBuf& destination,
                                  PacketBuf& record);

// Publishes an already finalized whole notification into a caller-owned
// destination.  This is the list-owner counterpart to the scratch-row commit:
// the destination is untouched until every header, row and finalization check
// has succeeded in the private candidate.
bool CommitFinalizedItemNotification(PacketBuf& destination,
                                     const PacketBuf& candidate);

// Whole-packet builders are failure atomic: destination remains byte-for-byte
// unchanged unless every put and finalization succeeds.
bool BuildChangeItemTradeItemNotification(
    PacketBuf& destination,
    const ChangeItemTradeItemRecord& record);

bool BuildCancelItemTradeNotification(PacketBuf& destination,
                                       const CancelItemTradeEntry* entries,
                                       size_t entry_count);

// Builds directly into caller-owned scratch storage.  Trade owners allocate
// both participant packets before staging inventory changes, so no allocation
// or projection is allowed between a successful stage and the live commit.
bool PrepareCancelItemTradeNotification(PacketBuf& candidate,
                                         const CancelItemTradeEntry* entries,
                                         size_t entry_count);

bool BuildItemTradeStateNotification(PacketBuf& destination,
                                     uint16_t participant_unique_id,
                                     uint8_t trade_state);

bool BuildFinishItemTradeNotification(PacketBuf& destination,
                                       const FinishItemTradeEntry* entries,
                                       size_t entry_count);
bool PrepareFinishItemTradeNotification(PacketBuf& candidate,
                                         const FinishItemTradeEntry* entries,
                                         size_t entry_count);

}  // namespace item_trade_notification

#endif  // OLDSRV_OLD_GAME_ECONOMY_TRADE_ITEM_TRADE_NOTIFICATION_PROTOCOL_H_
