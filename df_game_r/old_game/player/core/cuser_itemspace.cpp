#include "old_game/player/core/cuser.h"

#include "old_game/appearance/pet/creature.h"
#include "old_game/economy/inventory/inventory.h"
#include "infra/log/format/trace.h"
#include "infra/network/packet/packet_guard.h"

#include <cstdio>

namespace {

void LogItemListPacket(const PacketGuard& packet,
                       int item_space,
                       int user_id) {
    if (item_space != 0 || !packet.get() || !packet.is_finallized()) {
        return;
    }

    const int packet_length = packet.get_len();
    LogManager::logFormat(
        1,
        "cuser_itemspace.cpp",
        "void LogItemListPacket(const PacketGuard&, int, int)",
        0,
        "[WORLD_ENTRY][NOTI13_PACKET] uid=%d item_space=%d length=%d",
        user_id,
        item_space,
        packet_length);

    const unsigned char* const bytes =
        reinterpret_cast<const unsigned char*>(packet.get()->get_buf_ptr(0));
    if (!bytes || packet_length <= 0) {
        return;
    }

    enum { kBytesPerLine = 48 };
    for (int offset = 0; offset < packet_length; offset += kBytesPerLine) {
        const int line_length =
            packet_length - offset < kBytesPerLine
                ? packet_length - offset
                : kBytesPerLine;
        char hexadecimal[kBytesPerLine * 3 + 1] = {};
        int output_offset = 0;
        for (int index = 0; index < line_length; ++index) {
            output_offset += std::snprintf(
                hexadecimal + output_offset,
                sizeof(hexadecimal) - static_cast<size_t>(output_offset),
                "%02X%s",
                bytes[offset + index],
                index + 1 == line_length ? "" : " ");
        }
        LogManager::logFormat(
            1,
            "cuser_itemspace.cpp",
            "void LogItemListPacket(const PacketGuard&, int, int)",
            0,
            "[WORLD_ENTRY][NOTI13_HEX] offset=%d bytes=%s",
            offset,
            hexadecimal);
    }
}

}  // namespace

// IDA_EA: 0x865DB6C
// IDA_NAME: _ZN5CUser14send_itemspaceEi
// DEMANGLED: CUser::send_itemspace(int)
int CUser::send_itemspace(int item_space) {
    PacketGuard packet;
    switch (item_space) {
    case 0:
        if (getCurCharacInvenR()->MakeItemList(
                static_cast<INVEN_TYPE>(1), &packet) != 1) {
            return 0;
        }
        LogItemListPacket(packet, item_space, GetUID());
        return Send(packet);

    case 1:
        if (getCurCharacInvenR()->MakeItemList(
                static_cast<INVEN_TYPE>(2), &packet) != 1) {
            return 0;
        }
        return Send(packet);

    case 2:
        if (getCurCharacCargoR()->MakeItemList(&packet) != 1) {
            return 0;
        }
        return Send(packet);

    case 7:
        // The official itemspace-7 sequence is two S2C packets: NOTI105
        // creature metadata first, then NOTI13 itemspace 7.  Preserve the
        // short-circuit so a failed first send never builds the second body.
        if (getCurCharacInvenR()->GetCreatureMgrR()->SendCreatureItemList() !=
                1 ||
            getCurCharacInvenR()->MakeItemList(
                static_cast<INVEN_TYPE>(3), &packet) != 1) {
            return 0;
        }
        return Send(packet);

    case 12:
        if (IsExistAccountCargo()) {
            return static_cast<CAccountCargo*>(GetAccountCargo())
                ->SendItemList();
        }
        return 1;
    }
    return 0;
}
