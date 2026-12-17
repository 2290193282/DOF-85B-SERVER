#include "old_data/PVF/event/level_reward_scripts.h"

#include "old_data/PVF/common/rdar_script.h"

#include <string>

// IDA_EA: 0x837114A
// IDA_NAME: _ZN21stGrowthCapsuleScriptC2Ev
// DEMANGLED: stGrowthCapsuleScript::stGrowthCapsuleScript(void)
stGrowthCapsuleScript::stGrowthCapsuleScript()
    : max_gage_exp(0),
      gage_percent(0),
      capsule_id(0),
      capsule_max_exp(0),
      capsule_limit_lv(0) {}

// IDA_EA: 0x891120C
// IDA_NAME: _Z25ImportGrowthCapsuleScriptPKcR21stGrowthCapsuleScript
// DEMANGLED: ImportGrowthCapsuleScript(char const*,stGrowthCapsuleScript &)
int ImportGrowthCapsuleScript(const char* filename,
                              stGrowthCapsuleScript& script) {
    if (!loadRDARScriptFile("", filename)) {
        return 11170;
    }

    script.max_gage_exp = 0;
    script.gage_percent = 0;
    script.capsule_id = 0;
    script.capsule_max_exp = 0;
    script.capsule_limit_lv = 0;

    int integer = 0;
    float unused_float = 0.0f;
    std::string text;

#define READ_GROWTH_TYPE(expected, error_code)                             \
    do {                                                                   \
        text.clear();                                                      \
        if (ScanAll(&integer, &unused_float, &text) != DNF_TOK_TYPE ||    \
            text != (expected)) {                                          \
            return (error_code);                                           \
        }                                                                  \
    } while (0)

#define READ_GROWTH_POSITIVE(target, error_code)                           \
    do {                                                                   \
        const DNFLEX_TOKEN token =                                         \
            ScanAll(&integer, &unused_float, &text);                       \
        if ((token != DNF_TOK_DECIMAL &&                                  \
             token != DNF_TOK_HEXADECIMAL) || integer <= 0) {              \
            return (error_code);                                           \
        }                                                                  \
        (target) = integer;                                                 \
    } while (0)

    READ_GROWTH_TYPE("[gage percent]", 11184);
    READ_GROWTH_POSITIVE(script.gage_percent, 11184);
    READ_GROWTH_TYPE("[max gage exp]", 11190);
    READ_GROWTH_POSITIVE(script.max_gage_exp, 11190);
    READ_GROWTH_TYPE("[capsule id]", 11196);
    READ_GROWTH_POSITIVE(script.capsule_id, 11196);
    READ_GROWTH_TYPE("[capsule max exp]", 11202);
    READ_GROWTH_POSITIVE(script.capsule_max_exp, 11202);

#undef READ_GROWTH_POSITIVE
#undef READ_GROWTH_TYPE

    text.clear();
    return ScanAll(&integer, &unused_float, &text) == DNF_TOK_EOF
               ? 0
               : 11212;
}
