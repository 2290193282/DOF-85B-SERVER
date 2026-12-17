#ifndef OLDSRV_OLD_GAME_PROGRESSION_CAREER_EXPERT_JOB_RUNTIME_H_
#define OLDSRV_OLD_GAME_PROGRESSION_CAREER_EXPERT_JOB_RUNTIME_H_

#include <stdint.h>

class CUser;
class PacketBuf;
class SkillSlot;
struct UserQuest;

namespace expert_job {

// Detached expert-job experience projection used by compound-item and other
// transaction owners.  All heap-backed snapshots and packets are prepared
// before the owner commits.  No field is added to CExpertJob, CUser,
// SkillSlot, or CCharacExpertJob.
struct PreparedExpertJobExpChange {
    PreparedExpertJobExpChange();
    ~PreparedExpertJobExpChange();

    void Reset();

    CUser* owner;
    SkillSlot* expected_skill_slot;
    SkillSlot* desired_skill_slot;
    UserQuest* expected_quest;
    PacketBuf* expert_job_info_notification;
    PacketBuf* skill_info_notification;
    PacketBuf* combo_skill_notification;
    PacketBuf* quest_info_notification;
    PacketBuf* basic_info_notification;

    int expected_account_id;
    int expected_character_number;
    int expected_unique_id;
    int expected_user_state;
    int expected_character_level;
    int expected_character_job;
    int expected_skill_tree_index;
    int expert_job_type;
    int initial_expert_job_exp;
    int final_expert_job_exp;
    int initial_expert_job_level;
    int final_expert_job_level;
    int expected_expert_job_giveup_count;
    int expected_disjoint_machine_endurance;
    int expected_disjoint_machine_grade;
    int expected_combo_skill_set;
    int desired_combo_skill_set;
    uint8_t expected_recipe_flags[30];
    uint8_t desired_recipe_flags[30];

    bool level_up;
    bool experience_changed;
    bool recipe_changed;
    bool expert_job_info_required;
    bool has_change;
    bool prepared;
    bool verified;
    bool committed;
    bool expert_job_info_published;
    bool notifications_published;

private:
    PreparedExpertJobExpChange(const PreparedExpertJobExpChange&);
    PreparedExpertJobExpChange& operator=(
        const PreparedExpertJobExpChange&);
};

// requested_expert_job_exp is the absolute target used by the recovered
// IncreaseExpertJobExp ABI, not an experience delta.
bool PrepareExpertJobExpChange(
    CUser* user,
    int requested_expert_job_exp,
    PreparedExpertJobExpChange& plan);
bool PrepareExpertJobExpChange(
    CUser* user,
    int requested_expert_job_exp,
    bool require_expert_job_info,
    PreparedExpertJobExpChange& plan);

// Rebuilds every packet projection and checks the exact live snapshots.  A
// transaction owner calls this immediately before committing its own state.
bool VerifyExpertJobExpChange(
    CUser* user,
    PreparedExpertJobExpChange& plan);

// Allocation-free final live-state check for owners that prepared and verified
// every possible result before making an RNG decision.  Commit repeats it.
bool CanCommitExpertJobExpChange(
    CUser* user,
    const PreparedExpertJobExpChange& plan);

// Requires a successful VerifyExpertJobExpChange and rechecks the fixed live
// snapshots without allocation.  Successful work is assignment/memcpy/alter
// only, so it can be composed immediately after an inventory owner commits.
bool CommitExpertJobExpChange(
    CUser* user,
    PreparedExpertJobExpChange& plan);

// The split publishers let a command owner enforce CMD response -> NOTI205 ->
// ancillary notifications.  Both consume only packets created by Prepare.
bool PublishPreparedExpertJobInfo(
    CUser* user,
    PreparedExpertJobExpChange& plan);
bool PublishPreparedExpertJobNotifications(
    CUser* user,
    PreparedExpertJobExpChange& plan);
bool PublishExpertJobExpChange(
    CUser* user,
    PreparedExpertJobExpChange& plan);

}  // namespace expert_job

#endif  // OLDSRV_OLD_GAME_PROGRESSION_CAREER_EXPERT_JOB_RUNTIME_H_
