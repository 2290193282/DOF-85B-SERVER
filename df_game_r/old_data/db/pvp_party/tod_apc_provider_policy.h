#ifndef OLDSRV_OLD_DATA_DB_PVP_PARTY_TOD_APC_PROVIDER_POLICY_H_
#define OLDSRV_OLD_DATA_DB_PVP_PARTY_TOD_APC_PROVIDER_POLICY_H_

#include <climits>
#include <cstddef>
#include <cstring>

#include "old_game/dungeon/instance/sending_apc_info_runtime.h"

// Local-server snapshot policy, not a recovered official election algorithm.
// No SQL, role mutation, persistence, or publication here.
namespace tod_apc_provider {

enum {
    kProfileCount = 10
};

// Preset resource owner supplies this read-only, all-or-nothing builder.
// It must not query/create player characters or persist the mirror roster.
bool BuildPresetSnapshot(_APCInfo out[kProfileCount]);


inline bool IsCharacterId(uint32_t value) {
    return value != 0u && value <= static_cast<uint32_t>(INT_MAX);
}


inline bool FitsString(const char* value, std::size_t capacity,
                       bool allow_empty) {
    return value && capacity && (allow_empty || value[0] != 0) &&
           std::memchr(value, 0, capacity) != 0;
}


class Snapshot {
public:

    Snapshot() : count_(0u) {
        std::memset(entries_, 0, sizeof(entries_));
    }


    bool Contains(uint32_t character) const {
        for (std::size_t index = 0u; index < count_; ++index) {
            if (entries_[index].user_charac_no == character) return true;
        }
        return false;
    }


    bool Append(const _APCInfo& profile) {
        if (count_ >= kProfileCount ||
            !tower_of_despair::IsValidAPCProfile(profile) ||
            Contains(profile.user_charac_no)) return false;
        entries_[count_++] = profile;
        return true;
    }


    bool Ready() const {
        return count_ == kProfileCount;
    }


    std::size_t Count() const {
        return count_;
    }


    const _APCInfo* Data() const {
        return Ready() ? entries_ : 0;
    }

private:
    _APCInfo entries_[kProfileCount];
    std::size_t count_;
};

static_assert(sizeof(_APCInfo) == 0xC0u,
              "TOD provider must preserve the current CN profile ABI");

}  // namespace tod_apc_provider

#endif
