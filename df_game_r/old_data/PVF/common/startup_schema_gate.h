#ifndef OLDSRV_OLD_DATA_PVF_COMMON_STARTUP_SCHEMA_GATE_H_
#define OLDSRV_OLD_DATA_PVF_COMMON_STARTUP_SCHEMA_GATE_H_

#include <stddef.h>


namespace startup_schema_gate {

enum Mode {
    LEGACY_ARCHIVE = 0,
    DNF12_NKPI_ARCHIVE = 1
};

inline Mode FromNkpi(bool nkpi) {
    return nkpi ? DNF12_NKPI_ARCHIVE : LEGACY_ARCHIVE;
}

inline bool ValidatePvp(Mode mode,
                        size_t order_count,
                        int row_count,
                        const int* short_map_ids,
                        int short_count) {
    if (mode == DNF12_NKPI_ARCHIVE) {
        if (order_count != 8u || row_count != 12 || short_count != 2 ||
            short_map_ids == 0) {
            return false;
        }
        return ((short_map_ids[0] == 50045 && short_map_ids[1] == 50046) ||
                (short_map_ids[0] == 50046 && short_map_ids[1] == 50045));
    }
    return order_count == 6u && row_count == 6 && short_count == 0;
}

inline bool ValidateActiveStatus(Mode mode,
                                 int correction_count,
                                 bool weapon_break_present,
                                 int weapon_break_rate,
                                 bool armor_break_present,
                                 int armor_break_rate) {
    if (mode == DNF12_NKPI_ARCHIVE) {
        return correction_count == 2 && weapon_break_present &&
               weapon_break_rate == 300 && armor_break_present &&
               armor_break_rate == 300;
    }
    return correction_count == 0 && !weapon_break_present &&
           !armor_break_present;
}

inline bool ValidateEtcParameter(Mode mode,
                                 int script_version,
                                 int formula_count,
                                 bool dnf12_tail_present) {
    if (mode == DNF12_NKPI_ARCHIVE) {
        return formula_count == 29 && dnf12_tail_present;
    }
    if (dnf12_tail_present) {
        return false;
    }
    return (script_version == 20130314 && formula_count == 29) ||
           (script_version == 20120927 && formula_count == 27);
}

inline bool ValidateEtcParameterNation(Mode mode,
                                       bool nation_code_present,
                                       int nation_code,
                                       int configured_nation_code) {
    if (mode == DNF12_NKPI_ARCHIVE) {
        return nation_code_present && nation_code == configured_nation_code;
    }
    return !nation_code_present;
}

inline bool ValidateItemTypeMaster(Mode mode,
                                   size_t weapon_count,
                                   bool has_thief_10_5_205) {
    return mode == DNF12_NKPI_ARCHIVE
               ? weapon_count == 29u && has_thief_10_5_205
               : weapon_count == 28u && !has_thief_10_5_205;
}

inline bool ValidateOldEquipment(size_t record_count) {
    return record_count == 18432u;
}

}  // namespace startup_schema_gate

#endif  // OLDSRV_OLD_DATA_PVF_COMMON_STARTUP_SCHEMA_GATE_H_
