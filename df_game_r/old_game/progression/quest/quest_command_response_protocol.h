#ifndef OLDSRV_OLD_GAME_PROGRESSION_QUEST_QUEST_COMMAND_RESPONSE_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PROGRESSION_QUEST_QUEST_COMMAND_RESPONSE_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketBuf;

namespace quest_command_response {

struct AcceptedQuestItem {
    uint16_t inventory_slot;
    uint32_t item_id;
    uint32_t add_info;
};

// CMD31 success body:
//   u8 success(1), u16 quest_id, u32 initial_trigger, u8 inserted_count,
//   repeat inserted_count { u16 slot, u32 item_id, u32 add_info }.
bool BuildAcceptQuestSuccess(PacketBuf& destination,
                             uint16_t quest_id,
                             uint32_t initial_trigger,
                             const AcceptedQuestItem* inserted_items,
                             size_t inserted_count);

// CMD32 success body: u8 success(1), u16 quest_id.
bool BuildGiveUpQuestSuccess(PacketBuf& destination, uint16_t quest_id);

// CMD33 success body:
//   u8 success(1), u16 quest_id, u32 trigger_result.
bool BuildSetQuestTriggerSuccess(PacketBuf& destination,
                                 uint16_t quest_id,
                                 uint32_t trigger_result);

// CMD31-CMD34 failures all end after u8 success(0), u8 error_code.
bool BuildQuestCommandFailure(PacketBuf& destination,
                              int command,
                              uint8_t error_code);

// Owns the scratch packet for CMD34's variable reward body.  Begin writes the
// authoritative header/status/quest prefix.  BeginRewardBody writes and
// records the reward discriminator; Commit then validates the complete
// discriminator-specific tail before atomically replacing destination.
class QuestFinishResponseWriter {
public:
    explicit QuestFinishResponseWriter(PacketBuf& destination);
    ~QuestFinishResponseWriter();

    bool Begin(uint16_t quest_id);
    bool BeginRewardBody(uint8_t reward_type);
    PacketBuf* packet();
    bool Commit();

private:
    QuestFinishResponseWriter(const QuestFinishResponseWriter&);
    QuestFinishResponseWriter& operator=(const QuestFinishResponseWriter&);

    PacketBuf& destination_;
    PacketBuf* candidate_;
    bool ready_;
    bool reward_body_started_;
    bool committed_;
    uint8_t reward_type_;
    int reward_body_index_;
};

}  // namespace quest_command_response

#endif  // OLDSRV_OLD_GAME_PROGRESSION_QUEST_QUEST_COMMAND_RESPONSE_PROTOCOL_H_
