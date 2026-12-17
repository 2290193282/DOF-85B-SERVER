#ifndef OLDSRV_OLD_DATA_DB_PVP_PARTY_TOD_APC_PRESETS_DATA_H_
#define OLDSRV_OLD_DATA_DB_PVP_PARTY_TOD_APC_PRESETS_DATA_H_

#include <stdint.h>
#include "common/config.h"

// Local fixed mirror descriptors from registered, complete current-PVF
// Tower-of-Despair APCs. This is not an official recovered roster/selector.
// Source receipt SHA256: 755255f307e708d0c08f883a5a363bcd190eb0406150b903c4e3d7f5104b6be9
// Names come from the initialized native NPC cache, not UTF-8 literals.
namespace tod_apc_provider {
struct PresetDescriptor {
    uint32_t aic_id;
    int job;
    int grow_type;
    int level;
    uint32_t equipment[oldsrv::config::kCharacterEquipmentTypeCount];
};
static const PresetDescriptor kPresetDescriptors[10] = {
    {20426u, 4, 1, 70, {0u, 55540u, 55855u, 56641u, 57153u, 57842u, 0u, 0u, 58247u, 0u, 0u, 36217u, 0u, 11684u, 15681u, 13682u, 19684u, 17676u, 20147u, 22139u, 24153u, 0u, 0u}},
    {21506u, 4, 0, 70, {0u, 55521u, 55897u, 56639u, 57016u, 57958u, 0u, 0u, 58205u, 0u, 0u, 35074u, 0u, 11684u, 15681u, 13682u, 19684u, 17676u, 20147u, 22139u, 24153u, 0u, 0u}},
    {11512u, 2, 4, 70, {0u, 47658u, 0u, 48878u, 49218u, 50017u, 48336u, 0u, 50244u, 0u, 0u, 31731u, 0u, 10536u, 14523u, 12533u, 18532u, 16522u, 20155u, 22148u, 24163u, 0u, 0u}},
    {11511u, 2, 2, 70, {0u, 47633u, 47975u, 48882u, 49273u, 50004u, 0u, 0u, 50238u, 0u, 0u, 32328u, 0u, 11328u, 15317u, 13327u, 19319u, 17312u, 20155u, 22148u, 24163u, 0u, 0u}},
    {31504u, 6, 1, 70, {1720010u, 1730038u, 1740013u, 1760001u, 1770002u, 1790003u, 1750053u, 0u, 0u, 0u, 0u, 37385u, 0u, 10536u, 14523u, 12533u, 18532u, 16522u, 20136u, 22148u, 24163u, 0u, 0u}},
    {26509u, 5, 1, 70, {1600073u, 1610038u, 0u, 1640018u, 1650018u, 1670057u, 0u, 0u, 1680041u, 0u, 0u, 31119u, 0u, 10536u, 14523u, 12533u, 18532u, 16522u, 20147u, 22139u, 24153u, 0u, 0u}},
    {1512u, 0, 0, 73, {39144u, 39590u, 39837u, 40641u, 41238u, 42008u, 40299u, 41534u, 0u, 0u, 0u, 27675u, 0u, 11345u, 15335u, 13316u, 18912u, 17329u, 20111u, 22132u, 24108u, 0u, 0u}},
    {15413u, 3, 4, 70, {0u, 0u, 0u, 52865u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 34228u, 26548u, 10549u, 14536u, 12546u, 18545u, 16535u, 20155u, 22148u, 24163u, 0u, 0u}},
    {35900u, 7, 3, 70, {0u, 0u, 0u, 2000033u, 0u, 0u, 0u, 0u, 2040018u, 0u, 0u, 30303u, 0u, 10934u, 14923u, 12928u, 18926u, 16917u, 20146u, 22138u, 24152u, 0u, 0u}},
    {6505u, 1, 3, 70, {43250u, 43670u, 43937u, 44876u, 45286u, 46054u, 0u, 45591u, 0u, 0u, 0u, 29695u, 0u, 11328u, 15317u, 13327u, 19319u, 17312u, 20147u, 22139u, 24153u, 0u, 0u}},
};
static_assert(oldsrv::config::kCharacterJobCount == 13 &&
              oldsrv::config::kCharacterEquipmentTypeCount == 23 &&
              oldsrv::config::kEquipmentTypeWeapon == 11,
              "Preset descriptors must retain the current CN domains");
}  // namespace tod_apc_provider

#endif

