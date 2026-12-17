#include "old_game/player/session/script_reload_notification_protocol.h"

#include <limits.h>
#include <string.h>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace script_reload_notification_protocol {
namespace {

bool FinalizeAndCommit(PacketGuard& destination, PacketGuard& scratch) {
    if (!destination.get() || !scratch.get() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool IsEntryValid(const ScriptReloadEntry& entry) {
    return entry.script_name_cp936 && entry.script_name_length != 0u &&
           entry.script_name_length <= kMaximumScriptReloadNameBytes &&
           memchr(entry.script_name_cp936, '\0', entry.script_name_length) == 0 &&
           entry.compiled_blob && entry.compiled_blob_length != 0u &&
           entry.compiled_blob_length <= static_cast<size_t>(INT_MAX) &&
           entry.allocation_size >= entry.compiled_blob_length;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: HandleNotiEndScriptReload @ 0x00B562B0 reads
// u8 entry_count, then each entry as u8 dispatch_flag, u32-length CP936 name,
// u32 allocation_size and u32-length compiled blob.  The client allocates the
// declared size before reading the blob, so the writer rejects overflow.
bool BuildEndScriptReloadNotification(PacketGuard& destination,
                                      const ScriptReloadEntry* entries,
                                      size_t entry_count) {
    if (!destination.get() || entry_count > kMaximumScriptReloadEntries ||
        (entry_count != 0u && !entries)) {
        return false;
    }
    for (size_t index = 0u; index < entry_count; ++index) {
        if (!IsEntryValid(entries[index])) {
            return false;
        }
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_END_SCRIPT_RELOAD) != 1 ||
        scratch.put_byte(static_cast<int>(entry_count)) != 1) {
        return false;
    }
    for (size_t index = 0u; index < entry_count; ++index) {
        const ScriptReloadEntry& entry = entries[index];
        if (scratch.put_byte(static_cast<int>(entry.dispatch_flag)) != 1 ||
            scratch.put_int(static_cast<int>(entry.script_name_length)) != 1 ||
            scratch.put_binary(entry.script_name_cp936,
                               static_cast<int>(entry.script_name_length)) != 1 ||
            scratch.put_int(static_cast<int>(entry.allocation_size)) != 1 ||
            scratch.put_int(static_cast<int>(entry.compiled_blob_length)) != 1 ||
            scratch.put_binary(
                reinterpret_cast<const char*>(entry.compiled_blob),
                static_cast<int>(entry.compiled_blob_length)) != 1) {
            return false;
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace script_reload_notification_protocol
