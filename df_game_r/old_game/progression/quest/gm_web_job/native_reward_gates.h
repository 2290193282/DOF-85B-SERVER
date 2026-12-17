#ifndef CN12_GM_WEB_NATIVE_REWARD_GATES_H_
#define CN12_GM_WEB_NATIVE_REWARD_GATES_H_

#include "old_data/db/character/gm_reward_owner/achievement_consumer.h"
#include "old_data/db/character/gm_reward_owner/account_quest_consumer.h"

#include <map>
#include <string>

namespace gm_web_job_guid { class GuidReservationAuthority; }

namespace gm_web_job {

class NativeHooks;

// The schema mapping must come from verified native DB_HANDLE_2 topology.
// It is not a browser field and no absent group receives a default alias.
class NativeRewardGates : public gm_achievement_db::Gate,
                          public gm_account_quest_db::Gate {
public:
  explicit NativeRewardGates(const std::map<int, std::string>& verified_db2_schemas);
  bool Bind(NativeHooks&, const gm_web_job_guid::GuidReservationAuthority&);
  virtual bool Authorize(const gm_reward_owner::Identity&,
                         const gm_reward_owner::Digest& job,
                         const gm_reward_owner::Digest& plan,
                         bool recovery) const;
  virtual bool PreflightNativeMail(const gm_reward_owner::Identity&,
                                   const gm_reward_owner::Bytes& exact_request) const;
  virtual bool AuthorizeGuid(const gm_reward_owner::Identity&,
                            const gm_reward_owner::Digest& business_key,
                            const gm_reward_owner::Digest& item_rule_hash,
                            const gm_reward_owner::Bytes& raw10) const;
  virtual bool DatabaseBound(const std::string& actual_schema, int actual_group) const;
  virtual bool NativeMutationAndCacheGatesInstalled() const;
  virtual bool CharacterRewardOwnersReady(const gm_reward_owner::Intent&) const;

private:
  const std::map<int, std::string> verified_db2_schemas_;
  const bool topology_valid_;
  NativeHooks* hooks_;
  const gm_web_job_guid::GuidReservationAuthority* guid_;
};

} // namespace gm_web_job
#endif
