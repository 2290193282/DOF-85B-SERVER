#ifndef CN12_GM_WEB_JOB_REQUEST_H_
#define CN12_GM_WEB_JOB_REQUEST_H_

#include "old_game/progression/quest/gm_reward_owner/reward_owner.h"

namespace gm_web_job {
using gm_reward_owner::Bytes;
using gm_reward_owner::Digest;
using gm_reward_owner::Identity;
using gm_reward_owner::Intent;
using gm_reward_owner::Result;

enum { kRequestVersion = 1, kMaximumSelections = 512, kMaximumChoices = 512,
       kMaximumRequestBytes = 16384 };
enum Mode { kSelected = 1, kAllApplicable = 2 };
enum Closure { kNoClosure = 0, kPrerequisites = 1, kSuccessors = 2, kBoth = 3 };
enum ChoiceKind { kRewardSelection = 1, kPrerequisiteBranch = 2 };

struct Choice {
  uint16_t node_id;
  uint8_t kind;
  uint16_t group;
  // Reward: source reward-vector index (adapter raw:N), never token index or
  // current visible index. Builder validates profession, then converts to
  // visible selection for QuoteOrdinary. -1 means explicitly choosing none.
  // Prerequisite: selected outer OR branch, not a union of all branches.
  int32_t selection;
};

// The portal records only requested selectors. No snapshot, completion bits,
// caller-chosen session epoch, effect masks or authorization booleans exist.
struct Request {
  uint16_t version;
  Digest job_key;
  uint64_t authenticated_uid;
  uint32_t character_no;
  int32_t server_group;
  Digest pvf_hash;
  Digest rule_hash;
  uint8_t mode;
  uint8_t closure;
  bool include_periodic;
  std::vector<uint16_t> selected;
  std::vector<Choice> choices;
  Request();
};

bool ValidRequest(const Request&);
bool EncodeRequest(const Request&, Bytes&);
bool DecodeRequest(const Bytes&, Request&);
bool RequestHash(const Request&, Digest&);
bool SameRequestedOwner(const Request&, const Identity&);

}  // namespace gm_web_job
#endif
