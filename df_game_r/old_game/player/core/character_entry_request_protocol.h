#ifndef OLDSRV_PLAYER_CHARACTER_ENTRY_REQUEST_PROTOCOL_H_
#define OLDSRV_PLAYER_CHARACTER_ENTRY_REQUEST_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;

namespace character_entry_protocol {

enum {
    kCharacterNameStorageBytes = 29,
    kDeleteConfirmationStorageBytes = 30,
    kMaximumSelectableCharacterSlots = 0x24,
    kSelectCharacterActiveQuestSlotCount = 30,
    kSelectCharacterQuestNotificationCount = 5,
    kSelectCharacterTutorialFlagMaximum = 78,
    kSelectCharacterFrameworkTailSize = 15,
};

enum CreateCharacterRequestVariant {
    CREATE_CHARACTER_REQUEST_EVENT_SELECTION = 0,
    CREATE_CHARACTER_REQUEST_EXTENDED_UI_STATE = 1,
    CREATE_CHARACTER_REQUEST_JUMPING20 = 2, // Explicit server/client extension, not legacy Level60.
};

struct SelectCharacterRequest {
    uint8_t character_slot;
};

struct CreateCharacterRequest {
    uint8_t character_job;
    uint32_t character_name_length;
    char character_name[kCharacterNameStorageBytes];
    uint8_t event_character_selection_ordinal;
    uint8_t return_select_character_flag;
    uint8_t event_selection_writer_hardcore_character_selected;
    uint8_t name_dialog_writer_hardcore_character_selected;
    uint8_t name_dialog_writer_level_60_event_character_selected;
    CreateCharacterRequestVariant variant;
};

struct DeleteCharacterRequest {
    uint8_t character_slot;
    uint32_t delete_confirmation_length;
    char delete_confirmation[kDeleteConfirmationStorageBytes];
};

struct RecoverStaminaRequest {
    uint16_t confirmation_flag;
};

struct SelectCharacterPremiumState {
    uint8_t premium_type;
    uint32_t remaining_seconds_low;
    uint32_t remaining_seconds_high;
};

struct SelectCharacterActiveQuestState {
    uint16_t quest_id;
    uint32_t trigger_value;
};

struct SelectCharacterSuccessBody {
    uint32_t account_registration_time;
    uint32_t character_creation_time;
    uint16_t character_unique_id;
    uint16_t total_fatigue;
    uint16_t maximum_fatigue;
    uint16_t used_fatigue;
    const SelectCharacterPremiumState* premium_states;
    uint8_t premium_count;
    uint32_t cera_balance;
    SelectCharacterActiveQuestState
        active_quests[kSelectCharacterActiveQuestSlotCount];
    uint32_t
        quest_notification_ids[kSelectCharacterQuestNotificationCount];
    uint8_t selected_village;
    // CLIENT_IDA_EVIDENCE: Client_ReadSelectCharacterTutorialProgress
    // @0x01DF7340 consumes this byte, then a counted u8 list, immediately
    // after selected_village.  The old Taiwan writer skipped the complete
    // block, so the client interpreted fatigue bytes as an empty tutorial
    // list and restarted dungeon 10000 after every character selection.
    uint8_t tutorial_state;
    const uint8_t* completed_tutorial_flags;
    uint8_t completed_tutorial_flag_count;
    uint16_t fatigue_battery_charging;
    uint16_t fatigue_grown_up_buff;
    uint8_t trade_punish_over_thirty_days;
    uint16_t fatigue_extension_value;
};

bool ReadSelectCharacterRequest(PacketBuf& packet,
                                SelectCharacterRequest* request);
bool ReadCreateCharacterRequest(PacketBuf& packet,
                                CreateCharacterRequest* request);
bool ReadDeleteCharacterRequest(PacketBuf& packet,
                                DeleteCharacterRequest* request);
bool ReadRecoverStaminaRequest(PacketBuf& packet,
                               RecoverStaminaRequest* request);
bool WriteSelectCharacterSuccessBody(
    PacketBuf& packet,
    const SelectCharacterSuccessBody& body);

bool IsCharacterListCommandState(int state);
bool IsRecoverStaminaCommandState(int state);
bool IsSelectableCharacterSlot(uint8_t character_slot);
bool IsCreateCharacterJob(uint8_t character_job,
                          uint8_t common_job_sentinel);
bool RequestsHardcoreCharacter(const CreateCharacterRequest& request);
bool RequestsEventCharacter(const CreateCharacterRequest& request);
bool RequestsJumping20Character(const CreateCharacterRequest& request);
bool IsStandardCreateCharacterRequest(const CreateCharacterRequest& request);

}  // namespace character_entry_protocol

#endif  // OLDSRV_PLAYER_CHARACTER_ENTRY_REQUEST_PROTOCOL_H_
