#ifndef OLDSRV_SPECIAL_QUEST_STATUS_H_
#define OLDSRV_SPECIAL_QUEST_STATUS_H_
#include "old_game/progression/quest/special_quest_status_policy.h"
class CUser;
namespace special_quest_status {
// Startup parser only; the opening tag has already been consumed.
bool ParseBlock(std::vector<RewardRow>* rows);
bool CommitParsedQuest(int quest_id, int quest_grade, const std::vector<RewardRow>& rows);
bool HasReward(int quest_id);
enum CollectionResult { kNotReady, kReady, kFailed };
// Uses only the authoritative ready quest cache and registered catalog.
// kNotReady publishes an empty list; kFailed preserves the caller's list.
CollectionResult CollectCompletedRewardQuestIds(const CUser* user, std::vector<int>* ids);
// Checked self-only native USERINFO mode1 submission; not a network ACK.
bool RefreshCompletedRewardQuestInfo(CUser* user);
// Runs only after the authoritative quest section is published ready.
void OnQuestCacheReady(CUser* user);
// Nine client seal endpoints; not the fourteen DK time-piece quest list.
int CompletedSealNodes(const CUser* user);
}  // namespace special_quest_status
#endif
