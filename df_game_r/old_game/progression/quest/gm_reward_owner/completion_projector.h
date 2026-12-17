#ifndef CN12_GM_COMPLETION_PROJECTOR_H_
#define CN12_GM_COMPLETION_PROJECTOR_H_

#include "old_game/progression/quest/gm_reward_owner/reward_owner.h"

class CUser;

namespace gm_reward_owner {

// This hash is the server policy, never an instruction supplied by a caller.
// Changing a sealed v1/v2 reward intent into v3 changes its immutable bytes.
bool CompletionOnlyRuleHash(Digest&);
bool IsCompletionOnlyRuleHash(const Digest&);

struct CompletionRule {
  uint32_t node_id;
  uint8_t node_kind;
  uint8_t scope;
  bool repeatable;
  bool urgent;
  uint32_t character_level;
  uint32_t minimum_level;
  uint8_t local_hour;
  Bytes completion_time;
  std::vector<uint32_t> account_collisions;
  CompletionRule();
};

// Main thread metadata capture only. Reward type (including career changes),
// items, materials, EXP, skills, titles, GUID and normal quest_reward are never
// consulted. The caller retains its native applicability/Ahead/Anti checks.
Result CaptureCompletionRule(CUser*, const Identity&, uint16_t node, CompletionRule&);
bool EncodeCompletionRule(const CompletionRule&, Bytes&);
bool DecodeCompletionRule(const Bytes&, CompletionRule&);
std::string CompletionOnlyPeriod(const Digest& job, bool repeatable);

// Exactly one authority: character3, achievement9, or account10. The complete
// persisted expected row is required; no live/default snapshot substitution.
Result ProjectCompletionOnly(const Identity&,
                             const CompletionRule&,
                             const std::vector<Cell>& expected,
                             DomainIntent&);
bool ValidateCompletionOnlyIntent(const Intent&);

} // namespace gm_reward_owner
#endif
