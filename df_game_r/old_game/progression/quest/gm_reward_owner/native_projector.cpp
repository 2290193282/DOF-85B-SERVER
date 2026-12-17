#include "old_game/progression/quest/gm_reward_owner/native_projector.h"

#include "common/manager/data_manager.h"
#include "common/types/compressed_blob.h"
#include "old_game/player/core/cuser.h"
#include "old_game/progression/quest/quest_reward_selection_policy.h"
#include "old_game/progression/quest/quest_runtime.h"

#include <cstring>
#include <limits>

namespace gm_reward_owner {
namespace {

bool AddReward(const RewardItemInfo& reward, uint32_t multiplier,
               int32_t gold_quote, OrdinaryQuote& quote) {
    if (reward.item_id < 0 || reward.item_count < 0 || !multiplier || gold_quote < 0) return false;
    const uint64_t count = static_cast<uint64_t>(reward.item_count) * multiplier;
    if (!reward.item_id) {
        const uint64_t gold = static_cast<uint64_t>(gold_quote) * multiplier;
        if (gold > std::numeric_limits<uint64_t>::max() - quote.gold) return false;
        quote.gold += gold;
    } else {
        // Every native mail chunk must fit its integer ABI; splitting huge
        // stack counts belongs to the audited prototype/mail projector.
        if (!count || count > 0x7fffffffu) return false;
        const ItemEntitlement item = {static_cast<uint32_t>(reward.item_id), count};
        quote.items.push_back(item);
    }
    return true;
}

}  // namespace

OrdinaryQuote::OrdinaryQuote() : basic(), gold(0u), raw_selection(-1), items() {}


Result QuoteOrdinary(CUser* user, uint16_t quest_id, uint32_t multiplier,
                     bool explicit_choice, int visible_selection, bool allow_none, OrdinaryQuote& out) {
    out = OrdinaryQuote();
    Quest* quest = user && G_CDataManager() ? G_CDataManager()->find_quest(quest_id) : 0;
    if (!quest || !multiplier || multiplier > 0x7fffffffu || !gm_quest_reward::QuoteBasic(user, quest_id, &out.basic)) return kInvalid;
    if (quest->account_quest || quest->quest_grade == 7 || quest->reward_type != 0) return kUnsupported;
    if (out.basic.experience < 0 || out.basic.gold < 0 || out.basic.quest_points < 0 || out.basic.quest_pieces < 0) return kInvalid;
    const std::vector<RewardItemInfo>* rewards = CUser::getUserQuestRewardItem(quest, user);
    if (!rewards) return kInvalid;
    for (size_t i = 0; i < rewards->size(); ++i) {
        const RewardItemInfo& reward = (*rewards)[i];
        if (quest_reward_selection::MatchesCharacter(reward.item_type, reward.period,
                user->get_charac_job(), user->getCurCharFirstGrowType()) && !AddReward(reward, multiplier, out.basic.gold, out)) return kInvalid;
    }
    size_t choices = 0u;
    for (size_t i = 0; i < quest->light_reward_items.size(); ++i) {
        const RewardItemInfo& reward = quest->light_reward_items[i];
        if (quest_reward_selection::MatchesCharacter(reward.item_type, reward.period,
            user->get_charac_job(), user->getCurCharFirstGrowType())) ++choices;
    }
    if (choices) {
        if (!explicit_choice) return kInvalid;
        if (visible_selection == -1 || visible_selection == 0xffff) {
            if (!allow_none) return kInvalid;
        } else {
            const int raw = quest->ConvertRewardSelectIndex(user, visible_selection);
            if (raw < 0 || static_cast<size_t>(raw) >= quest->light_reward_items.size()) return kInvalid;
            const RewardItemInfo& selected = quest->light_reward_items[raw];
            if (!quest_reward_selection::MatchesCharacter(selected.item_type, selected.period,
                    user->get_charac_job(), user->getCurCharFirstGrowType()) || !AddReward(selected, multiplier, out.basic.gold, out)) return kInvalid;
            out.raw_selection = raw;
        }
    } else if (explicit_choice && visible_selection != -1 && visible_selection != 0xffff) return kInvalid;
    return kReady;  // nonzero EXP must be attached through the v2 EXP owner
}


Result ProjectCharacterQuest(const std::vector<Cell>& expected, uint32_t quest,
                             bool repeatable, bool urgent, DomainIntent& out) {
    if (!quest || quest >= 30000u || expected.size() != 43u || expected[0].kind != kBinary ||
        expected[42].kind != kBinary || expected[0].binary.size() < 4u || expected[42].binary.size() != 40u) return kInvalid;
    for (size_t i = 1u; i < 42u; ++i) if (expected[i].kind != kUnsigned || expected[i].number > 0xffffffffu) return kInvalid;
    Bytes clear(30000u); unsigned int raw_size = clear.size();
    if (uncompress_zip(reinterpret_cast<char*>(&clear[0]), raw_size,
            reinterpret_cast<const char*>(&expected[0].binary[0]), expected[0].binary.size()) != 1 || raw_size != clear.size()) return kInvalid;
    if (!repeatable && clear[quest]) return kHistoricalUnconfirmed;
    DomainIntent value; value.domain = kCharacterQuest; value.expected = expected; value.desired = expected;
    if (!repeatable) clear[quest] = 1u;
    Bytes compressed(36012u); unsigned int compressed_size = compressed.size();
    if (compress_zip(reinterpret_cast<char*>(&compressed[0]), compressed_size,
            reinterpret_cast<const char*>(&clear[0]), clear.size()) != 1 || !compressed_size || compressed_size > compressed.size()) return kInvalid;
    compressed.resize(compressed_size); value.desired[0] = Cell::Binary(compressed);
    for (size_t i = 1u; i < 41u; i += 2u) if (value.desired[i].number == quest) {
        value.desired[i] = Cell::Unsigned(0u); value.desired[i + 1u] = Cell::Unsigned(0u);
    }
    if (urgent && value.desired[41].number == quest) value.desired[41] = Cell::Unsigned(0xffffffffu);
    out = value; return kReady;
}


bool CaptureSession(CUser* user, uint64_t authenticated_uid, uint64_t epoch, Identity& out) {
    if (!user || user->get_acc_id() <= 0 || user->getCurCharacNo() <= 0) return false;
    Identity value; value.authenticated_uid = authenticated_uid; value.member_id = user->get_acc_id();
    value.character_no = user->getCurCharacNo(); value.server_group = user->GetServerGroup();
    value.routing_user = user->GetUID(); value.session_increment = user->GetIncreID();
    value.character_unique = user->get_unique_id(); value.character_epoch = epoch;
    if (!ValidIdentity(value)) return false;
    out = value; return true;
}


bool MatchesLiveSession(CUser* user, uint64_t authenticated_uid, uint64_t epoch, const Identity& expected) {
    Identity current;
    return CaptureSession(user, authenticated_uid, epoch, current) && SameSession(current, expected);
}

}  // namespace gm_reward_owner
