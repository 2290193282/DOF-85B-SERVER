#include "old_game/player/core/cuser.h"

#include "old_game/pvp/battlefield/battle_field.h"
#include "infra/network/packet/packet_guard.h"
#include "old_game/player/session/client_basic_notification_protocol.h"

#include <vector>

extern bool fnEnumDungeonClear(short dungeon_index,
                               char difficulty,
                               char* callback_arguments);

// IDA_EA: 0x86781B4
// IDA_NAME: _ZN5CUser20SendDungeonClearListEv
// DEMANGLED: CUser::SendDungeonClearList(void)
void CUser::SendDungeonClearList() {
    const WongWork::CDungeonClear* const dungeon_clear =
        reinterpret_cast<const WongWork::CDungeonClear*>(getDungeonClearRefR());
    if (!dungeon_clear) {
        return;
    }
    const int entry_count = dungeon_clear->getDungeonClearSize();
    if (entry_count < 0 || entry_count >= 0xffff) {
        return;
    }
    typedef std::vector<client_basic_notification_protocol::
                            DungeonPermissionEntry>
        DungeonPermissionEntries;
    DungeonPermissionEntries entries;
    try {
        entries.reserve(static_cast<size_t>(entry_count));
    } catch (...) {
        return;
    }
    if (dungeon_clear->enumDungeonClear(this, fnEnumDungeonClear, &entries) !=
            0 ||
        entries.size() != static_cast<size_t>(entry_count)) {
        return;
    }
    PacketGuard packet;
    if (client_basic_notification_protocol::
            BuildDungeonPermissionNotification(
                *packet.get(),
                entries.empty() ? 0 : &entries[0],
                entries.size())) {
        Send(packet);
    }
}
