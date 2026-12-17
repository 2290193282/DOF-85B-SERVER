#include "old_data/db/taiwan/inter_slots_331_353.h"
#include "infra/network/packet/PacketEnum.h"

#include "infra/log/format/trace.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/session/pc_room_command_protocol.h"
#include "infra/network/packet/packet_guard.h"

namespace {

size_t BoundedCharacterNameLength(const char* name, size_t capacity) {
    size_t length = 0;
    while (length < capacity && name[length] != '\0') {
        ++length;
    }
    return length;
}

}  // namespace


// IDA_EA: 0x84D9CBE
// IDA_NAME: _ZN30Inter_ResposncePCRoomPlyerList12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_ResposncePCRoomPlyerList::dispatch_sig(CUser *,char *,int)
int Inter_ResposncePCRoomPlyerList::dispatch_sig(CUser* user,
                                                 char* payload,
                                                 int payload_size) {
    if (user && payload && user->get_state() &&
        payload_size >=
            static_cast<int>(offsetof(SIG_PCROOM_PLAYER_LIST_RESPONSE,
                                      entries))) {
        PacketGuard packet;
        if (user->GetPCRoomNo()) {
            const SIG_PCROOM_PLAYER_LIST_RESPONSE* const reply =
                reinterpret_cast<const SIG_PCROOM_PLAYER_LIST_RESPONSE*>(
                    payload);
            const int character_id = user->get_charac_no(-1);
            if (character_id != static_cast<int>(reply->prefix.character_id)) {
                LogManager::logFormat(
                    1, "InterDispatcher.cpp",
                    "virtual int Inter_ResposncePCRoomPlyerList::dispatch_sig(CUser*, char*, int)",
                    0x4192,
                    "Inter_ResposncePCRoomPlyerList::dispatch_sig() : pUser->get_charac_no(%d) != recv->m_uCharID(%d)",
                    user->get_charac_no(-1),
                    static_cast<int>(reply->prefix.character_id));
                return 0;
            }
            const size_t entry_count = static_cast<size_t>(reply->count);
            const size_t required_size =
                offsetof(SIG_PCROOM_PLAYER_LIST_RESPONSE, entries) +
                entry_count * sizeof(SIG_PCROOM_PLAYER_LIST_ENTRY);
            if (entry_count <=
                    pc_room_command_protocol::kMaximumPlayerListEntries &&
                static_cast<size_t>(payload_size) >= required_size) {
                pc_room_command_protocol::PlayerListWireEntry
                    wire_entries[pc_room_command_protocol::
                                     kMaximumPlayerListEntries];
                bool names_are_valid = true;
                for (size_t index = 0; index < entry_count; ++index) {
                    const SIG_PCROOM_PLAYER_LIST_ENTRY& source =
                        reply->entries[index];
                    const size_t name_length = BoundedCharacterNameLength(
                        source.character_name,
                        sizeof(source.character_name));
                    if (name_length > pc_room_command_protocol::
                                          kMaximumEncodedCharacterNameLength) {
                        names_are_valid = false;
                        break;
                    }
                    pc_room_command_protocol::PlayerListWireEntry& target =
                        wire_entries[index];
                    target.encoded_character_name = source.character_name;
                    target.encoded_character_name_length = name_length;
                    target.player_value = source.field_02;
                    target.client_field_0 = source.field_00;
                    target.client_field_1 = source.field_01;
                    target.client_field_2 = source.field_22;
                    target.client_field_3 = source.field_23;
                    target.client_field_4 = source.field_24;
                }
                if (names_are_valid &&
                    pc_room_command_protocol::BuildPlayerListSuccessResponse(
                        *packet.get(), wire_entries, entry_count)) {
                    user->Send(packet);
                    return 0;
                }
            }
        }

        if (pc_room_command_protocol::BuildPlayerListFailureResponse(
                *packet.get(), 3u)) {
            user->Send(packet);
        }
    }
    return 0;
}


// IDA_EA: 0x84EE030
// IDA_NAME: _ZN30Inter_ResposncePCRoomPlyerListC2Ev
// DEMANGLED: Inter_ResposncePCRoomPlyerList::Inter_ResposncePCRoomPlyerList(void)
Inter_ResposncePCRoomPlyerList::Inter_ResposncePCRoomPlyerList() {}

// IDA_EA: 0x84F819C (D2), 0x84F81CC (D0)
Inter_ResposncePCRoomPlyerList::~Inter_ResposncePCRoomPlyerList() {}


// IDA_EA: 0x84DA0AA
// IDA_NAME: _ZN31Inter_ResposncePCRoomPlyerCount12dispatch_sigEP5CUserPci
// DEMANGLED: Inter_ResposncePCRoomPlyerCount::dispatch_sig(CUser *,char *,int)
int Inter_ResposncePCRoomPlyerCount::dispatch_sig(CUser* user,
                                                  char* payload,
                                                  int payload_size) {
    if (user && payload && user->get_state() &&
        payload_size >= static_cast<int>(sizeof(SIG_PCROOM_PLAYER_COUNT_RESPONSE))) {
        const SIG_PCROOM_PLAYER_COUNT_RESPONSE* const reply =
            reinterpret_cast<const SIG_PCROOM_PLAYER_COUNT_RESPONSE*>(payload);
        if (user->get_charac_no(-1) ==
            static_cast<int>(reply->prefix.character_id)) {
            PacketGuard packet;
            if (pc_room_command_protocol::BuildPlayerCountSuccessResponse(
                    *packet.get(), reply->player_count)) {
                user->Send(packet);
            }
        } else {
            LogManager::logFormat(
                1, "InterDispatcher.cpp",
                "virtual int Inter_ResposncePCRoomPlyerCount::dispatch_sig(CUser*, char*, int)",
                0x41cc,
                "Inter_ResponsePCRoomPlayerCount::dispatch_sig() : pUser->get_charac_no(%d) != recv->m_uCharID(%d)",
                user->get_charac_no(-1),
                static_cast<int>(reply->prefix.character_id));
        }
    }
    return 0;
}


// IDA_EA: 0x84EE04C
// IDA_NAME: _ZN31Inter_ResposncePCRoomPlyerCountC2Ev
// DEMANGLED: Inter_ResposncePCRoomPlyerCount::Inter_ResposncePCRoomPlyerCount(void)
Inter_ResposncePCRoomPlyerCount::Inter_ResposncePCRoomPlyerCount() {}

// IDA_EA: 0x84F814E (D2), 0x84F817E (D0)
Inter_ResposncePCRoomPlyerCount::~Inter_ResposncePCRoomPlyerCount() {}
