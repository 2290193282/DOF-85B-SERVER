#include "old_game/social/party/party.h"

#include <vector>

#include "old_game/dungeon/blood/blood_dungeon_notification_protocol.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/packet_guard.h"

// IDA_EA: 0x85B8BF8
// IDA_NAME: _ZN6CParty22BloodClearRewardPacketEiiiPK10Inven_ItemiS2_iS2_iS2_
// DEMANGLED: CParty::BloodClearRewardPacket(
//     int,int,int,Inven_Item const*,int,Inven_Item const*,int,
//     Inven_Item const*,int,Inven_Item const*)
void CParty::BloodClearRewardPacket(int member_slot,
                                    int current_blood_round,
                                    int first_item_count,
                                    const Inven_Item* first_items,
                                    int second_item_count,
                                    const Inven_Item* second_items,
                                    int third_item_count,
                                    const Inven_Item* third_items,
                                    int fourth_item_count,
                                    const Inven_Item* fourth_items) {
    const int counts[
        blood_dungeon_notification_protocol::kBloodDungeonRewardGroupCount] = {
        first_item_count,
        second_item_count,
        third_item_count,
        fourth_item_count,
    };
    const Inven_Item* const sources[
        blood_dungeon_notification_protocol::kBloodDungeonRewardGroupCount] = {
        first_items,
        second_items,
        third_items,
        fourth_items,
    };
    std::vector<
        blood_dungeon_notification_protocol::BloodDungeonRewardItem>
        adapted[
            blood_dungeon_notification_protocol::kBloodDungeonRewardGroupCount];
    blood_dungeon_notification_protocol::BloodDungeonRewardGroup groups[
        blood_dungeon_notification_protocol::kBloodDungeonRewardGroupCount];
    for (int group = 0;
         group <
             blood_dungeon_notification_protocol::
                 kBloodDungeonRewardGroupCount;
         ++group) {
        if (counts[group] < 0 ||
            counts[group] >
                blood_dungeon_notification_protocol::
                    kMaximumBloodDungeonRewardItemsPerGroup ||
            (counts[group] != 0 && !sources[group])) {
            return;
        }
        adapted[group].reserve(static_cast<size_t>(counts[group]));
        for (int item = 0; item < counts[group]; ++item) {
            blood_dungeon_notification_protocol::BloodDungeonRewardItem value;
            value.item_id = sources[group][item].item_id_;
            value.add_info = sources[group][item].get_add_info();
            adapted[group].push_back(value);
        }
        groups[group].items = adapted[group].empty() ? 0 : &adapted[group][0];
        groups[group].item_count = adapted[group].size();
    }

    PacketGuard packet;
    PacketBuf* const packet_buffer = packet.get();
    if (packet_buffer &&
        blood_dungeon_notification_protocol::
            BuildBloodDungeonStateRewardNotification(
                *packet_buffer,
                static_cast<uint8_t>(current_blood_round),
                static_cast<uint8_t>(battle_field_.getBloodMaxRound()),
                groups)) {
        members_[member_slot].user->Send(packet);
    }
}
