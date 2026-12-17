#include "old_data/PVF/event/return_user_reward_event_script.h"

#include <string>
#include <vector>

#include "common/config.h"
#include "old_data/PVF/common/datamanager/rdar_script.h"

namespace return_user_reward {
namespace {

enum { kMaximumTokenCount = 64 };

struct ScriptToken {
    ScriptToken() : type(DNF_TOK_ERROR), integer(0), text() {}

    DNFLEX_TOKEN type;
    int integer;
    std::string text;
};

class RdarUnloadGuard {
public:
    RdarUnloadGuard() {}
    ~RdarUnloadGuard() { unloadRDARScriptFile(); }

private:
    RdarUnloadGuard(const RdarUnloadGuard&);
    RdarUnloadGuard& operator=(const RdarUnloadGuard&);
};

bool IsIntegerToken(DNFLEX_TOKEN token) {
    return token == DNF_TOK_DECIMAL || token == DNF_TOK_HEXADECIMAL;
}

bool ReadAllTokens(std::vector<ScriptToken>* output) {
    if (!output) return false;
    std::vector<ScriptToken> candidate;
    for (int count = 0; count < kMaximumTokenCount; ++count) {
        ScriptToken token;
        float float_value = 0.0f;
        token.type = ScanAll(&token.integer, &float_value, &token.text);
        if (token.type == DNF_TOK_EOF) {
            output->swap(candidate);
            return true;
        }
        if (!IsIntegerToken(token.type) && token.type != DNF_TOK_TYPE) {
            return false;
        }
        candidate.push_back(token);
    }
    return false;
}

class TokenCursor {
public:
    explicit TokenCursor(const std::vector<ScriptToken>& tokens)
        : tokens_(tokens), index_(0u) {}

    bool AtEnd() const { return index_ == tokens_.size(); }

    bool TakeType(const char* expected) {
        if (index_ >= tokens_.size() ||
            tokens_[index_].type != DNF_TOK_TYPE ||
            tokens_[index_].text != expected) {
            return false;
        }
        ++index_;
        return true;
    }

    bool TakePositive(uint32_t* value) {
        if (!value || index_ >= tokens_.size() ||
            !IsIntegerToken(tokens_[index_].type) ||
            tokens_[index_].integer <= 0) {
            return false;
        }
        *value = static_cast<uint32_t>(tokens_[index_].integer);
        ++index_;
        return true;
    }

private:
    const std::vector<ScriptToken>& tokens_;
    size_t index_;

    TokenCursor(const TokenCursor&);
    TokenCursor& operator=(const TokenCursor&);
};

bool ParseConfig(const std::vector<ScriptToken>& tokens,
                 ReturnUserRewardEventConfig* output) {
    if (!output) return false;
    TokenCursor cursor(tokens);
    ReturnUserRewardEventConfig candidate;

    if (!cursor.TakeType("[return reward]") ||
        !cursor.TakePositive(&candidate.inactive_days) ||
        !cursor.TakePositive(&candidate.return_reward_item_id) ||
        !cursor.TakePositive(&candidate.return_reward_item_count) ||
        !cursor.TakeType("[/return reward]") ||
        !cursor.TakeType("[newbie regdate]") ||
        !cursor.TakePositive(&candidate.newbie_registration_date) ||
        !cursor.TakeType("[newbie reward]") ||
        !cursor.TakePositive(&candidate.newbie_reward_item_id) ||
        !cursor.TakePositive(&candidate.newbie_reward_item_count) ||
        !cursor.AtEnd() || !candidate.isValid()) {
        return false;
    }

    *output = candidate;
    return true;
}

}  // namespace

ReturnUserRewardEventConfig::ReturnUserRewardEventConfig() {
    clear();
}

void ReturnUserRewardEventConfig::clear() {
    inactive_days = 0u;
    return_reward_item_id = 0u;
    return_reward_item_count = 0u;
    newbie_registration_date = 0u;
    newbie_reward_item_id = 0u;
    newbie_reward_item_count = 0u;
}

bool ReturnUserRewardEventConfig::isValid() const {
    // YYYYMMDD is kept numeric by the target script.  Bound only the shape;
    // calendar validation belongs to the event scheduler that consumes it.
    return inactive_days > 0u && inactive_days <= 3650u &&
           return_reward_item_id > 0u && return_reward_item_count > 0u &&
           return_reward_item_count <= static_cast<uint32_t>(
               oldsrv::config::kReturnUserRewardItemCountMaximum) &&
           newbie_registration_date >= 19000101u &&
           newbie_registration_date <= 29991231u &&
           newbie_reward_item_id > 0u && newbie_reward_item_count > 0u &&
           newbie_reward_item_count <= static_cast<uint32_t>(
               oldsrv::config::kReturnUserRewardItemCountMaximum);
}

bool ImportReturnUserRewardEventConfig(
    const char* directory,
    const char* filename,
    ReturnUserRewardEventConfig* output) {
    if (!filename || !output ||
        loadRDARScriptFile(directory ? directory : "", filename) != 1) {
        return false;
    }
    RdarUnloadGuard unload;
    std::vector<ScriptToken> tokens;
    return ReadAllTokens(&tokens) && ParseConfig(tokens, output);
}

}  // namespace return_user_reward
