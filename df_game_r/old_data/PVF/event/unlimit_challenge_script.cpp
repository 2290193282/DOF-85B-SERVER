#include "old_data/PVF/event/unlimit_challenge_script.h"

#include "common/config.h"
#include "old_data/PVF/common/rdar_script.h"
#include "old_data/PVF/common/strict_rdar_reader.h"

#include <algorithm>
#include <cstdio>
#include <set>
#include <utility>
#include <vector>


namespace {

struct UnlimitRewardRow {
    int level;
    int job;
    int item_id;
    int item_count;
    int avatar_select;

    bool operator==(const UnlimitRewardRow& rhs) const {
        return level == rhs.level && job == rhs.job &&
               item_id == rhs.item_id && item_count == rhs.item_count &&
               avatar_select == rhs.avatar_select;
    }
};

int RejectUnlimitChallenge(const char* filename,
                           const std::string& section,
                           const char* reason) {
    std::fprintf(stderr,
                 "[PVF][UnlimitChallenge] import rejected file=%s "
                 "section=%s reason=%s line=%d token-kind=%d token=%s\n",
                 filename ? filename : "<null>",
                 section.empty() ? "<none>" : section.c_str(),
                 reason ? reason : "invalid-script",
                 g_dnfLex.getLastLineNo(),
                 static_cast<int>(g_dnfLex.getLastToken()),
                 g_dnfLex.getLastTokenDataAsString().c_str());
    std::fflush(stderr);
    return 0;
}

bool IsClosingTag(const strict_rdar::Token& token,
                  const std::string& opening_tag) {
    return token.type == DNF_TOK_TYPE && opening_tag.size() > 2u &&
           token.text == "[/" + opening_tag.substr(1);
}

int GetUnlimitRewardJob(const std::string& tag) {
    static const char* const kJobTags[8] = {
        "[swordman]", "[fighter]", "[gunner]", "[mage]",
        "[priest]", "[atgunner]", "[thief]", "[atfighter]",
    };
    for (int job = 0; job < 8; ++job) {
        if (tag == kJobTags[job]) {
            return job;
        }
    }
    return -1;
}

bool IsDeclaredLevel(const std::vector<int>& levels, int level) {
    return std::find(levels.begin(), levels.end(), level) != levels.end();
}

bool ParseUnlimitRewardSection(
    const char* filename,
    const std::string& opening_tag,
    const std::vector<int>& levels,
    bool server_section,
    stUnlimitChallengeInfo* candidate,
    std::vector<UnlimitRewardRow>* rows) {
    std::set<int> seen_jobs;
    while (true) {
        const strict_rdar::Token job_token = strict_rdar::ReadToken();
        if (IsClosingTag(job_token, opening_tag)) {
            return !seen_jobs.empty();
        }
        const int job = job_token.type == DNF_TOK_TYPE
                            ? GetUnlimitRewardJob(job_token.text)
                            : -1;
        if (job < 0 ||
            job >= oldsrv::config::kLevelRewardTableJobCount ||
            !seen_jobs.insert(job).second) {
            RejectUnlimitChallenge(filename, opening_tag,
                                   "invalid-or-duplicate-job");
            return false;
        }

        while (true) {
            const strict_rdar::Token level_token = strict_rdar::ReadToken();
            if (IsClosingTag(level_token, job_token.text)) {
                break;
            }
            if (!strict_rdar::IsInteger(level_token)) {
                RejectUnlimitChallenge(filename, job_token.text,
                                       "reward-level-needs-integer");
                return false;
            }
            const int level = level_token.integer_value;
            int item_id = 0;
            int item_count = 0;
            int avatar_select = 0;
            if (!strict_rdar::ReadInteger(&item_id) ||
                !strict_rdar::ReadInteger(&item_count) ||
                !strict_rdar::ReadInteger(&avatar_select) ||
                !IsDeclaredLevel(levels, level) || item_id < 0 ||
                item_count <= 0 || avatar_select < 0 ||
                avatar_select > 0xffff) {
                RejectUnlimitChallenge(filename, job_token.text,
                                       "invalid-reward-row");
                return false;
            }

            const UnlimitRewardRow row = {
                level, job, item_id, item_count, avatar_select};
            rows->push_back(row);
            if (server_section) {
                stUnlimitChallengeRewardInfo reward;
                reward.level = static_cast<uint16_t>(level);
                reward.job = static_cast<uint8_t>(job);
                reward.reserved_03 = 0u;
                reward.item_id = item_id;
                reward.item_count = item_count;
                reward.avatar_select = avatar_select;
                candidate->server_rewards.push_back(reward);
            } else {
                stUnlimitChallengeKey key;
                key.level = static_cast<uint16_t>(level);
                key.job = static_cast<uint8_t>(job);
                key.reserved_03 = 0u;
                stUnlimitChallengeItem item;
                item.item_id = item_id;
                item.item_count = item_count;
                item.avatar_select = avatar_select;
                candidate->client_rewards.insert(std::make_pair(key, item));
            }
        }
    }
}

bool ParseUnlimitMessageSection(const char* filename,
                                const std::vector<int>& levels,
                                stUnlimitChallengeInfo* candidate) {
    std::set<int> seen_levels;
    const std::string opening_tag("[message]");
    while (true) {
        const strict_rdar::Token level_token = strict_rdar::ReadToken();
        if (IsClosingTag(level_token, opening_tag)) {
            return seen_levels.size() == levels.size();
        }
        std::string server_message;
        std::string client_message;
        if (!strict_rdar::IsInteger(level_token) ||
            !strict_rdar::ReadString(&server_message) ||
            !strict_rdar::ReadString(&client_message) ||
            !IsDeclaredLevel(levels, level_token.integer_value) ||
            !seen_levels.insert(level_token.integer_value).second ||
            server_message.empty() || client_message.empty()) {
            RejectUnlimitChallenge(filename, opening_tag,
                                   "invalid-message-row");
            return false;
        }
        stUnlimitChallengeMessageInfo message;
        message.level = static_cast<uint16_t>(level_token.integer_value);
        message.reserved_02 = 0u;
        message.server_message = server_message;
        message.client_message = client_message;
        candidate->messages.push_back(message);
    }
}

}  // namespace


// IDA_EA: 0x891B454
// IDA_NAME: _ZNK21stUnlimitChallengeKeyltERKS_
// DEMANGLED: stUnlimitChallengeKey::operator<(stUnlimitChallengeKey const&)const
bool stUnlimitChallengeKey::operator<(
    const stUnlimitChallengeKey& rhs) const {
    if (level < rhs.level) {
        return true;
    }
    if (level == rhs.level) {
        return job < rhs.job;
    }
    return false;
}

// IDA_EA: 0x891C84A
// IDA_NAME: _ZN29stUnlimitChallengeMessageInfoC2Ev
// DEMANGLED: stUnlimitChallengeMessageInfo::stUnlimitChallengeMessageInfo(void)
stUnlimitChallengeMessageInfo::stUnlimitChallengeMessageInfo() {}

// IDA_EA: 0x892BFA6
// IDA_NAME: _ZN29stUnlimitChallengeMessageInfoC2ERKS_
// DEMANGLED: stUnlimitChallengeMessageInfo::stUnlimitChallengeMessageInfo(stUnlimitChallengeMessageInfo const&)
stUnlimitChallengeMessageInfo::stUnlimitChallengeMessageInfo(
    const stUnlimitChallengeMessageInfo& rhs)
    : level(rhs.level),
      server_message(rhs.server_message),
      client_message(rhs.client_message) {}

// IDA_EA: 0x83E6154
// IDA_NAME: _ZN29stUnlimitChallengeMessageInfoD2Ev
// DEMANGLED: stUnlimitChallengeMessageInfo::~stUnlimitChallengeMessageInfo()
stUnlimitChallengeMessageInfo::~stUnlimitChallengeMessageInfo() {}

// IDA_EA: 0x892C070
// IDA_NAME: _ZN29stUnlimitChallengeMessageInfoaSERKS_
// DEMANGLED: stUnlimitChallengeMessageInfo::operator=(stUnlimitChallengeMessageInfo const&)
stUnlimitChallengeMessageInfo&
stUnlimitChallengeMessageInfo::operator=(
    const stUnlimitChallengeMessageInfo& rhs) {
    level = rhs.level;
    server_message = rhs.server_message;
    client_message = rhs.client_message;
    return *this;
}

// IDA_EA: 0x837C53C
// IDA_NAME: _ZN22stUnlimitChallengeInfoC2Ev
// DEMANGLED: stUnlimitChallengeInfo::stUnlimitChallengeInfo(void)
stUnlimitChallengeInfo::stUnlimitChallengeInfo() {}

// IDA_EA: 0x837C5FA
// IDA_NAME: _ZN22stUnlimitChallengeInfoD2Ev
// DEMANGLED: stUnlimitChallengeInfo::~stUnlimitChallengeInfo()
stUnlimitChallengeInfo::~stUnlimitChallengeInfo() {}

// IDA_EA: 0x890BC63
// IDA_NAME: _Z28importUnlimitChallengeScriptPKcP22stUnlimitChallengeInfo
// DEMANGLED: importUnlimitChallengeScript(char const*,stUnlimitChallengeInfo *)
int importUnlimitChallengeScript(const char* filename,
                                 stUnlimitChallengeInfo* info) {
    if (!filename || !info || !loadRDARScriptFile("", filename)) {
        return 0;
    }

    stUnlimitChallengeInfo candidate;
    candidate.enabled = 0u;
    candidate.reserved_01 = 0u;
    candidate.reserved_02 = 0u;
    candidate.reserved_03 = 0u;
    bool saw_onoff = false;
    bool saw_server_ids = false;
    bool saw_levels = false;
    bool saw_server_rewards = false;
    bool saw_client_rewards = false;
    bool saw_messages = false;
    std::vector<UnlimitRewardRow> server_rows;
    std::vector<UnlimitRewardRow> client_rows;

    while (true) {
        const strict_rdar::Token token = strict_rdar::ReadToken();
        if (token.type == DNF_TOK_EOF) {
            break;
        }
        if (token.type != DNF_TOK_TYPE ||
            (token.text.size() > 2u && token.text[1] == '/')) {
            return RejectUnlimitChallenge(
                filename, token.text, "expected-top-level-tag");
        }

        if (token.text == "[onoff]") {
            int enabled = 0;
            if (saw_onoff || !strict_rdar::ReadInteger(&enabled) ||
                (enabled != 0 && enabled != 1)) {
                return RejectUnlimitChallenge(
                    filename, token.text, "invalid-onoff");
            }
            candidate.enabled = static_cast<uint8_t>(enabled);
            saw_onoff = true;
        } else if (token.text == "[server_id]") {
            if (saw_server_ids) {
                return RejectUnlimitChallenge(
                    filename, token.text, "duplicate-server-id-section");
            }
            std::set<int> unique_ids;
            while (true) {
                const strict_rdar::Token value = strict_rdar::ReadToken();
                if (IsClosingTag(value, token.text)) {
                    break;
                }
                if (!strict_rdar::IsInteger(value) ||
                    value.integer_value < 0 ||
                    !unique_ids.insert(value.integer_value).second) {
                    return RejectUnlimitChallenge(
                        filename, token.text, "invalid-server-id");
                }
                candidate.server_ids.push_back(value.integer_value);
            }
            if (candidate.server_ids.empty()) {
                return RejectUnlimitChallenge(
                    filename, token.text, "empty-server-id-section");
            }
            saw_server_ids = true;
        } else if (token.text == "[level]") {
            if (saw_levels) {
                return RejectUnlimitChallenge(
                    filename, token.text, "duplicate-level-section");
            }
            int previous_level = 0;
            while (true) {
                const strict_rdar::Token value = strict_rdar::ReadToken();
                if (IsClosingTag(value, token.text)) {
                    break;
                }
                if (!strict_rdar::IsInteger(value) ||
                    value.integer_value <= previous_level ||
                    value.integer_value >
                        oldsrv::config::kCharacterLevelMaximum ||
                    candidate.levels.size() >= static_cast<std::size_t>(
                        oldsrv::config::kLevelRewardTableLevelCapacity)) {
                    return RejectUnlimitChallenge(
                        filename, token.text, "invalid-level");
                }
                previous_level = value.integer_value;
                candidate.levels.push_back(value.integer_value);
            }
            if (candidate.levels.empty()) {
                return RejectUnlimitChallenge(
                    filename, token.text, "empty-level-section");
            }
            saw_levels = true;
        } else if (token.text == "[reward_server]") {
            if (saw_server_rewards || !saw_levels ||
                !ParseUnlimitRewardSection(
                    filename, token.text, candidate.levels, true,
                    &candidate, &server_rows)) {
                return RejectUnlimitChallenge(
                    filename, token.text, "invalid-server-rewards");
            }
            saw_server_rewards = true;
        } else if (token.text == "[reward_client]") {
            if (saw_client_rewards || !saw_levels ||
                !ParseUnlimitRewardSection(
                    filename, token.text, candidate.levels, false,
                    &candidate, &client_rows)) {
                return RejectUnlimitChallenge(
                    filename, token.text, "invalid-client-rewards");
            }
            saw_client_rewards = true;
        } else if (token.text == "[message]") {
            if (saw_messages || !saw_levels ||
                !ParseUnlimitMessageSection(
                    filename, candidate.levels, &candidate)) {
                return RejectUnlimitChallenge(
                    filename, token.text, "invalid-messages");
            }
            saw_messages = true;
        } else {
            return RejectUnlimitChallenge(
                filename, token.text, "unknown-top-level-tag");
        }
    }

    if (!saw_onoff || !saw_server_ids || !saw_levels ||
        !saw_server_rewards || !saw_client_rewards || !saw_messages ||
        server_rows.empty() || server_rows != client_rows ||
        candidate.server_rewards.size() != server_rows.size() ||
        candidate.client_rewards.size() != client_rows.size()) {
        return RejectUnlimitChallenge(
            filename, "<eof>", "incomplete-or-mismatched-schema");
    }

    info->enabled = candidate.enabled;
    info->reserved_01 = 0u;
    info->reserved_02 = 0u;
    info->reserved_03 = 0u;
    info->server_ids.swap(candidate.server_ids);
    info->levels.swap(candidate.levels);
    info->server_rewards.swap(candidate.server_rewards);
    info->messages.swap(candidate.messages);
    info->client_rewards.swap(candidate.client_rewards);
    return 1;
}
