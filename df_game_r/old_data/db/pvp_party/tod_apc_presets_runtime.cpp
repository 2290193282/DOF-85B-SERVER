#include "old_data/db/pvp_party/tod_apc_presets_runtime.h"
#include "old_data/db/pvp_party/tod_apc_presets_data.h"
#include "common/config.h"

#include <climits>
#include <cstring>

#include "common/manager/global_lifecycle.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_data/PVF/aicharacter/datamanager/ai_character_runtime.h"
#include "old_game/economy/inventory/inventory.h"

namespace tod_apc_provider {

// Only initialized immutable PVF caches are read here. Never parse a script
// with the global lexer on a DB thread, initialize the AI list again, query a
// player, or create/persist a synthetic player character for these mirrors.
bool BuildPresetSnapshot(_APCInfo out[kProfileCount]) {
    if (!out) return false;
    CDataManager* const data = G_CDataManager();
    CAICharacterList* const characters = data ? data->get_ai_character_list() : 0;
    if (!characters) return false;

    _APCInfo candidate[kProfileCount] = {};
    for (int index = 0; index < kProfileCount; ++index) {
        const PresetDescriptor& source = kPresetDescriptors[index];
        CAICharacter* const npc = characters->get(source.aic_id);
        if (!npc || source.aic_id == 0u || source.aic_id >= 0x40000000u ||
            npc->getIdx() != static_cast<int>(source.aic_id) ||
            npc->getLevel() != source.level || !npc->GetName()) return false;
        const std::size_t name_length = npc->name.size();
        if (name_length == 0u ||
            name_length >= sizeof(candidate[index].user_charac_name) ||
            std::strlen(npc->GetName()) != name_length) return false;

        _APCInfo& profile = candidate[index];
        // This is an internal preset-source identity, not a DB charac_no.
        // It is not sent to the client and must never be queried as a player.
        profile.user_charac_no = 0x40000000u | source.aic_id;
        std::memcpy(profile.user_charac_name, npc->GetName(), name_length);
        profile.level = source.level;
        profile.job = source.job;
        profile.grow_type = source.grow_type;
        for (int slot = 0; slot < oldsrv::config::kCharacterEquipmentTypeCount;
             ++slot) {
            const uint32_t item_id = source.equipment[slot];
            if (item_id == 0u) continue;
            if (item_id > INT_MAX) return false;
            CItem* const item = data->find_item(static_cast<int>(item_id));
            if (!item || !item->vtable_ || item->is_stackable() != 0 ||
                static_cast<CEquipItem*>(item)->GetItemType() != slot)
                return false;
            profile.equipment_item_ids[slot] = item_id;
        }
        if (profile.equipment_item_ids[oldsrv::config::kEquipmentTypeWeapon] == 0u ||
            !tower_of_despair::IsValidAPCProfile(profile)) return false;
        for (int prior = 0; prior < index; ++prior) {
            if (candidate[prior].user_charac_no == profile.user_charac_no)
                return false;
        }
    }
    // Failures leave the caller's output and published manager snapshot intact.
    std::memcpy(out, candidate, sizeof(candidate));
    return true;
}

}  // namespace tod_apc_provider
