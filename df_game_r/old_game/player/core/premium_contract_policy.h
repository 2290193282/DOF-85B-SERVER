#ifndef OLDSRV_PREMIUM_CONTRACT_POLICY_H_
#define OLDSRV_PREMIUM_CONTRACT_POLICY_H_

namespace premium_contract {

enum {
    kGrowthContractPremiumType = 84,
    kCubeContractPremiumType = 97,
    kPersistentAccountEventId = 0
};

inline bool ShouldReplaceHydratedPremium(int current_start,
                                         int current_end,
                                         int candidate_start,
                                         int candidate_end) {
    return candidate_end > current_end ||
           (candidate_end == current_end &&
           candidate_start > current_start);
}

inline bool IsCurrentlyActive(int service_start,
                              int service_end,
                              int current_time) {
    return service_start <= current_time && current_time < service_end;
}

template <typename PremiumEntry>
inline bool NormalizeLongestPremiumPerType(PremiumEntry* entries,
                                           int* count,
                                           int capacity) {
    if (!entries || !count || *count < 0 || *count > capacity ||
        capacity < 0) return false;
    int output_count = 0;
    for (int input = 0; input < *count; ++input) {
        const PremiumEntry candidate = entries[input];
        int existing = -1;
        for (int output = 0; output < output_count; ++output) {
            if (entries[output].premium_type == candidate.premium_type) {
                existing = output;
                break;
            }
        }
        if (existing < 0) {
            entries[output_count++] = candidate;
        } else if (ShouldReplaceHydratedPremium(
                       entries[existing].service_start,
                       entries[existing].service_end,
                       candidate.service_start,
                       candidate.service_end)) {
            // Whole-record assignment deliberately retains the winning
            // source row's event_id/parameter alongside its time window.
            entries[existing] = candidate;
        }
    }
    *count = output_count;
    return true;
}

}  // namespace premium_contract

#endif  // OLDSRV_PREMIUM_CONTRACT_POLICY_H_
