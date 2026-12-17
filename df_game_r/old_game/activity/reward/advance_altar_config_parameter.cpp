#include "old_game/activity/reward/advance_altar_config_parameter.h"

#include "old_data/PVF/common/datamanager/rdar_script.h"

#include <string.h>
#include <string>

namespace advancealtar {

// IDA_EA: 0x889B662
// IDA_NAME: _ZN12advancealtar15ConfigParameterC2Ev
// DEMANGLED: advancealtar::ConfigParameter::ConfigParameter(void)
ConfigParameter::ConfigParameter() {
    daily_refill_ticket = 0;
    gage_upgrade_cost_percent = 0.0f;
    gage_up_rates_ptr =
        static_cast<uint32_t>(reinterpret_cast<uintptr_t>(gage_up_rates));
    memset(gage_up_rates, 0, sizeof(gage_up_rates));
    memset(gage_upgrade_costs, 0, sizeof(gage_upgrade_costs));
}

// IDA_EA: 0x889B6C6
// IDA_NAME: _ZN12advancealtar15ConfigParameterD2Ev
// DEMANGLED: advancealtar::ConfigParameter::~ConfigParameter()
ConfigParameter::~ConfigParameter() {}

// IDA_EA: 0x889B6CC
// IDA_NAME: _ZN12advancealtar15ConfigParameter21importConfigParameterEPKc
// DEMANGLED: advancealtar::ConfigParameter::importConfigParameter(char const*)
int ConfigParameter::importConfigParameter(const char* filename) {
    bool success = false;
    std::string tag;

    if (loadRDARScriptFile("", filename) != 1) {
        return 0;
    }

    while (ScanType(tag, true) == 1) {
        if (tag == "[gage up rate]") {
            while (1) {
                const unsigned int index =
                    static_cast<unsigned int>(ScanInt(&success));
                if (!success) {
                    break;
                }
                const int cost = ScanInt(&success);
                if (!success) {
                    return 1001;
                }
                const int rate = ScanInt(&success);
                if (!success) {
                    return 1004;
                }
                if (index < 4) {
                    gage_up_rates[index] = rate;
                    gage_upgrade_costs[index] = cost;
                }
            }
        } else if (tag == "[gage upgrade cost percent]") {
            gage_upgrade_cost_percent = ScanFloat(&success);
            if (!success) {
                return 1016;
            }
        } else if (tag == "[daily refill ticket]") {
            daily_refill_ticket = ScanInt(&success);
            if (!success) {
                return 1023;
            }
        } else if (tag != "[/gage up rate]" &&
                   tag != "[/gage upgrade cost percent]") {
            (void)(tag == "[/daily refill ticket]");
        }
    }

    return 0;
}

}  // namespace advancealtar
