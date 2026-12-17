#include "old_game/pvp/battlefield/battle_field.h"
#include "old_game/dungeon/tower/boss_tower_notification_protocol.h"
#include "old_data/PVF/map/datamanager/map_runtime.h"
#include "old_game/economy/equipment/item_option.h"
#include "common/manager/server_utility.h"
#include "old_game/social/party/party.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"

#include <new>

// IDA_EA: 0x88F8AE6
// IDA_NAME: _ZN10RandomListD2Ev
// DEMANGLED: RandomList::~RandomList(void)
RandomList::~RandomList() {
}

namespace WongWork {

// IDA_EA: 0x8149466
// IDA_NAME: _ZN8WongWork9CBossPlay18getLiveMemberCountEv
// DEMANGLED: WongWork::CBossPlay::getLiveMemberCount(void)
int CBossPlay::getLiveMemberCount() {
    int count = 0;
    for (int member_slot = 0; member_slot != 4; ++member_slot) {
        if (member_alive_[member_slot]) {
            ++count;
        }
    }
    return count;
}

// IDA_EA: 0x814D1B6
// IDA_NAME: _ZN8WongWork10CBossStage13moveNextStageEv
// DEMANGLED: WongWork::CBossStage::moveNextStage(void)
int CBossStage::moveNextStage() {
    if (!map_info_.monsters_.empty()) {
        return 0;
    }
    if (current_stage_ >= maximum_stage_) {
        return 0;
    }
    ++current_stage_;
    return 1;
}

// IDA_EA: 0x814D214
// IDA_NAME: _ZN8WongWork10CBossStage16killMonsterEraseEtR11map_monsterRi
// DEMANGLED: WongWork::CBossStage::killMonsterErase(unsigned short,map_monster &,int &)
int CBossStage::killMonsterErase(uint16_t monster_id,
                                 map_monster& monster,
                                 int& monster_kind) {
    std::map<int, map_monster>::iterator found =
        map_info_.monsters_.find(static_cast<int>(monster_id));
    if (found == map_info_.monsters_.end()) {
        return 0;
    }

    monster = found->second;
    monster_kind = static_cast<int>(found->second.monster_level_);
    map_info_.monsters_.erase(static_cast<int>(monster_id));
    return 1;
}

// IDA_EA: 0x814F4FC
// IDA_NAME: _ZN8WongWork10CBossStage14randomMapIndexERi
// DEMANGLED: WongWork::CBossStage::randomMapIndex(int &)
int CBossStage::randomMapIndex(int& map_index) {
    const RandomTowerMapIndexTable& indexes =
        dungeon_->getRandomTowerMapIndexes();
    RandomTowerMapIndexTable::const_iterator found =
        indexes.find(static_cast<int>(current_stage_));
    if (found == indexes.end()) {
        return 0;
    }

    const std::vector<RandomList> candidates = found->second;
    const int random_value = static_cast<int>(get_rand_int(10000));
    int accumulated_weight = 0;
    for (size_t index = 0; index < candidates.size(); ++index) {
        accumulated_weight += candidates[index].weight;
        if (random_value < accumulated_weight) {
            map_index = candidates[index].map_index;
            break;
        }
    }
    return 1;
}

// IDA_EA: 0x814CE12
// IDA_NAME: _ZN8WongWork10CBossStage17SendMapInfoPacketEv
// DEMANGLED: WongWork::CBossStage::SendMapInfoPacket(void)
int CBossStage::SendMapInfoPacket() {
    typedef boss_tower_notification_protocol::StageMonsterFields
        StageMonsterFields;
    typedef boss_tower_notification_protocol::StageItemFields StageItemFields;
    const size_t monster_count = map_info_.monsters_.size();
    const size_t item_count = map_info_.items_.size();
    if (monster_count > 255u || item_count > 255u) {
        return 0;
    }

    StageMonsterFields* const monsters =
        monster_count == 0u
            ? 0
            : new (std::nothrow) StageMonsterFields[monster_count];
    if (monster_count != 0u && !monsters) {
        return 0;
    }
    StageItemFields* const items =
        item_count == 0u ? 0
                         : new (std::nothrow) StageItemFields[item_count];
    if (item_count != 0u && !items) {
        delete[] monsters;
        return 0;
    }

    size_t monster_index = 0u;
    for (std::map<int, map_monster>::const_iterator it =
             map_info_.monsters_.begin();
         it != map_info_.monsters_.end(); ++it) {
        const map_monster& monster = it->second;
        StageMonsterFields fields = {};
        fields.spawn_sequence =
            static_cast<int32_t>(monster.spawn_sequence_);
        fields.unique_id =
            static_cast<uint16_t>(monster.map_monster_unique_id_);
        fields.monster_id = static_cast<uint16_t>(monster.monster_id_);
        fields.monster_level =
            static_cast<uint8_t>(monster.monster_level_);
        fields.monster_kind =
            static_cast<uint8_t>(monster.monster_kind_);
        fields.packet_value_13 =
            static_cast<uint8_t>(monster.packet_value_13_);
        fields.stage_monster_type =
            static_cast<uint8_t>(monster.stage_monster_type_);
        monsters[monster_index++] = fields;
    }

    size_t item_index = 0u;
    for (std::map<int, map_item>::const_iterator it =
             map_info_.items_.begin();
         it != map_info_.items_.end(); ++it) {
        const map_item& map_item_value = it->second;
        const Inven_Item& item = map_item_value.item;
        StageItemFields fields = {};
        fields.packet_kind =
            static_cast<uint8_t>(map_item_value.packet_value_01_);
        fields.unique_id =
            static_cast<uint16_t>(map_item_value.unique_id_);
        fields.item_id = static_cast<int32_t>(item.item_id_);
        fields.add_info = static_cast<int32_t>(item.get_add_info());
        fields.avatar_select = static_cast<uint16_t>(item.avatar_select_);
        fields.amplify_type = static_cast<uint8_t>(
            item.amplify_option_.getAbilityType());
        fields.amplify_value = static_cast<uint16_t>(
            item.amplify_option_.getAbilityValue());
        fields.origin_monster_type =
            static_cast<uint16_t>(map_item_value.monster_type_);
        items[item_index++] = fields;
    }

    PacketGuard packet;
    PacketBuf* const packet_buffer = packet.get();
    const bool built =
        packet_buffer &&
        boss_tower_notification_protocol::BuildStartBossTowerMapNotification(
            *packet_buffer, static_cast<uint16_t>(current_stage_),
            static_cast<int32_t>(map_info_.random_map_seed_),
            static_cast<uint16_t>(map_info_.map_index_), monsters,
            monster_count, items, item_count);
    delete[] items;
    delete[] monsters;
    if (!built) {
        return 0;
    }
    party_->send_to_party(packet);
    return 1;
}

}  // namespace WongWork
