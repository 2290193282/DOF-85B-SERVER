#include "old_game/progression/quest/special_quest_status.h"
#include <map>
#include <new>
#include "old_data/PVF/common/strict_rdar_reader.h"
#include "old_game/player/core/cuser.h"
#include "old_game/progression/quest/quest_state_runtime.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/network/packet/PacketEnum.h"
namespace special_quest_status {
namespace {
typedef std::map<int, std::vector<RewardRow> > Catalog;


Catalog& StatusCatalog() {
    static Catalog catalog;
    return catalog;
}


}  // namespace


bool ParseBlock(std::vector<RewardRow>* rows) {
    if (!rows) return false;
    std::vector<RewardRow> candidate;
    for (size_t count = 0; count <= static_cast<size_t>(kStatusKindCount); ++count) {
        const strict_rdar::Token name = strict_rdar::ReadToken();
        if (name.type == DNF_TOK_TYPE) {
            if (name.text != "[/special reward status]" || !ValidateRows(candidate)) return false;
            rows->swap(candidate);
            return true;
        }
        if (name.type != DNF_TOK_STRING || count == static_cast<size_t>(kStatusKindCount)) return false;
        const strict_rdar::Token operation = strict_rdar::ReadToken();
        const strict_rdar::Token amount = strict_rdar::ReadToken();
        if (operation.type != DNF_TOK_STRING || !strict_rdar::IsNumber(amount)) return false;
        RewardRow row;
        if (!TryBuildRewardRow(name.text, operation.text,
                               strict_rdar::NumberAsFloat(amount), &row)) return false;
        candidate.push_back(row);
        if (!ValidateRows(candidate)) return false;
    }
    return false;
}


bool CommitParsedQuest(int quest_id, int quest_grade, const std::vector<RewardRow>& rows) {
    if (rows.empty()) { StatusCatalog().erase(quest_id); return true; }
    if (quest_id <= 0 || quest_id > 29999 || quest_grade < 0) return false;
    if (quest_grade == 3 || quest_grade == 4 || quest_grade == 8 || !ValidateRows(rows)) return false;
    try {
        Catalog candidate = StatusCatalog();
        candidate[quest_id] = rows;
        StatusCatalog().swap(candidate);
        return true;
    } catch (const std::bad_alloc&) { return false; }
}


bool HasReward(int quest_id) {
    return StatusCatalog().find(quest_id) != StatusCatalog().end();
}


CollectionResult CollectCompletedRewardQuestIds(const CUser* user, std::vector<int>* ids) {
    if (!ids) return kFailed;
    if (!user || !user->getCurCharacR() ||
        !user->IsCharacInfoLoaded(static_cast<CACHE_SECTION>(3))) {
        ids->clear();
        return kNotReady;
    }
    const UserQuest* const quests = user->getCurCharacQuestR();
    if (!quests) return kFailed;
    try {
        std::vector<int> candidate;
        for (Catalog::const_iterator quest = StatusCatalog().begin();
             quest != StatusCatalog().end(); ++quest) {
            if (quest->first <= 0 || quest->first > 29999 ||
                !ValidateRows(quest->second)) return kFailed;
            if (quests->isClearQuest(quest->first)) candidate.push_back(quest->first);
        }
        ids->swap(candidate);
        return kReady;
    } catch (const std::bad_alloc&) {
        return kFailed;
    }
}


bool RefreshCompletedRewardQuestInfo(CUser* user) {
    if (!user || user->get_state() < 3) return false;
    std::vector<int> completed;
    if (CollectCompletedRewardQuestIds(user, &completed) != kReady || completed.empty()) return false;
    PacketGuard packet;
    const bool built =
        packet.get() && packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
        packet.put_header(ENUM_PACKETCLASS_NOTIPACKET, ENUM_NOTIPACKET_USERINFO) == 1 &&
        packet.put_byte(1) == 1 && packet.put_short(1) == 1 &&
        user->make_basic_info(packet, 1) == 1 &&
        packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
        packet.finalize(true) != 0 && packet.is_finallized() &&
        packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
    return built && user->Send(packet) == 1;
}


void OnQuestCacheReady(CUser* user) {
    (void)RefreshCompletedRewardQuestInfo(user);
}


int CompletedSealNodes(const CUser* user) {
    if (!user || !user->getCurCharacR() ||
        !user->IsCharacInfoLoaded(static_cast<CACHE_SECTION>(3))) return 0;
    const UserQuest* const quests = user->getCurCharacQuestR();
    if (!quests) return 0;
    static const int endpoints[9] = {
        13502, 13504, 13507, 12690, 12683, 12694, 12689, 13510, 13513
    };
    int completed = 0;
    for (int index = 0; index < 9; ++index)
        if (quests->isClearQuest(endpoints[index])) ++completed;
    return completed;
}



}  // namespace special_quest_status
