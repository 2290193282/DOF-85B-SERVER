#ifndef OLDSRV_PLAYER_CHARACTER_IDENTITY_QUERY_PROTOCOL_H_
#define OLDSRV_PLAYER_CHARACTER_IDENTITY_QUERY_PROTOCOL_H_

#include <stdint.h>

namespace character_identity_query_protocol {

enum {
    kCommandPacketClass = 1,
    kChangeCharacterNameCommand = 135,
    kQueryCharacterInfoCommand = 136,
    kQueryCharacterInfoMailboxCommand = 324,
    kFindCharacterNameByNumberCommand = 330,
    kCheckDoubleCharacterNameCommand = 691,
    kCharacterNameStorageBytes = 30,
};

struct RenameCharacterRequest {
    uint8_t character_slot;
    int32_t source_name_length;
    char source_name[kCharacterNameStorageBytes];
    int32_t destination_name_length;
    char destination_name[kCharacterNameStorageBytes];
    uint8_t request_flag;
};

struct CharacterNameQueryRequest {
    int32_t name_length;
    char name[kCharacterNameStorageBytes];
};

struct CharacterNumberQueryRequest {
    int32_t character_number;
};

// DispatchThread owns these pending-query helpers. DBTask returns through the
// existing Inter 697 envelope; account id and token prevent a stale result
// from being delivered to a reused CUser slot or a newer name request.
uint32_t BeginCharacterNameAvailabilityQuery(int user_index,
                                             uint32_t account_id);
bool ConsumeCharacterNameAvailabilityQuery(int user_index,
                                            uint32_t account_id,
                                            uint32_t request_token);
void CancelCharacterNameAvailabilityQuery(int user_index,
                                          uint32_t account_id,
                                          uint32_t request_token);

template <typename PacketReader>
bool ReadRenameCharacterRequest(PacketReader& packet,
                                RenameCharacterRequest* request) {
    if (!request) {
        return false;
    }

    RenameCharacterRequest decoded = {};
    int source_length = 0;
    int destination_length = 0;
    if (packet.get_byte(decoded.character_slot) != 1 ||
        packet.get_int(source_length) != 1 || source_length < 0 ||
        source_length >= kCharacterNameStorageBytes ||
        packet.get_str(decoded.source_name,
                       kCharacterNameStorageBytes,
                       source_length) != 1 ||
        packet.get_int(destination_length) != 1 || destination_length < 0 ||
        destination_length >= kCharacterNameStorageBytes ||
        packet.get_str(decoded.destination_name,
                       kCharacterNameStorageBytes,
                       destination_length) != 1 ||
        packet.get_byte(decoded.request_flag) != 1 ||
        !packet.is_business_read_complete()) {
        return false;
    }

    decoded.source_name_length = static_cast<int32_t>(source_length);
    decoded.destination_name_length =
        static_cast<int32_t>(destination_length);
    *request = decoded;
    return true;
}

template <typename PacketReader>
bool ReadCharacterNameQueryRequest(PacketReader& packet,
                                   CharacterNameQueryRequest* request,
                                   bool require_nonempty) {
    if (!request) {
        return false;
    }

    CharacterNameQueryRequest decoded = {};
    int name_length = 0;
    if (packet.get_int(name_length) != 1 || name_length < 0 ||
        name_length >= kCharacterNameStorageBytes ||
        (require_nonempty && name_length == 0) ||
        packet.get_str(decoded.name,
                       kCharacterNameStorageBytes,
                       name_length) != 1 ||
        !packet.is_business_read_complete()) {
        return false;
    }

    decoded.name_length = static_cast<int32_t>(name_length);
    *request = decoded;
    return true;
}

template <typename PacketReader>
bool ReadCharacterNumberQueryRequest(PacketReader& packet,
                                     CharacterNumberQueryRequest* request) {
    if (!request) {
        return false;
    }

    CharacterNumberQueryRequest decoded = {};
    int character_number = 0;
    if (packet.get_int(character_number) != 1 ||
        !packet.is_business_read_complete()) {
        return false;
    }
    decoded.character_number = static_cast<int32_t>(character_number);
    *request = decoded;
    return true;
}

template <typename PacketWriter>
bool WriteFindCharacterNameSuccess(PacketWriter& packet,
                                   int32_t character_number,
                                   const char* character_name,
                                   int character_name_length) {
    if (!character_name || character_name_length <= 0 ||
        character_name_length > kCharacterNameStorageBytes) {
        return false;
    }
    return packet.put_header(kCommandPacketClass,
                             kFindCharacterNameByNumberCommand) == 1 &&
           packet.put_byte(1) == 1 &&
           packet.put_int(static_cast<int>(character_number)) == 1 &&
           packet.put_int(character_name_length) == 1 &&
           packet.put_str(character_name, character_name_length) == 1 &&
           packet.finalize(true) != 0;
}

template <typename PacketWriter>
bool WriteFindCharacterNameFailure(PacketWriter& packet,
                                   uint8_t error,
                                   int32_t character_number) {
    // The clean client reads the character number before testing the common
    // success flag, so the failure form must retain this four-byte tail.
    return packet.put_header(kCommandPacketClass,
                             kFindCharacterNameByNumberCommand) == 1 &&
           packet.put_byte(0) == 1 &&
           packet.put_byte(static_cast<int>(error)) == 1 &&
           packet.put_int(static_cast<int>(character_number)) == 1 &&
           packet.finalize(true) != 0;
}

template <typename PacketWriter>
bool WriteCharacterNameAvailabilitySuccess(PacketWriter& packet) {
    return packet.put_header(kCommandPacketClass,
                             kCheckDoubleCharacterNameCommand) == 1 &&
           packet.put_byte(1) == 1 && packet.finalize(true) != 0;
}

template <typename PacketWriter>
bool WriteCharacterNameAvailabilityFailure(PacketWriter& packet,
                                           uint8_t error) {
    return packet.put_header(kCommandPacketClass,
                             kCheckDoubleCharacterNameCommand) == 1 &&
           packet.put_byte(0) == 1 &&
           packet.put_byte(static_cast<int>(error)) == 1 &&
           packet.finalize(true) != 0;
}

}  // namespace character_identity_query_protocol

#endif  // OLDSRV_PLAYER_CHARACTER_IDENTITY_QUERY_PROTOCOL_H_
