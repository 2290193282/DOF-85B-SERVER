#ifndef OLDSRV_DB_LOAD_INVENTORY_PAYLOAD_H_
#define OLDSRV_DB_LOAD_INVENTORY_PAYLOAD_H_

#include "common/config.h"
#include "old_data/db/inventory/expand_equipslot_payload.h"
#include "old_data/db/creature/creature_item_detail_payload.h"
#include "old_game/player/core/character_tag_data.h"
#include "old_game/economy/equipment/avatar_equipment_value_types.h"
#include "old_game/economy/equipment/item_option.h"
#include "old_data/db/character/tag_charac_info_payload.h"
#include "old_game/dungeon/instance/dungeon_pvp_value_types.h"
#include "old_game/economy/inventory/inventory.h"

#include <stddef.h>
#include <stdint.h>


// IDA_EA: 0x844D406. DB_LoadInventory::GetItemLock @0x840D766
// validates this record with an eight-byte modulus.
struct stItemLockInfo {
    stItemLockInfo();

    uint32_t lock_time;             // +0x00
    uint8_t lock_type;              // +0x04
    uint8_t lock_state;             // +0x05
    uint8_t lock_reason;            // +0x06
    uint8_t lock_owner;             // +0x07
};

// IDA_EA: 0x848F976. CCreatureMgr::LoadCreatureTempPeriod consumes the
// creature id followed by the absolute expiration time.
struct SIG_POSTAL_CREATURE_TEMP_PERIOD {
    SIG_POSTAL_CREATURE_TEMP_PERIOD();

    int32_t creature_id;            // +0x00
    int32_t expiration_time;        // +0x04
};

// IDA_EA: 0x848F9D0/0x848F9E4/0x8491CF2/0x8694CD2.
// CUser::GetDimensionRentInfo @0x8676BEC writes these exact eight-byte rows.
struct SIG_SAVE_DIMENSION_RENT_INFO {
    SIG_SAVE_DIMENSION_RENT_INFO();
    SIG_SAVE_DIMENSION_RENT_INFO* clear();

    uint32_t item_id;               // +0x00
    uint8_t rental_type;            // +0x04
    uint8_t inventory_slot;         // +0x05
    uint8_t equipped;               // +0x06
    uint8_t rental_state;           // +0x07
};

struct SIG_SAVE_DIMENSION_RENT_ITEM {
    SIG_SAVE_DIMENSION_RENT_ITEM();
    bool clear();

    SIG_SAVE_DIMENSION_RENT_INFO items[11];
};

#pragma pack(push, 1)

// Semantic database view of the canonical 0x3D Inven_Item. Every offset is
// read or written by DB_LoadInventory::_GetUserAvatar @0x840BE8A or
// DB_LoadInventory::GetUserCreature @0x840CA74. The remaining subrecords use
// their canonical public types instead of anonymous byte storage.
struct InventoryItemDbFields {
    uint8_t item_state;                         // +0x00
    uint8_t item_type;                          // +0x01
    uint32_t item_id;                           // +0x02
    uint8_t item_attribute;                     // +0x06
    uint32_t ui_id;                             // +0x07
    uint16_t endurance_or_ability;              // +0x0B
    uint16_t hidden_option;                     // +0x0D
    uint16_t emblem_endurance;                  // +0x0F
    stAmplifyOption_t amplify_option;            // +0x11
    itemGloballyUniqueIdentifier_t unique_id;   // +0x15
    ChronicleRandomOptionInfo chronicle_option; // +0x1F
    uint8_t upgrade_separate_flags;             // +0x33
    ReservedCapacity reserved_capacity;         // +0x34
};

#pragma pack(pop)

// IDA_EA: 0x8491D26. Stream::GetOutBuffer<SIG_LOAD_INVENTORY>
// @0x84507F2 uses the complete target inventory ABI extent.
// Natural outer alignment is preserved without guessed padding arrays.
struct SIG_LOAD_INVENTORY {
    SIG_LOAD_INVENTORY();

    uint32_t account_id;                         // +0x00000
    uint32_t charac_no;                          // +0x00004
    uint32_t tag_charac_no;                      // +0x00008
    TAG_CHARAC_INVEN_DATA tag_inventory;         // +0x0000C
    uint32_t result;
    uint32_t money;
    uint32_t coin;
    uint32_t pay_coin;
    uint32_t event_coin;
    Inven_Item avatar_equipment[oldsrv::config::kAvatarInventoryItemCount];
    Inven_Item inventory[oldsrv::config::kMainInventoryItemCount];
    Inven_Item avatar_inventory[oldsrv::config::kAvatarEquipmentTypeCount];
    Inven_Item equipment[oldsrv::config::kOrdinaryEquipmentTypeCount];
    int32_t cargo_capacity;
    Inven_Item cargo[oldsrv::config::kCargoInventoryItemCount];
    int32_t avatar_count;
    AvatarDetailInfo avatar_detail[
        oldsrv::config::kAvatarDetailItemCount];
    Inven_Item creature_inventory[
        oldsrv::config::kCreatureInventoryItemCount];
    int32_t creature_count;
    SIG_CREATURE_ITEM_DETAIL_INFO creature_detail[141];
    uint32_t clear_avatar[oldsrv::config::kPersistedClearAvatarCount];
    uint32_t avatar_coin;
    stItemLockInfo item_locks[100];
    SIG_SAVE_EXPAND_EQUIPSLOT expanded_equipment;
    uint32_t inventory_capacity;
    int32_t creature_period_count;
    SIG_POSTAL_CREATURE_TEMP_PERIOD creature_period[20];
    SIG_SAVE_PC_ROOM_RENT_ITEM pc_room_rent;
    SIG_SAVE_DIMENSION_RENT_ITEM dimension_rent;
    int32_t max_equip_level;
    // Appended current-generation field.  The legacy 0828 prefix above keeps
    // its field order; current array extents are intentionally derived from
    // the DNF12 210-slot avatar contract.
    uint32_t avatar_inventory_expansion_slot_count;
};

static_assert(sizeof(stItemLockInfo) == 8u,
              "stItemLockInfo IDA ABI size must stay 8");
static_assert(sizeof(SIG_POSTAL_CREATURE_TEMP_PERIOD) == 8u,
              "creature temp-period IDA ABI size must stay 8");
static_assert(sizeof(SIG_SAVE_DIMENSION_RENT_INFO) == 8u,
              "dimension rent row IDA ABI size must stay 8");
static_assert(sizeof(SIG_SAVE_DIMENSION_RENT_ITEM) == 88u,
              "dimension rent list IDA ABI size must stay 88");
static_assert(sizeof(InventoryItemDbFields) == 0x3Du,
              "typed inventory item view must stay 0x3D");
static_assert(sizeof(LoadInventoryCreatureDetail) == 56u,
              "creature detail IDA ABI size must stay 56");
static_assert(offsetof(SIG_LOAD_INVENTORY, tag_inventory) == 12u,
              "tag inventory offset must stay 12");
#define OLDSRV_ASSERT_NEXT_FIELD(type_name, first, second)                 \
    static_assert(offsetof(type_name, second) >=                           \
                      offsetof(type_name, first) +                        \
                          sizeof(((type_name*)0)->first) &&                \
                      offsetof(type_name, second) <                        \
                          offsetof(type_name, first) +                    \
                              sizeof(((type_name*)0)->first) +            \
                              alignof(decltype(((type_name*)0)->second)),  \
                  #second " must immediately follow " #first)
OLDSRV_ASSERT_NEXT_FIELD(SIG_LOAD_INVENTORY, tag_inventory, result);
OLDSRV_ASSERT_NEXT_FIELD(SIG_LOAD_INVENTORY, event_coin, avatar_equipment);
OLDSRV_ASSERT_NEXT_FIELD(SIG_LOAD_INVENTORY, avatar_equipment, inventory);
OLDSRV_ASSERT_NEXT_FIELD(SIG_LOAD_INVENTORY, inventory, avatar_inventory);
OLDSRV_ASSERT_NEXT_FIELD(SIG_LOAD_INVENTORY, avatar_inventory, equipment);
OLDSRV_ASSERT_NEXT_FIELD(SIG_LOAD_INVENTORY, equipment, cargo_capacity);
OLDSRV_ASSERT_NEXT_FIELD(SIG_LOAD_INVENTORY, cargo_capacity, cargo);
OLDSRV_ASSERT_NEXT_FIELD(SIG_LOAD_INVENTORY, cargo, avatar_count);
OLDSRV_ASSERT_NEXT_FIELD(SIG_LOAD_INVENTORY, avatar_count, avatar_detail);
OLDSRV_ASSERT_NEXT_FIELD(SIG_LOAD_INVENTORY, avatar_detail,
                         creature_inventory);
OLDSRV_ASSERT_NEXT_FIELD(SIG_LOAD_INVENTORY, creature_inventory,
                         creature_count);
OLDSRV_ASSERT_NEXT_FIELD(SIG_LOAD_INVENTORY, creature_count,
                         creature_detail);
OLDSRV_ASSERT_NEXT_FIELD(SIG_LOAD_INVENTORY, creature_detail, clear_avatar);
OLDSRV_ASSERT_NEXT_FIELD(SIG_LOAD_INVENTORY, clear_avatar, avatar_coin);
OLDSRV_ASSERT_NEXT_FIELD(SIG_LOAD_INVENTORY, avatar_coin, item_locks);
OLDSRV_ASSERT_NEXT_FIELD(SIG_LOAD_INVENTORY, item_locks,
                         expanded_equipment);
OLDSRV_ASSERT_NEXT_FIELD(SIG_LOAD_INVENTORY, expanded_equipment,
                         inventory_capacity);
OLDSRV_ASSERT_NEXT_FIELD(SIG_LOAD_INVENTORY, inventory_capacity,
                         creature_period_count);
OLDSRV_ASSERT_NEXT_FIELD(SIG_LOAD_INVENTORY, creature_period_count,
                         creature_period);
OLDSRV_ASSERT_NEXT_FIELD(SIG_LOAD_INVENTORY, creature_period, pc_room_rent);
OLDSRV_ASSERT_NEXT_FIELD(SIG_LOAD_INVENTORY, pc_room_rent, dimension_rent);
OLDSRV_ASSERT_NEXT_FIELD(SIG_LOAD_INVENTORY, dimension_rent, max_equip_level);
OLDSRV_ASSERT_NEXT_FIELD(SIG_LOAD_INVENTORY, max_equip_level,
                         avatar_inventory_expansion_slot_count);
#undef OLDSRV_ASSERT_NEXT_FIELD
static_assert(sizeof(SIG_LOAD_INVENTORY) ==
                  offsetof(SIG_LOAD_INVENTORY,
                           avatar_inventory_expansion_slot_count) +
                       sizeof(((SIG_LOAD_INVENTORY*)0)->
                                  avatar_inventory_expansion_slot_count),
              "current load-inventory ABI must end at expansion count");

#endif  // OLDSRV_DB_LOAD_INVENTORY_PAYLOAD_H_
