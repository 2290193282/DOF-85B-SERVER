#ifndef OLDSRV_OLD_GAME_ECONOMY_EQUIPMENT_ITEM_UPGRADE_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ECONOMY_EQUIPMENT_ITEM_UPGRADE_PROTOCOL_H_

#include <stdint.h>

#include <string>
#include <vector>

class InterfacePacketBuf;
class PacketBuf;

namespace equipment {

struct PurifyItemRequest {
    uint16_t target_item_index;
    uint32_t target_item_template_id;
    uint16_t material_item_index;
    uint32_t material_item_template_id;
};

struct PurifyItemResultBody {
    uint16_t material_item_index;
    uint32_t material_remaining_stack_count;
    uint16_t target_item_index;
    uint8_t amplify_ability_type;
    uint16_t amplify_ability_value;
};

struct InvestItemAmplifyOptionRequest {
    uint8_t invest_type;
    uint16_t target_item_index;
    uint32_t target_item_template_id;
    uint16_t material_item_index;
    uint32_t material_item_template_id;
    uint8_t selected_ability_type;
    std::string target_item_display_name_cp936;
};

struct UpgradeItemSeparateRequest {
    uint8_t target_item_space;
    uint16_t target_item_index;
    uint32_t target_item_template_id;
    uint16_t material_item_index;
    std::string target_item_display_name_cp936;
    uint8_t request_mode;
};

struct UpgradeItemDestructionReward {
    uint16_t item_index;
    uint32_t item_template_id;
    uint32_t item_count;
};

struct UpgradeItemResultBody {
    uint8_t upgrade_method;
    uint16_t material_item_index;
    uint32_t material_remaining_stack_count;
    uint16_t consumed_protection_ticket_item_index_or_sentinel;
    uint8_t upgrade_source_kind;
    uint8_t old_upgrade_level;
    uint8_t result_code;
    uint8_t new_upgrade_level;
    uint8_t target_item_space;
    uint16_t target_item_index;
    uint16_t protection_ticket_type_hint_item_index_or_sentinel;
    std::vector<UpgradeItemDestructionReward> destruction_rewards;
};

struct InvestItemAmplifyOptionResultBody {
    uint8_t invest_type;
    uint16_t material_item_index;
    uint32_t material_remaining_stack_count;
    uint16_t target_item_index;
    uint8_t amplify_ability_type;
    uint16_t amplify_ability_value;
    uint8_t new_upgrade_level;
};

struct UpgradeItemSeparateResultBody {
    uint16_t material_item_index;
    uint32_t material_remaining_stack_count;
    uint8_t old_separate_upgrade_level;
    uint8_t result_code;
    uint8_t new_separate_upgrade_level;
    uint8_t target_item_space;
    uint16_t target_item_index;
};

// CLIENT_IDA_EVIDENCE: CommandResponsePacket_ParseEnvelopeAndDispatch at
// 0x00FC77C5 reads the success byte at 0x00FC7B16 and exactly one failure
// error byte at 0x00FC7B4C.  Native one-byte errors are preserved; legacy
// extended errors fail closed to the inventory-changed code.
uint8_t EncodeCommandErrorByte(int error_code);

// These readers consume one packet-specific request body and require the
// normal PacketBuf terminator to be the only remaining byte.  A failed read
// restores the packet cursor and leaves the output object unchanged.
bool ReadPurifyItemRequest(PacketBuf& packet, PurifyItemRequest* request);
bool ReadInvestItemAmplifyOptionRequest(
    PacketBuf& packet,
    InvestItemAmplifyOptionRequest* request);
bool ReadUpgradeItemSeparateRequest(
    PacketBuf& packet,
    UpgradeItemSeparateRequest* request);

// These functions append only the packet-specific success body.  The common
// CMD response envelope remains owned by the dispatcher framework.
bool AppendPurifyItemResultBody(
    InterfacePacketBuf& packet,
    const PurifyItemResultBody& result);
bool AppendUpgradeItemResultBody(
    InterfacePacketBuf& packet,
    const UpgradeItemResultBody& result);
bool AppendInvestItemAmplifyOptionResultBody(
    InterfacePacketBuf& packet,
    const InvestItemAmplifyOptionResultBody& result);
bool AppendUpgradeItemSeparateResultBody(
    InterfacePacketBuf& packet,
    const UpgradeItemSeparateResultBody& result);

// NOTI527 has no common CMD response envelope: its complete body is one u8.
bool BuildFreeUpgradeAvailableCountNotification(
    InterfacePacketBuf& packet,
    uint8_t available_count);

}  // namespace equipment

#endif  // OLDSRV_OLD_GAME_ECONOMY_EQUIPMENT_ITEM_UPGRADE_PROTOCOL_H_
