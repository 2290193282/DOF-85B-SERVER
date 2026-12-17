#include "old_game/economy/equipment/fixed_item_info_client_protocol.h"

#include "common/config.h"
#include "common/manager/global_lifecycle.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_game/economy/inventory/item.h"

#include <stdint.h>
#include <string.h>

namespace fixed_item_info_client_protocol {
namespace {

enum {
    kCommonPrefixSize = 0x1d,
    kServiceRandomOptionOffset = 0x1d,
    kRandomOptionSize = 0x0e,
    kServiceUpgradeOffset = 0x2b,
    kServiceReservedFirstOffset = 0x2c,
    kServiceReservedFirstSize = 0x04,
    kServiceReservedSecondOffset = 0x30,
    kServiceReservedSecondSize = 0x03,
    kServiceReservedThirdOffset = 0x33,
    kServiceReservedThirdSize = 0x02,
    kClientPackedRandomValuesOffset = 0x1d,
    kClientRandomOptionOffset = 0x25,
    kClientUpgradeOffset = 0x33,
    kClientReservedFirstOffset = 0x36,
    kClientReservedSecondOffset = 0x3a,
    kClientReservedThirdOffset = 0x3e,
};

uint32_t PackRandomOptionValue(const unsigned char* field) {
    return static_cast<uint32_t>(field[0]) |
           (static_cast<uint32_t>(field[1]) << 8u) |
           (static_cast<uint32_t>(field[2]) << 16u);
}

void ProjectEquipmentEnchantId(unsigned char* projected) {
    uint32_t encoded = 0;
    uint32_t item_id = 0;
    memcpy(&encoded, projected + 0x0c, sizeof(encoded));
    const uint32_t grade = encoded >> 28u;
    if (grade < 1u || grade > 4u || (encoded & 0x0fffffffu) == 0u)
        return;
    memcpy(&item_id, projected + 0x01, sizeof(item_id));
    CDataManager* const data = G_CDataManager();
    const CItem* const item = data ? data->find_item(item_id) : 0;
    if (!item || !item->vtable_ || item->is_stackable() ||
        item->vtable_->is_avatar_item(item)) return;
    const int type = item->vtable_->get_item_type(item);
    if (type == oldsrv::config::kEquipmentTypeCreature ||
        (type >= oldsrv::config::kEquipmentTypeArtifactRed &&
         type <= oldsrv::config::kEquipmentTypeArtifactGreen)) return;
    // This fixed preview format consumes +0x0c as a plain PVF card ID.
    // It has no proven separate upgrade-grade field. Preserve the service
    // record (and its grade) and decode only the outbound preview copy.
    encoded &= 0x0fffffffu;
    memcpy(projected + 0x0c, &encoded, sizeof(encoded));
}

bool ProjectPackedRandomValues(const unsigned char* random_option,
                               unsigned char* client_item) {
    uint32_t packed_values[2] = {0u, 0u};
    size_t packed_count = 0u;
    const unsigned char* const changed_option = random_option + 0x0au;
    const unsigned char changed_seed = random_option[0x0du];
    for (unsigned int slot = 0u; slot < 3u; ++slot) {
        const unsigned char* field = random_option + slot * 3u;
        if (changed_option[0] != 0u &&
            (changed_seed & 3u) == static_cast<unsigned char>(slot)) {
            field = changed_option;
        }
        if (field[0] == 0u) {
            continue;
        }
        if (packed_count >= 2u) {
            return false;
        }
        packed_values[packed_count++] = PackRandomOptionValue(field);
    }
    memcpy(client_item + kClientPackedRandomValuesOffset,
           packed_values,
           sizeof(packed_values));
    return true;
}

}  // namespace

bool ProjectClientFixedItemInfo(const void* service_item,
                                size_t service_item_size,
                                void* client_item,
                                size_t client_item_size) {
    if (!service_item || service_item_size != kServiceItemInfoSize ||
        !client_item || client_item_size != kClientItemInfoSize) {
        return false;
    }

    // DNF12 client CMD261/NOTI237 and the auction list handlers prove this
    // field relocation.  Target-only bytes start in constructor-zero state;
    // the GUID-keyed growth sidecar overlays +0x34/+0x3d separately.
    unsigned char projected[kClientItemInfoSize] = {};
    const unsigned char* const source =
        static_cast<const unsigned char*>(service_item);
    memcpy(projected, source, kCommonPrefixSize);
    ProjectEquipmentEnchantId(projected);
    if (!ProjectPackedRandomValues(source + kServiceRandomOptionOffset,
                                   projected)) {
        return false;
    }
    memcpy(projected + kClientRandomOptionOffset,
           source + kServiceRandomOptionOffset,
           kRandomOptionSize);
    projected[kClientUpgradeOffset] = source[kServiceUpgradeOffset];
    memcpy(projected + kClientReservedFirstOffset,
           source + kServiceReservedFirstOffset,
           kServiceReservedFirstSize);
    memcpy(projected + kClientReservedSecondOffset,
           source + kServiceReservedSecondOffset,
           kServiceReservedSecondSize);
    memcpy(projected + kClientReservedThirdOffset,
           source + kServiceReservedThirdOffset,
           kServiceReservedThirdSize);
    memcpy(client_item, projected, sizeof(projected));
    return true;
}

bool SetClientFixedItemGrowth(void* client_item,
                              size_t client_item_size,
                              unsigned short growth_progress,
                              unsigned char growth_fatigue) {
    if (!client_item || client_item_size != kClientItemInfoSize) {
        return false;
    }
    unsigned char* const item = static_cast<unsigned char*>(client_item);
    memcpy(item + kClientGrowthProgressOffset,
           &growth_progress,
           sizeof(growth_progress));
    item[kClientGrowthFatigueOffset] = growth_fatigue;
    return true;
}

}  // namespace fixed_item_info_client_protocol
