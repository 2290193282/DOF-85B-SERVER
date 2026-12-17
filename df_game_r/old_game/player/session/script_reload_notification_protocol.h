#ifndef OLDSRV_OLD_GAME_PLAYER_SESSION_SCRIPT_RELOAD_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PLAYER_SESSION_SCRIPT_RELOAD_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace script_reload_notification_protocol {

enum {
    kMaximumScriptReloadEntries = 255,
    kMaximumScriptReloadNameBytes = 259,
};

struct ScriptReloadEntry {
    uint8_t dispatch_flag;
    const char* script_name_cp936;
    size_t script_name_length;
    uint32_t allocation_size;
    const uint8_t* compiled_blob;
    size_t compiled_blob_length;
};

bool BuildEndScriptReloadNotification(PacketGuard& destination,
                                      const ScriptReloadEntry* entries,
                                      size_t entry_count);

}  // namespace script_reload_notification_protocol

#endif  // OLDSRV_OLD_GAME_PLAYER_SESSION_SCRIPT_RELOAD_NOTIFICATION_PROTOCOL_H_
