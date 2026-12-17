#include "old_game/social/party/party.h"

#include <cstring>
#include <stdint.h>

#include "old_data/PVF/common/datamanager/rdar_script.h"
#include "old_data/PVF/data/datamanager/server_parameter_script.h"
#include "old_data/PVF/map/datamanager/dungeon_runtime.h"
#include "old_data/PVF/map/datamanager/map_runtime.h"
#include "common/manager/data_manager.h"
#include "old_game/dungeon/instance/character_blood_dungeon_runtime.h"
#include "old_game/dungeon/instance/time_spiral_runtime.h"
#include "old_data/PVF/etc/time_spiral_script.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/session/client_basic_notification_protocol.h"
#include "old_game/world/region/game_world.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/log/format/log_manager.h"
#include "common/manager/os_api.h"

namespace {

int DeleteRequiredItem(CUser* user,
                       int item_id,
                       int count,
                       bool use_vilmark_lookup) {
    CInventory* const inventory_read = user->getCurCharacInvenR();
    const int slot = use_vilmark_lookup
                         ? inventory_read->check_vilmark_dungeon_item_exist(item_id)
                         : inventory_read->check_item_exist(item_id);
    if (slot == -1 || inventory_read->GetInvenSlot(1, slot).get_add_info() <
                          count) {
        return 17;
    }
    if (user->getCurCharacInvenW()->delete_item(
            static_cast<INVEN_TYPE>(1),
            slot,
            count,
            static_cast<eItemDelReason>(14),
            true) != 1) {
        return 17;
    }

    PacketGuard packet;
    packet.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                      ENUM_NOTIPACKET_UPDATE_ITEM_LIST);
    packet.put_byte(0);
    packet.put_short(1);
    if (!user->getCurCharacInvenR()->MakeItemPacket(
            static_cast<INVEN_TYPE>(1), slot, packet) ||
        packet.finalize(true) == 0 || !packet.is_finallized() ||
        packet.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return 17;
    }
    user->Send(packet);
    return 0;
}

int CheckAndConsumeRequiredItem(CUser* user, const RequiredItem& requirement) {
    if (!user || requirement.item_id == -1) {
        return 17;
    }
    CInventory* const inventory = user->getCurCharacInvenR();
    const int slot = inventory->check_item_exist(requirement.item_id);
    if (slot == -1 ||
        inventory->GetInvenSlot(1, slot).get_add_info() <
            requirement.item_count) {
        return 17;
    }
    if (!requirement.delete_after_start) {
        return 0;
    }
    return DeleteRequiredItem(
        user, requirement.item_id, requirement.item_count, false);
}

int ConsumeEventOrOrdinaryRequiredItem(const CDungeon* dungeon, CUser* user) {
    const RequiredItem* candidates[2] = {
        &dungeon->getEventRequiredItem(),
        &dungeon->getRequiredItem(),
    };
    int result = 17;
    for (int candidate = 0; candidate < 2; ++candidate) {
        if (candidates[candidate]->item_id == -1) {
            continue;
        }
        result = CheckAndConsumeRequiredItem(user, *candidates[candidate]);
        if (result == 0) {
            return 0;
        }
    }
    return result;
}

bool IsBloodAdmissionFeeFormat(const char* format) {
    if (!format) return false;
    unsigned int conversions = 0u;
    for (size_t index = 0u; index < 240u; ++index) {
        if (format[index] == '\0') return conversions == 1u;
        if (format[index] != '%') continue;
        ++index;
        if (index >= 240u) return false;
        if (format[index] == '%') continue;
        // This message has precisely one signed-int argument. A missing or
        // wrong legacy string must not become an arbitrary printf contract.
        if (format[index] != 'd' || ++conversions != 1u) return false;
    }
    return false;
}

bool FormatBloodAdmissionMessage(const char* format, bool found,
                                 int admission_fee, char (&text)[256],
                                 bool& used_fallback) {
    // CP936: "进入无尽的祭坛，消耗 %d 金币。". The target client consumes
    // NOTI12 text as encoded bytes; a UTF-8 source literal is not wire text.
    static const char fallback[] =
        "\xbd\xf8\xc8\xeb\xce\xde\xbe\xa1\xb5\xc4\xbc\xc0\xcc\xb3"
        "\xa3\xac\xcf\xfb\xba\xc4 %d \xbd\xf0\xb1\xd2\xa1\xa3";
    used_fallback = !found || !IsBloodAdmissionFeeFormat(format);
    const int length = OS_API::snprintf(text, sizeof(text),
        used_fallback ? fallback : format, admission_fee);
    return length > 0 && static_cast<size_t>(length) < sizeof(text);
}

void SendBloodDungeonAdmissionMessage(CUser* user, int admission_fee) {
    if (!user) return;
    char text[256] = {};
    bool found = false;
    const char* const format =
        g_scriptStringManager_.findString(4, "game_server_msg_110", &found);
    bool used_fallback = false;
    if (!FormatBloodAdmissionMessage(format, found, admission_fee, text,
                                     used_fallback)) return;
    if (used_fallback) {
        // NKPI initializes the list but has no legacy *.chn.str dictionaries.
        // Keep the resource fault visible in the server log instead of sending
        // RDARScriptStringManager::ERROR::... to the player's message window.
        LogManager::logFormat(1, "cparty_after_dungeon_start_runtime.cpp",
            "SendBloodDungeonAdmissionMessage", __LINE__,
            "[BLOOD_ADMISSION][TEXT_FALLBACK] key=game_server_msg_110 "
            "found=%d charac=%d fee=%d", found ? 1 : 0,
            user->getCurCharacNo(), admission_fee);
    }

    PacketGuard packet;
    const size_t text_length = std::strlen(text);
    if (packet.get() &&
        client_basic_notification_protocol::BuildMessageNotification(
            *packet.get(), 0u, 0u, 0u, text, text_length)) {
        user->Send(packet);
    }
}

int FinishSuccessfulDungeonStart(const CDungeon* dungeon,
                                 CUser* user,
                                 int dimension_mode) {
    if (dimension_mode != 1 &&
        dungeon_runtime::IsLimitedInCountDungeon(dungeon->get_index()) &&
        !dungeon_runtime::TryConsumeInCount(user, dungeon->get_index())) {
        return 173;
    }
    return 0;
}

}  // namespace

// IDA_EA: 0x859FCFC
// IDA_NAME: _ZN6CParty22do_after_dungeon_startEPK8CDungeonP5CUser
// DEMANGLED: CParty::do_after_dungeon_start(CDungeon const*,CUser *)
int CParty::do_after_dungeon_start(const CDungeon* dungeon, CUser* user) {
    if (dungeon->_do_after_dungeon_start(user) != 1) {
        return 173;
    }
    user->setCurCharacLastPlayDungeonIndex(dungeon->get_index());

    const int dimension_mode = battle_field_.instance_dungeon_mode_;
    const uint8_t blood_type = dungeon->blood_dungeon_type_;
    if (blood_type == 1u) {
        if (dimension_mode == 1) {
            SendBloodDungeonAdmissionMessage(user, 0);
            return FinishSuccessfulDungeonStart(
                dungeon, user, dimension_mode);
        }
        const int admission_fee = get_blood_dungeon_admission_fee(user);
        user->getCurCharacInvenW()->use_money(
            admission_fee, static_cast<eMoneySubReason>(34), true);
        user->SendUpdateItemList(static_cast<CUser::eSendTarget>(1),
                                 static_cast<ENUM_ITEMSPACE>(0),
                                 0);
        SendBloodDungeonAdmissionMessage(user, admission_fee);

        CCharacBloodDungeon* const blood =
            static_cast<CCharacBloodDungeon*>(user->GetCharacExpandData(
                static_cast<ENUM_CHARAC_EXPAND_TYPE>(1)));
        ServerParameterScript* const parameters =
            G_CDataManager()->get_server_parameter_script();
        const int entry_count = blood->GetEnterCount();
        const int lottery_point = parameters->GetLottePoint(entry_count);
        const int price_average =
            parameters->GetPriceAverage(user->get_charac_level());
        blood->IncEnterCount();
        blood->IncPoint(lottery_point);
        blood->IncUseGold(admission_fee - price_average);
    }

    const int dimension_type = dungeon->get_dimension_possible();
    if (dimension_type > 0) {
        if (dimension_mode == 1) {
            return FinishSuccessfulDungeonStart(
                dungeon, user, dimension_mode);
        }
        const int dimension_index = dimension_type - 1;
        if (static_cast<signed char>(user->getCurCharacR()
                                         ->fields_
                                         .dimension_inout_[dimension_index]) <=
                0 &&
            user->isGMUser() != 1) {
            return 173;
        }
        user->subDemensionInoutValue(static_cast<char>(dimension_index));
        G_GameWorld()->send_party_info_to_all(this, 1);
    }
    if (blood_type == 2u && dimension_mode != 1) {
        user->subUltimateInoutValue(2);
    }
    if (dungeon->isTournamentDungeon() && dungeon->get_index() == 122 &&
        dimension_mode != 1) {
        const int remaining = user->getUltimateInoutValue(0);
        if (remaining <= 0) {
            if (user->isGMUser() != 1) {
                return 173;
            }
        } else {
            user->subUltimateInoutValue(0);
        }
    }

    if (time_spiral::IsDungeon(dungeon->get_index())) {
        if (dimension_mode == 1) {
            return FinishSuccessfulDungeonStart(
                dungeon, user, dimension_mode);
        }
        if (time_spiral::ShouldConsumeTicket(
                this, user, dungeon->get_index())) {
            const RequiredItem& required = dungeon->getRequiredItem();
            const int result = DeleteRequiredItem(
                user, required.item_id, required.item_count, false);
            if (result != 0) return result;
            time_spiral::MarkTicketConsumed(
                this, user, dungeon->get_index());
        } else if (!time_spiral::IsTicketConsumed(
                       this, user, dungeon->get_index())) {
            // A missing/mismatched run generation must not turn a checked
            // TimeSpiral ticket into a free entry.
            return 17;
        }
    }

    // IDA 0x85A02C5 reads CDungeon+0x89c (ancient_dungeon_) before
    // joining the tournament branch.  Event dungeons are handled by the
    // distinct +0x85c branch below.
    if (dungeon->ancient_dungeon_ || dungeon->isTournamentDungeon() ||
        dungeon->isSAODungeon()) {
        if (dimension_mode == 1) {
            return FinishSuccessfulDungeonStart(
                dungeon, user, dimension_mode);
        }
        const int item_id = dungeon->required_item_.item_id;
        if (item_id != -1 &&
            dungeon->required_item_.delete_after_start == 1u) {
            const int result = DeleteRequiredItem(
                user,
                item_id,
                dungeon->required_item_.item_count,
                dungeon->get_index() == 1500);
            if (result != 0) {
                return result;
            }
        }
    }

    if (!dungeon->event_dungeon_) {
        // DNF12 has one unflagged Species dungeon whose event ticket is an
        // alternative to its ordinary ticket.  Tower-of-Despair owns a
        // separate repeat-entry transaction; ancient/tournament/SAO and
        // TimeSpiral have already consumed their own admission item above.
        const bool uses_unflagged_event_required_item =
            dungeon->getEventRequiredItem().item_id != -1 &&
            !dungeon->isTowerOfDespairDungeon() &&
            !dungeon->ancient_dungeon_ &&
            !dungeon->isTournamentDungeon() && !dungeon->isSAODungeon() &&
            !time_spiral::IsDungeon(dungeon->get_index());
        if (uses_unflagged_event_required_item && dimension_mode != 1) {
            const int result =
                ConsumeEventOrOrdinaryRequiredItem(dungeon, user);
            if (result != 0) {
                return result;
            }
        }
        if (dungeon->village_attack_revenge_dungeon_) {
            const int revenge_count = user->GetCurRevengeDungeonCount();
            if (revenge_count == 0 ||
                dungeon->revenge_dungeon_entry_limit_ < revenge_count) {
                user->SetCurRevengeDungeonCount(0);
                return 17;
            }
            user->DecreaseRevengeDungeonTicket();
            user->VillageAttack_DBUpdate();
        }
        return FinishSuccessfulDungeonStart(dungeon, user, dimension_mode);
    }

    if (dungeon->IsOpenScheduleDungeon() != 1) {
        return 21;
    }
    const int event_item_id = dungeon->additional_required_item_.item_id;
    const int ordinary_item_id = dungeon->required_item_.item_id;
    if ((event_item_id == -1 && ordinary_item_id == -1) ||
        (event_item_id != -1 &&
         dungeon->additional_required_item_.delete_after_start != 1u) ||
        (ordinary_item_id != -1 &&
         dungeon->required_item_.delete_after_start != 1u)) {
        return FinishSuccessfulDungeonStart(dungeon, user, dimension_mode);
    }

    int result = 17;
    if (event_item_id != -1) {
        result = do_after_dungeon_start_checkndelete_item(
            dungeon->additional_required_item_, user);
        if (result == 0) {
            user->SetDeleteEventDungeonInvitation(true);
            return FinishSuccessfulDungeonStart(
                dungeon, user, dimension_mode);
        }
    }
    if (ordinary_item_id != -1) {
        result = do_after_dungeon_start_checkndelete_item(
            dungeon->required_item_, user);
        if (result == 0) {
            user->SetDeleteEventDungeonInvitation(true);
            return FinishSuccessfulDungeonStart(
                dungeon, user, dimension_mode);
        }
    }
    return result;
}

// IDA_EA: 0x85A0756
// IDA_NAME: _ZN6CParty40do_after_dungeon_start_checkndelete_itemERK12RequiredItemP5CUser
// DEMANGLED: CParty::do_after_dungeon_start_checkndelete_item(RequiredItem const&,CUser *)
int CParty::do_after_dungeon_start_checkndelete_item(const RequiredItem& item,
                                                      CUser* user) {
    return DeleteRequiredItem(user, item.item_id, item.item_count, false);
}
