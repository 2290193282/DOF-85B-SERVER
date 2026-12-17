#include "old_game/economy/inventory/carry_gold_expansion_runtime.h"
#include "old_game/pvp/battlefield/battle_field.h"

#include "common/manager/global_lifecycle.h"
#include "common/manager/data_manager.h"
#include "old_game/economy/inventory/special_item_routing_manager_abi.h"
#include "old_game/social/party/party.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"

namespace WongWork {

namespace {


int PreviewBossTowerMoneyGain(CUser* user, int money) {
  if (!user || money < 0)
    return 0;
  const int limit = carry_gold::LimitForUser(
      user,
      G_CDataManager()->GetMoneyLimitPerLevel(user->get_charac_level(), user->get_acc_name()));
  const unsigned int before = static_cast<unsigned int>(user->getCurCharacInvenR()->get_money());
  const unsigned int added = static_cast<unsigned int>(money);
  const unsigned int after =
      static_cast<int>(static_cast<unsigned int>(limit) - added) >= static_cast<int>(before)
          ? before + added
          : static_cast<unsigned int>(limit);
  return static_cast<int>(after - before);
}


}  // namespace

// IDA_EA: 0x814E57A
// IDA_NAME: _ZN8WongWork10CBossStage17RoutingPickupItemEP5CUserjR8map_item
// DEMANGLED: WongWork::CBossStage::RoutingPickupItem(CUser *,unsigned int,map_item &)
int CBossStage::RoutingPickupItem(CUser* user,
                                  unsigned int unique_id,
                                  map_item& item) {
    CSpecialItemRoutingManager* const manager =
        G_CGameManager()->GetSpecialItemRoutingManager();
    const int started = manager->StartRouting(user, item.item, unique_id);
    if (!started) {
        return 1;
    }

    PacketGuard packet;
    packet.clear();
    packet.put_header(1, ENUM_CMDPACKET_GET_ITEM);
    packet.put_byte(0);
    packet.put_byte(started);
    packet.finalize(true);
    user->Send(packet);
    return 0;
}

// IDA_EA: 0x814F0E6
// IDA_NAME: _ZN8WongWork10CBossStage14GoldPickupItemEP5CUserjRK8map_item
// DEMANGLED: WongWork::CBossStage::GoldPickupItem(CUser *,unsigned int,map_item const&)
int CBossStage::GoldPickupItem(CUser* user,
                               unsigned int unique_id,
                               const map_item& item) {
    int live_member_count = 0;
    for (int member_slot = 0; member_slot <= 3; ++member_slot) {
        if (member_alive_[member_slot]) {
            ++live_member_count;
        }
    }

    PacketGuard packet;
    packet.clear();
    if (live_member_count == 0) {
        packet.put_header(1, ENUM_CMDPACKET_GET_ITEM);
        packet.put_byte(0);
        packet.put_byte(21);
        packet.finalize(true);
        user->Send(packet);
        return 0;
    }

    const int money = item.item.get_add_info();
    const int individual_money = money / live_member_count;
    const int picker_money = individual_money + money % live_member_count;
    CUser* planned_members[4] = {0, 0, 0, 0};
    int before_money[4] = {0, 0, 0, 0};
    int requested_money[4] = {0, 0, 0, 0};
    int planned_gain[4] = {0, 0, 0, 0};

    packet.put_header(0, ENUM_NOTIPACKET_GET_ITEM);
    packet.put_short(static_cast<int>(unique_id));
    packet.put_short(user->get_unique_id());
    for (int member_slot = 0; member_slot <= 3; ++member_slot) {
        CUser* const member = party_->get_user(member_slot);
        if (member &&
            static_cast<unsigned char>(party_->checkValidUser(member_slot))) {
            packet.put_byte(1);
            planned_members[member_slot] = member;
            before_money[member_slot] =
                member->getCurCharacInvenR()->get_money();
            requested_money[member_slot] =
                member == user ? picker_money : individual_money;
            planned_gain[member_slot] = PreviewBossTowerMoneyGain(
                member, requested_money[member_slot]);
            packet.put_int(planned_gain[member_slot]);
            packet.put_byte(1);
            packet.put_int(0);
            packet.put_int(0);
        } else {
            packet.put_byte(0);
            packet.put_int(0);
        }
    }
    for (int member_slot = 4; member_slot < 8; ++member_slot) {
        packet.put_byte(0);
        packet.put_int(0);
    }

    packet.finalize(true);
    if (!packet.is_finallized() ||
        packet.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return 0;
    }
    if (map_info_.items_.find(static_cast<int>(unique_id)) ==
        map_info_.items_.end()) {
        return 0;
    }
    for (int member_slot = 0; member_slot <= 3; ++member_slot) {
        if (planned_members[member_slot] &&
            planned_members[member_slot]->getCurCharacInvenR()->get_money() !=
                before_money[member_slot]) {
            return 0;
        }
    }
    map_info_.items_.erase(static_cast<int>(unique_id));
    for (int member_slot = 0; member_slot <= 3; ++member_slot) {
        CUser* const member = planned_members[member_slot];
        if (!member) continue;
        int gained = member->getCurCharacInvenW()->gain_money(
            requested_money[member_slot],
            static_cast<eMoneyAddReason>(4), true, 0);
        if (gained < 0) gained = 0;
        if (gained < requested_money[member_slot]) {
            member->SendMoneyFullReason(
                static_cast<ENUM_MONEY_FULL_REASON>(0),
                static_cast<unsigned long>(requested_money[member_slot]),
                static_cast<unsigned long>(gained));
        }
    }
    party_->send_to_party(packet);
    return 1;
}

}  // namespace WongWork
