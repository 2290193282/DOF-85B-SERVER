#include "common/config/pvf_region_profile.h"

#include <cstring>

namespace {

PvfRegionProfile::Value g_pvf_region_profile = PvfRegionProfile::Unknown;

}  // namespace

int PvfRegionProfile::configure(const char* profile_name) {
    if (profile_name == 0) {
        g_pvf_region_profile = Unknown;
        return 0;
    }
    if (std::strcmp(profile_name, "chn") == 0) {
        g_pvf_region_profile = China;
        return 1;
    }
    // DNF12 production is a CHN-only profile.  Keep the historical enum for
    // source-level ABI consumers, but never let runtime configuration select
    // the Taiwan script/encoding path.
    g_pvf_region_profile = Unknown;
    return 0;
}

PvfRegionProfile::Value PvfRegionProfile::current() {
    return g_pvf_region_profile;
}

const char* PvfRegionProfile::name() {
    switch (g_pvf_region_profile) {
    case China:
        return "chn";
    case Taiwan:
        return "taiwan";
    default:
        return "unknown";
    }
}
