#ifndef OLDSRV_DATAMANAGER_EMOTICON_SCRIPT_H_
#define OLDSRV_DATAMANAGER_EMOTICON_SCRIPT_H_

#include <stddef.h>
#include <stdint.h>

#include <string>


// IDA_EA: 0x80E602E, 0x80E607A.
namespace EmoticonType {

// IDA unit: 12_pvf_datamanager_scripts/EmoticonType_EmoticonScript.
struct EmoticonScript {
    EmoticonScript();
    ~EmoticonScript();

    int32_t index;
    int32_t condition_type;
    int32_t condition_value;
    std::string animation_path;
    std::string macro_text;
};

#if defined(__i386__)
static_assert(offsetof(EmoticonScript, condition_type) == 0x04u,
              "emoticon condition-type offset drift");
static_assert(offsetof(EmoticonScript, condition_value) == 0x08u,
              "emoticon condition-value offset drift");
static_assert(offsetof(EmoticonScript, animation_path) == 0x0Cu,
              "emoticon animation-path offset drift");
static_assert(offsetof(EmoticonScript, macro_text) == 0x10u,
              "emoticon macro-text offset drift");
static_assert(sizeof(EmoticonScript) == 0x14u,
              "EmoticonScript DNF12 i386 ABI size must stay 0x14");
#endif

}  // namespace EmoticonType

#endif  // OLDSRV_DATAMANAGER_EMOTICON_SCRIPT_H_
