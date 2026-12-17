#ifndef OLDSRV_OLD_GAME_PROGRESSION_CAREER_EXPERT_JOB_STORE_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PROGRESSION_CAREER_EXPERT_JOB_STORE_PROTOCOL_H_

#include <stdint.h>

#include <string>
#include <vector>

class InterfacePacketBuf;
class PacketBuf;

namespace expert_job {

enum {
    kMaximumExpertJobStoreTitleBytes = 255,
};

struct CreateExpertJobStoreRequest {
    uint8_t store_type;
    std::string title_cp936;
    int32_t cost;
    uint16_t position_x;
    uint16_t position_y;
    uint16_t direction;
};

struct EnterExpertJobStoreRequest {
    uint16_t store_unique_id;
};

struct UseEnchantStoreRequest {
    uint16_t store_unique_id;
    int32_t recipe_item_id;
    uint8_t operation_mode;
    uint8_t target_item_space;
    uint16_t target_slot;
    uint8_t card_item_space;
    uint16_t card_slot;
};

struct EnterExpertJobStoreResultBody {
    uint8_t mode;
    uint16_t store_unique_id;
    uint8_t state;
    int32_t value;
    int32_t timestamp;
};

struct UseEnchantStoreResultBody {
    uint8_t state;
    int32_t value;
    uint8_t result;
    int32_t detail;
};

struct UseEnchantStoreNotification {
    int32_t value0;
    int32_t value1;
};

struct CreateExpertJobStoreNotification {
    uint8_t store_type;
    uint16_t store_unique_id;
    std::string title_cp936;
    uint8_t flag_a;
    uint8_t flag_b;
    uint16_t value_a;
    uint16_t value_b;
    int32_t value_c;
    uint8_t state;
    std::vector<uint8_t> type3_entries;
};

struct UpdateExpertJobStoreNotification {
    uint8_t store_type;
    uint16_t store_unique_id;
    std::string title_cp936;
    std::vector<uint8_t> type3_entries;
};

// The readers consume the complete packet-specific request body.  Failure
// restores the input cursor and leaves the destination object unchanged.
bool ReadCreateExpertJobStoreRequest(
    PacketBuf& packet,
    CreateExpertJobStoreRequest* request);
bool ReadEnterExpertJobStoreRequest(
    PacketBuf& packet,
    EnterExpertJobStoreRequest* request);
bool ReadUseEnchantStoreRequest(
    PacketBuf& packet,
    UseEnchantStoreRequest* request);

// CMD612 is semantically empty.  Physical cipher padding is outside its C2S
// header length and is deliberately ignored.
bool IsExactEmptyRepairExpertJobStoreRequest(PacketBuf& packet);

// These append only the packet-specific success body.  The common CMD
// response success/error envelope remains owned by the dispatcher framework.
bool AppendCreateExpertJobStoreResultBody(InterfacePacketBuf& packet);
bool AppendEnterExpertJobStoreResultBody(
    InterfacePacketBuf& packet,
    const EnterExpertJobStoreResultBody& result);
bool AppendUseEnchantStoreResultBody(
    InterfacePacketBuf& packet,
    const UseEnchantStoreResultBody& result);
bool AppendRepairExpertJobStoreResultBody(InterfacePacketBuf& packet);

// Build the complete common command failure envelope for one of the four
// target-registered Expert Job Store commands.  This is the only response
// permitted while the cross-store lifecycle/transaction owner is absent.
bool BuildExpertJobStoreCommandFailure(InterfacePacketBuf& packet,
                                       int command_id,
                                       uint8_t error_code);

// These builders own the complete S2C notification frame and use the formal
// target-client notification enumerators.
bool BuildUseEnchantStoreNotification(
    InterfacePacketBuf& packet,
    const UseEnchantStoreNotification& notification);
bool BuildCreateExpertJobStoreNotification(
    InterfacePacketBuf& packet,
    const CreateExpertJobStoreNotification& notification);
bool BuildCloseExpertJobStoreNotification(
    InterfacePacketBuf& packet,
    uint16_t store_unique_id);
bool BuildUpdateExpertJobStoreNotification(
    InterfacePacketBuf& packet,
    const UpdateExpertJobStoreNotification& notification);

}  // namespace expert_job

#endif  // OLDSRV_OLD_GAME_PROGRESSION_CAREER_EXPERT_JOB_STORE_PROTOCOL_H_
