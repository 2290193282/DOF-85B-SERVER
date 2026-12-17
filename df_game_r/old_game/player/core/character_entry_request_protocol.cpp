#include "old_game/player/core/character_entry_request_protocol.h"

#include <cstring>

#include "infra/network/packet/packet_buf.h"

namespace character_entry_protocol {
namespace {

class PacketCursorRollback {
public:
    explicit PacketCursorRollback(PacketBuf& packet)
        : packet_(packet), begin_(packet.get_index()), committed_(false) {}

    ~PacketCursorRollback() {
        if (!committed_) {
            packet_.set_index(begin_);
        }
    }

    void commit() { committed_ = true; }

private:
    PacketBuf& packet_;
    int begin_;
    bool committed_;
};

bool IsCreateCharacterNameLength(unsigned int length) {
    return length > 3u && length <= 18u;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: target writer VA 0x01E0DA80 writes exactly one u8
// selected-character slot before finalizing CMD4.  The live frame is 29 bytes:
// the 13-byte CS_Header, this one business byte, and a 15-byte cipher/framework
// tail. CUser::Parsing decrypts the business byte in place but deliberately
// preserves the wire extent passed to PacketBuf, so this reader must validate
// and leave the common tail rather than require index == wire length.
bool ReadSelectCharacterRequest(PacketBuf& packet,
                                SelectCharacterRequest* request) {
    if (!request) {
        return false;
    }

    PacketCursorRollback cursor(packet);
    unsigned char character_slot = 0;
    if (packet.get_byte(character_slot) != 1 ||
        packet.is_len_end(kSelectCharacterFrameworkTailSize) ||
        !packet.is_len_end(kSelectCharacterFrameworkTailSize + 1)) {
        return false;
    }

    SelectCharacterRequest decoded;
    decoded.character_slot = character_slot;
    cursor.commit();
    *request = decoded;
    return true;
}

// CLIENT_IDA_EVIDENCE: target CMD5 has two registered-client writer shapes.
// VA 0x01E07160 writes the length-prefixed code-page name followed by three
// bytes: event-character selection ordinal, return-select pending flag and the
// Hardcore checkbox state.  The CMD5 branch at VA 0x01B52F1F writes the same
// prefix followed by four bytes: fixed ordinal zero, return-select flag,
// Hardcore checkbox state and the CN 2015 Level-60 event-character flag.
// NameEntryDialog_LoadModePayload (0x01B54AF0) receives those last two bytes
// from CharacterCreateScreen_OpenCreateCharacterNameDialog (0x01E0B230).
// Unknown tails and unreachable flag combinations are rejected atomically.
bool ReadCreateCharacterRequest(PacketBuf& packet,
                                CreateCharacterRequest* request) {
    if (!request) {
        return false;
    }

    PacketCursorRollback cursor(packet);
    CreateCharacterRequest decoded;
    std::memset(&decoded, 0, sizeof(decoded));

    unsigned int character_name_length = 0;
    if (packet.get_byte(decoded.character_job) != 1 ||
        packet.get_int(character_name_length) != 1 ||
        !IsCreateCharacterNameLength(character_name_length) ||
        packet.get_str(decoded.character_name,
                       sizeof(decoded.character_name),
                       static_cast<int>(character_name_length)) != 1) {
        return false;
    }
    decoded.character_name_length =
        static_cast<uint32_t>(character_name_length);

    // CMD5 has two writer-owned variants.  The four bytes after the name are
    // the complete CN UI-state tail (variant A: ordinal/return/hardcore;
    // variant B: ordinal/return/hardcore/level-60-event).  The remaining
    // bytes, when present, are only cipher block-alignment zeros; the primary
    // integrity material is checked by the packet framework, not a fifth CMD5
    // business field.  Requiring another four bytes here rejects the native
    // 16-byte frame (and surfaces to the client as a network interruption).
    const int variant_start = packet.get_index();
    bool parsed_variant = false;
    {
        CreateCharacterRequest candidate = decoded;
        candidate.variant = CREATE_CHARACTER_REQUEST_EVENT_SELECTION;
        if (packet.get_byte(candidate.event_character_selection_ordinal) == 1 &&
            packet.get_byte(candidate.return_select_character_flag) == 1 &&
            packet.get_byte(
                candidate.event_selection_writer_hardcore_character_selected) ==
                1 &&
            candidate.event_character_selection_ordinal <= 4u &&
            candidate.return_select_character_flag <= 1u &&
            candidate.event_selection_writer_hardcore_character_selected <= 1u &&
            packet.is_business_read_complete(0)) {
            decoded = candidate;
            parsed_variant = true;
        }
    }
    if (!parsed_variant) {
        packet.set_index(variant_start);
        CreateCharacterRequest candidate = decoded;
        candidate.variant = CREATE_CHARACTER_REQUEST_EXTENDED_UI_STATE;
        if (packet.get_byte(candidate.event_character_selection_ordinal) == 1 &&
            packet.get_byte(candidate.return_select_character_flag) == 1 &&
            packet.get_byte(
                candidate.name_dialog_writer_hardcore_character_selected) == 1 &&
            packet.get_byte(
                candidate.name_dialog_writer_level_60_event_character_selected) ==
                1 &&
            candidate.event_character_selection_ordinal == 0u &&
            candidate.return_select_character_flag <= 1u &&
            candidate.name_dialog_writer_hardcore_character_selected <= 1u &&
            candidate.name_dialog_writer_level_60_event_character_selected <= 1u &&
            (candidate.name_dialog_writer_hardcore_character_selected == 0u ||
             candidate.name_dialog_writer_level_60_event_character_selected ==
                 0u) &&
            packet.is_business_read_complete(0)) {
            decoded = candidate;
            parsed_variant = true;
        }
    }
    if (!parsed_variant) {
        packet.set_index(variant_start);
        CreateCharacterRequest candidate = decoded;
        candidate.variant = CREATE_CHARACTER_REQUEST_JUMPING20;
        if (packet.get_byte(candidate.event_character_selection_ordinal) == 1 &&
            packet.get_byte(candidate.return_select_character_flag) == 1 &&
            packet.get_byte(candidate.name_dialog_writer_hardcore_character_selected) == 1 &&
            packet.get_byte(candidate.name_dialog_writer_level_60_event_character_selected) == 1 &&
            candidate.event_character_selection_ordinal == 0u &&
            candidate.return_select_character_flag <= 1u &&
            candidate.name_dialog_writer_hardcore_character_selected == 0u &&
            candidate.name_dialog_writer_level_60_event_character_selected == 2u &&
            packet.is_business_read_complete(0)) {
            decoded = candidate;
            parsed_variant = true;
        }
    }
    if (!parsed_variant) {
        return false;
    }
    cursor.commit();
    *request = decoded;
    return true;
}

// CLIENT_IDA_EVIDENCE: target writer VA 0x01B551A0 has two equivalent CMD6
// branches.  Both write u8 character slot plus one length-prefixed code-page
// delete-confirmation string and then finalize.
bool ReadDeleteCharacterRequest(PacketBuf& packet,
                                DeleteCharacterRequest* request) {
    if (!request) {
        return false;
    }

    PacketCursorRollback cursor(packet);
    DeleteCharacterRequest decoded;
    std::memset(&decoded, 0, sizeof(decoded));
    unsigned int confirmation_length = 0;
    if (packet.get_byte(decoded.character_slot) != 1 ||
        packet.get_int(confirmation_length) != 1 ||
        confirmation_length >= sizeof(decoded.delete_confirmation) ||
        packet.get_str(decoded.delete_confirmation,
                       sizeof(decoded.delete_confirmation),
                       static_cast<int>(confirmation_length)) != 1 ||
        !packet.is_business_read_complete()) {
        return false;
    }

    decoded.delete_confirmation_length =
        static_cast<uint32_t>(confirmation_length);
    cursor.commit();
    *request = decoded;
    return true;
}

// CLIENT_IDA_EVIDENCE: target writer VA 0x01B76C10 normalizes the UI state at
// +0x188 to 0/1 and writes it as one u16 at 0x01B76E4B.  The state is set only
// after the recovery confirmation UI is shown (VA 0x01B76AF2), and is cleared
// on cancellation/send paths (VA 0x01B76CF4/0x01B76DA6).  No distinct payment
// branch was observed, so this is a transport confirmation flag, not a new
// recovery-price selector.
bool ReadRecoverStaminaRequest(PacketBuf& packet,
                               RecoverStaminaRequest* request) {
    if (!request) {
        return false;
    }

    PacketCursorRollback cursor(packet);
    unsigned short confirmation_flag = 0;
    if (packet.get_short(confirmation_flag) != 1 ||
        confirmation_flag > 1u ||
        !packet.is_business_read_complete()) {
        return false;
    }

    RecoverStaminaRequest decoded;
    decoded.confirmation_flag = static_cast<uint16_t>(confirmation_flag);
    cursor.commit();
    *request = decoded;
    return true;
}

// CLIENT_IDA_EVIDENCE: registered CMD4 handler
// Client_HandleSelectCharacterResponse [0x00B03280,0x00B03FC1) consumes the
// success body in exactly this order.  In particular, 0x00B033D1 consumes
// eight bytes per premium and 0x00B03706 iterates exactly 30 quest pairs.
// QuestManager_ReadFiveTrackedQuestNotifications @0x0088A280 then consumes
// five u32 tracked/notified quest ids before 0x00B0377C reads the village.
// Client_ReadSelectCharacterTutorialProgress @0x01DF7340 is then called
// inline by the CMD4 handler and itself consumes u8 state, u8 count and the
// counted u8 flag indices before the handler resumes at the fatigue fields.
bool WriteSelectCharacterSuccessBody(
    PacketBuf& packet,
    const SelectCharacterSuccessBody& body) {
    if (body.premium_count != 0u && !body.premium_states) {
        return false;
    }
    if (body.completed_tutorial_flag_count != 0u &&
        !body.completed_tutorial_flags) {
        return false;
    }

    if (packet.put_byte(1) != 1 ||
        packet.put_int(static_cast<int>(
            body.account_registration_time)) != 1 ||
        packet.put_int(static_cast<int>(body.character_creation_time)) != 1 ||
        packet.put_short(static_cast<int>(body.character_unique_id)) != 1 ||
        packet.put_short(static_cast<int>(body.total_fatigue)) != 1 ||
        packet.put_short(static_cast<int>(body.maximum_fatigue)) != 1 ||
        packet.put_short(static_cast<int>(body.used_fatigue)) != 1 ||
        packet.put_byte(static_cast<int>(body.premium_count)) != 1) {
        return false;
    }

    for (uint8_t index = 0; index < body.premium_count; ++index) {
        const SelectCharacterPremiumState& premium =
            body.premium_states[index];
        if (packet.put_byte(static_cast<int>(premium.premium_type)) != 1 ||
            packet.put_int(static_cast<int>(
                premium.remaining_seconds_low)) != 1 ||
            packet.put_int(static_cast<int>(
                premium.remaining_seconds_high)) != 1) {
            return false;
        }
    }

    if (packet.put_int(static_cast<int>(body.cera_balance)) != 1) {
        return false;
    }
    for (int index = 0; index < kSelectCharacterActiveQuestSlotCount;
         ++index) {
        const SelectCharacterActiveQuestState& quest =
            body.active_quests[index];
        if (packet.put_short(static_cast<int>(quest.quest_id)) != 1 ||
            packet.put_int(static_cast<int>(quest.trigger_value)) != 1) {
            return false;
        }
    }
    for (int index = 0; index < kSelectCharacterQuestNotificationCount;
         ++index) {
        if (packet.put_int(static_cast<int>(
                body.quest_notification_ids[index])) != 1) {
            return false;
        }
    }

    if (packet.put_byte(static_cast<int>(body.selected_village)) != 1 ||
        packet.put_byte(static_cast<int>(body.tutorial_state)) != 1 ||
        packet.put_byte(static_cast<int>(
            body.completed_tutorial_flag_count)) != 1) {
        return false;
    }
    for (uint8_t index = 0;
         index < body.completed_tutorial_flag_count;
         ++index) {
        if (body.completed_tutorial_flags[index] >
                kSelectCharacterTutorialFlagMaximum ||
            packet.put_byte(static_cast<int>(
                body.completed_tutorial_flags[index])) != 1) {
            return false;
        }
    }

    return packet.put_short(
               static_cast<int>(body.fatigue_battery_charging)) == 1 &&
           packet.put_short(
               static_cast<int>(body.fatigue_grown_up_buff)) == 1 &&
           packet.put_byte(
               static_cast<int>(body.trade_punish_over_thirty_days)) == 1 &&
           packet.put_short(
               static_cast<int>(body.fatigue_extension_value)) == 1;
}

bool IsCharacterListCommandState(int state) {
    return state == 2;
}

bool IsRecoverStaminaCommandState(int state) {
    return state == 3;
}

bool IsSelectableCharacterSlot(uint8_t character_slot) {
    return character_slot < kMaximumSelectableCharacterSlots;
}

bool IsCreateCharacterJob(uint8_t character_job,
                          uint8_t common_job_sentinel) {
    return character_job < common_job_sentinel;
}

bool RequestsHardcoreCharacter(const CreateCharacterRequest& request) {
    return request.variant == CREATE_CHARACTER_REQUEST_EVENT_SELECTION
               ? request.event_selection_writer_hardcore_character_selected !=
                     0u
               : request.name_dialog_writer_hardcore_character_selected != 0u;
}

bool RequestsEventCharacter(const CreateCharacterRequest& request) {
    return RequestsJumping20Character(request) ||
           (request.variant == CREATE_CHARACTER_REQUEST_EVENT_SELECTION &&
            request.event_character_selection_ordinal != 0u) ||
           (request.variant == CREATE_CHARACTER_REQUEST_EXTENDED_UI_STATE &&
            request.name_dialog_writer_level_60_event_character_selected !=
                0u);
}

bool RequestsJumping20Character(const CreateCharacterRequest& request) {
    return request.variant == CREATE_CHARACTER_REQUEST_JUMPING20 &&
           request.event_character_selection_ordinal == 0u &&
           request.name_dialog_writer_hardcore_character_selected == 0u &&
           request.name_dialog_writer_level_60_event_character_selected == 2u;
}

bool IsStandardCreateCharacterRequest(const CreateCharacterRequest& request) {
    return !RequestsHardcoreCharacter(request) &&
           !RequestsEventCharacter(request);
}

}  // namespace character_entry_protocol
