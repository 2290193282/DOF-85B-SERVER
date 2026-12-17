#include "old_game/pvp/battlefield/battle_field.h"

#include <cstdint>
#include <list>
#include <vector>

#include "old_data/PVF/aicharacter/datamanager/ai_character_runtime.h"
#include "old_data/PVF/map/datamanager/map_runtime.h"
#include "old_data/PVF/aicharacter/datamanager/monster_manager.h"
#include "common/manager/data_manager.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "old_game/dungeon/notification/die_monster_cn_wire.h"
#include "old_game/dungeon/tower/tower_rank_blood_abi.h"
#include "old_data/PVF/data/item_generator_types.h"
#include "old_game/social/party/party.h"
#include "old_game/economy/equipment/avatar_equipment_value_types.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"
#include "common/manager/system_time.h"

namespace WongWork {

// IDA_EA: 0x814D300
// IDA_NAME: _ZN8WongWork10CBossStage17KillMonsterGetExpERK11map_monsterRj
// DEMANGLED: WongWork::CBossStage::KillMonsterGetExp(map_monster const&,
//             unsigned int &)
int CBossStage::KillMonsterGetExp(const map_monster& monster,
                                  unsigned int& gained_exp) {
    if (!party_ || !dungeon_) return 0;
    const stDeathTower_t* const tower_script =
        G_CDataManager()->GetTowerScript(
            static_cast<unsigned int>(dungeon_->get_index()));
    if (!tower_script) return 0;
    const int member_level_gap = party_->getMemberLevelGap();
    for (int member_slot = 0; member_slot <= 3; ++member_slot) {
        CUser* const user = party_->get_user(member_slot);
        if (!user ||
            static_cast<unsigned char>(
                party_->checkValidUser(member_slot)) != 1u ||
            party_->battle_field().instance_dungeon_mode() == 1) {
            continue;
        }

        G_CDataManager()->get_mob_reward(
            user->get_charac_level(), gained_exp);
        gained_exp = static_cast<unsigned int>(
            party_->getMonsterTotalExp(
                gained_exp,
                static_cast<char>(monster.monster_kind_),
                static_cast<int>(stage_value_aec_),
                1.0f,
                1.0f,
                false));

        if (monster.monster_kind_ == 5u) {
            gained_exp = static_cast<unsigned int>(
                static_cast<int>(
                    tower_script->apc_exp_weight *
                    static_cast<float>(gained_exp)));
        }
        gained_exp = static_cast<unsigned int>(
            static_cast<int>(
                tower_script->monster_exp_weight *
                static_cast<float>(gained_exp)));

        STGainedEachExpData gained_each_exp;
        gained_each_exp.gained_exp = gained_exp;
        gained_each_exp.member_level_gap = member_level_gap;
        gained_exp = static_cast<unsigned int>(
            party_->sumGainedEachExp(user, gained_each_exp));
        user->calcHelpAbuseRatio(gained_exp, false);

        int first_result = 0;
        int second_result = 0;
        const eExpAddReason reason = static_cast<eExpAddReason>(
            monster.monster_kind_ == 5 ? 12 : 11);
        if (user->gain_exp_sp(
                static_cast<int>(gained_exp),
                first_result,
                second_result,
                reason,
                monster.monster_id_,
                false)) {
            user->SendNotiPacket(
                static_cast<CUser::eSendTarget>(2),
                static_cast<ENUM_NOTIPACKET>(2),
                1);
        }

        ENUM_QUEST_ENEMY_TYPE enemy_type =
            static_cast<ENUM_QUEST_ENEMY_TYPE>(1);
        const signed char signed_monster_kind =
            static_cast<signed char>(monster.monster_kind_);
        if (signed_monster_kind > 4 && signed_monster_kind <= 8) {
            enemy_type = static_cast<ENUM_QUEST_ENEMY_TYPE>(2);
        }
        user->CheckQuestMonster(dungeon_->get_index(),
                                monster.monster_id_,
                                enemy_type);
    }
    return 1;
}

// IDA_EA: 0x814D628
// IDA_NAME: _ZN8WongWork10CBossStage19killMonsterDropItemERK11map_monsteritt
// DEMANGLED: WongWork::CBossStage::killMonsterDropItem(map_monster const&,
//             int,unsigned short,unsigned short)
int CBossStage::killMonsterDropItem(const map_monster& monster,
                                    int monster_kind,
                                    unsigned short monster_id,
                                    unsigned short monster_type) {
    std::vector<unsigned long> tower_specific_items;
    std::list<map_item> dropped_items;
    stGenerateResult_t generated;
    tower_specific_items.clear();
    dropped_items.clear();
    generated.items.clear();

    if (static_cast<signed char>(monster.monster_kind_) <= 4) {
        CMonster* const monster_data =
            G_CDataManager()->find_monster(monster.monster_id_);
        if (monster_data) {
            stGenerateRefData_t reference;
            reference.generator_data.boss_monster_drop.monster_kind =
                static_cast<std::uint8_t>(monster_kind);
            reference.generator_data.boss_monster_drop.member_count_class =
                static_cast<std::uint8_t>(member_count_class_);
            reference.generator_data.boss_monster_drop.party_member_count =
                static_cast<std::uint8_t>(party_->get_member_count());
            monster_data->generateIndependentItem(
                reference, generated.items);
        }
    } else {
        CAICharacterList* const ai_character_list =
            G_CDataManager()->get_ai_character_list();
        CAICharacter* const ai_character =
            ai_character_list->get(
                static_cast<std::uint32_t>(monster.monster_id_));
        if (ai_character) {
            if (static_cast<unsigned char>(
                    dungeon_->hasTowerItemDrop()) != 0u) {
                ai_character->deathTowerSpecifyItemDrop(
                    tower_specific_items);
            }
            stGenerateRefData_t reference;
            reference.generator_data.boss_monster_drop.monster_kind =
                static_cast<std::uint8_t>(monster_kind);
            reference.generator_data.boss_monster_drop.member_count_class =
                static_cast<std::uint8_t>(member_count_class_);
            reference.generator_data.boss_monster_drop.party_member_count =
                static_cast<std::uint8_t>(party_->get_member_count());
            ai_character->generateIndependentItem(
                reference, generated.items);
        }
    }

    const int first_drop_unique_id = map_info_.next_drop_item_unique_id_;
    size_t drop_offset = 0;
    for (std::vector<Inven_Item>::const_iterator item =
             generated.items.begin();
         item != generated.items.end();
         ++item) {
        map_item dropped_item;
        dropped_item.routing_eligible_ = 1u;
        dropped_item.monster_type_ = monster_type;
        dropped_item.created_at_sec_ =
            static_cast<std::uint32_t>(
                GlobalData::s_systemTime_.getCurSec());
        dropped_item.item = *item;
        dropped_item.unique_id_ = static_cast<std::uint32_t>(
            first_drop_unique_id) +
            static_cast<std::uint32_t>(drop_offset++);
        dropped_items.push_back(dropped_item);
    }

    if (dropped_items.size() > 0xffu ||
        (!dropped_items.empty() &&
         (first_drop_unique_id < 0 || first_drop_unique_id > 0xffff ||
          dropped_items.size() > static_cast<size_t>(
              0x10000 - first_drop_unique_id)))) {
        // NOTI38 owns a u8 drop count.  Never write more records than the
        // count can describe, otherwise the next branch byte is misframed.
        return 0;
    }
    int expected_drop_unique_id = first_drop_unique_id;
    for (std::list<map_item>::const_iterator item = dropped_items.begin();
         item != dropped_items.end(); ++item, ++expected_drop_unique_id) {
        if (item->unique_id_ !=
                static_cast<std::uint32_t>(expected_drop_unique_id) ||
            map_info_.items_.find(expected_drop_unique_id) !=
                map_info_.items_.end()) {
            return 0;
        }
    }

    int item_count = 0;
    PacketGuard packet;
    if (packet.put_header(0, ENUM_NOTIPACKET_DIE_MONSTER) != 1 ||
        packet.put_short(monster_id) != 1) {
        return 0;
    }
    int item_count_index = packet.get_index();
    if (packet.put_byte(item_count) != 1) {
        return 0;
    }

    stAvatarEmblemInfo_t emblem;
    emblem.init();
    for (std::list<map_item>::const_iterator item =
             dropped_items.begin();
         item != dropped_items.end();
         ++item) {
        if (packet.put_short(static_cast<int>(item->unique_id_)) != 1 ||
            packet.put_int(item->item.getKey()) != 1 ||
            packet.put_byte(item->item.GetItemAttr()) != 1) {
            return 0;
        }

        CEquipItem* avatar_item = 0;
        if (item->item.isAvatarItemType()) {
            avatar_item = static_cast<CEquipItem*>(
                G_CDataManager()->find_item(
                    item->item.getKey()));
        }
        if (item->item.isAvatarItemType() && avatar_item) {
            const int avatar_period = avatar_item->getAvatarPeriod(
                static_cast<unsigned char>(
                    item->item.avatar_select_));
            if (packet.put_int(86400 * avatar_period) != 1) {
                return 0;
            }
            emblem.init();
            avatar_item->getAvatarSocket(
                item->item.avatar_select_, emblem);
        } else {
            if (packet.put_int(item->item.get_add_info()) != 1) {
                return 0;
            }
        }

        if (packet.put_short(item->item.avatar_select_) != 1 ||
            packet.put_byte(
                item->item.amplify_option_.getAbilityType()) != 1 ||
            packet.put_short(
                item->item.amplify_option_.getAbilityValue()) != 1 ||
            packet.put_standard_item_tail(item->item) != 1) {
            return 0;
        }
        if (item->item.isAvatarItemType()) {
            if (packet.put_byte(1) != 1 || packet.put_int(30) != 1 ||
                packet.put_binary(reinterpret_cast<char*>(emblem.sockets),
                                  sizeof(emblem.sockets)) != 1) {
                return 0;
            }
            stAvatarExpansionInfo_t expansion;
            expansion.init();
            if (packet.put_int(4) != 1 ||
                packet.put_binary(reinterpret_cast<char*>(&expansion), 4) != 1) {
                return 0;
            }
        } else {
            if (packet.put_byte(0) != 1) {
                return 0;
            }
        }
        if (!die_monster_cn_wire::PutDropRowEnd(
                packet, item->monster_type_)) {
            return 0;
        }
        ++item_count;
    }

    if (!die_monster_cn_wire::PutOrdinarySuffix(
            packet, 0, 0, 0, 0)) {
        return 0;
    }
    if (packet.put_byte(item_count_index, item_count) != 1) {
        return 0;
    }
    packet.finalize(true);
    if (!packet.is_finallized() ||
        packet.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return 0;
    }

    std::map<int, map_monster>::iterator committed_monster =
        map_info_.monsters_.find(static_cast<int>(monster_id));
    if (committed_monster == map_info_.monsters_.end() ||
        map_info_.next_drop_item_unique_id_ != first_drop_unique_id) {
        return 0;
    }
    expected_drop_unique_id = first_drop_unique_id;
    for (std::list<map_item>::const_iterator item = dropped_items.begin();
         item != dropped_items.end(); ++item, ++expected_drop_unique_id) {
        if (item->unique_id_ !=
                static_cast<std::uint32_t>(expected_drop_unique_id) ||
            map_info_.items_.find(expected_drop_unique_id) !=
                map_info_.items_.end()) {
            return 0;
        }
    }
    if (!map_info_.TryAddItems(dropped_items)) {
        return 0;
    }
    map_info_.next_drop_item_unique_id_ = expected_drop_unique_id;
    map_info_.monsters_.erase(committed_monster);
    party_->send_to_party(packet);
    return 1;
}

// IDA_EA: 0x8150388
// IDA_NAME: _ZN8WongWork10CBossStage17handleKillMonsterEP5CUserttRK15MSG_MONSTER_DIEPi
// DEMANGLED: WongWork::CBossStage::handleKillMonster(CUser *,unsigned short,
//             unsigned short,MSG_MONSTER_DIE const&,int *)
int CBossStage::handleKillMonster(CUser* user,
                                  unsigned short monster_id,
                                  unsigned short monster_type,
                                  const MSG_MONSTER_DIE& message,
                                  int* result) {
    (void)result;

    if (!user || !party_ || !dungeon_) {
        return 0;
    }

    std::map<int, map_monster>::const_iterator prepared_monster =
        map_info_.monsters_.find(static_cast<int>(monster_id));
    if (prepared_monster == map_info_.monsters_.end()) {
        return 0;
    }
    const map_monster monster = prepared_monster->second;
    const int monster_kind = static_cast<int>(monster.monster_level_);

    if (party_->battle_field().instance_dungeon_mode() == 1) {
        PacketGuard packet;
        if (packet.put_header(0, ENUM_NOTIPACKET_DIE_MONSTER) != 1 ||
            packet.put_short(monster_id) != 1 ||
            packet.put_byte(0) != 1) {
            return 0;
        }
        if (!die_monster_cn_wire::PutOrdinarySuffix(
                packet, 0, 0, 0, 0)) {
            return 0;
        }
        packet.finalize(true);
        if (!packet.is_finallized() ||
            packet.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
            return 0;
        }
        std::map<int, map_monster>::iterator committed_monster =
            map_info_.monsters_.find(static_cast<int>(monster_id));
        if (committed_monster == map_info_.monsters_.end()) {
            return 0;
        }
        map_info_.monsters_.erase(committed_monster);
        party_->send_to_party(packet);
        return 1;
    }

    // KillMonsterGetExp always returns success after mutating every member;
    // its only unsafe dependency is the tower script dereference.  Validate
    // that dependency before NOTI38 publishes drops and removes the monster.
    if (!G_CDataManager()->GetTowerScript(
            static_cast<unsigned int>(dungeon_->get_index()))) {
        return 0;
    }

    if (static_cast<unsigned char>(
            killMonsterDropItem(monster,
                                monster_kind,
                                monster_id,
                                monster_type)) != 1u) {
        return 0;
    }

    unsigned int gained_exp = 0;
    (void)KillMonsterGetExp(monster, gained_exp);

    user->history_log().KillMonster(
        monster.monster_id_,
        message.field_a1e_,
        message.field_a1a_,
        message.field_a24_,
        message.field_a26_,
        message,
        static_cast<char>(monster.monster_kind_),
        monster.monster_kind_ == 5,
        user->getCurCharacExp(),
        static_cast<int>(gained_exp),
        static_cast<eExpAddReason>(11));

    return 1;
}

}  // namespace WongWork
