#ifndef OLDSRV_COMMON_CONFIG_PVF_REGION_PROFILE_H_
#define OLDSRV_COMMON_CONFIG_PVF_REGION_PROFILE_H_

// Process-wide selection for region-owned PVF subsystems.  CEnvironment
// configures this before CDataManager starts.  Archive container format is
// deliberately not used as a region discriminator.
class PvfRegionProfile {
public:
    enum Value {
        Unknown = 0,
        Taiwan = 1,
        China = 2
    };

    static int configure(const char* name);
    static Value current();
    static const char* name();
};

#endif  // OLDSRV_COMMON_CONFIG_PVF_REGION_PROFILE_H_
