#include "old_data/PVF/character/knight/knight_shield_catalog.h"

#include "common/config.h"
#include "old_data/PVF/common/datamanager/rdar_script.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_game/economy/inventory/inventory.h"

#include <map>
#include <string>
#include <utility>


namespace knight_shield {
namespace {

typedef KnightShieldCatalogScript::ShieldGrowTypeByItem
    ShieldGrowTypeByItem;

class RdarUnloadGuard {
public:
    RdarUnloadGuard() {}
    ~RdarUnloadGuard() { unloadRDARScriptFile(); }

private:
    RdarUnloadGuard(const RdarUnloadGuard&);
    RdarUnloadGuard& operator=(const RdarUnloadGuard&);
};

bool ReadAny(int expected_type,
             std::string* text,
             int* value,
             bool log_error) {
    if (!text || !value) {
        return false;
    }
    int token_type = 3;
    return ScanAnyData(token_type, *text, *value, log_error) == 1 &&
           token_type == expected_type;
}

bool ReadType(const char* expected) {
    std::string text;
    int unused_value = 0;
    return expected && ReadAny(2, &text, &unused_value, true) &&
           text == expected;
}

bool ReadString(std::string* value) {
    int unused_value = 0;
    return value && ReadAny(0, value, &unused_value, true) &&
           !value->empty();
}

bool ReadInt(int* value) {
    std::string unused_text;
    return value && ReadAny(1, &unused_text, value, true);
}

bool ReadImageDefinition(const char* tag) {
    std::string image_path;
    int image_index = -1;
    return ReadType(tag) && ReadString(&image_path) &&
           ReadInt(&image_index) && image_index >= 0;
}

bool PublishShield(ShieldGrowTypeByItem* candidate,
                   int item_id,
                   int grow_type,
                   bool has_item_id,
                   bool has_grow_type);

bool ReadShield(ShieldGrowTypeByItem* candidate) {
    int item_id = 0;
    int grow_type = 0;
    int open_quest = 0;
    int clear_quest = 0;
    int illustration_index = -1;
    int effect_index = -1;
    std::string explanation;
    std::string illustration_path;
    std::string effect_path;

    if (!ReadType("[shield]") ||
        !ReadType("[item index]") || !ReadInt(&item_id) ||
        !ReadType("[grow type]") || !ReadInt(&grow_type) ||
        !ReadType("[open quest index]") || !ReadInt(&open_quest) ||
        !ReadType("[clear quest index]") || !ReadInt(&clear_quest) ||
        !ReadType("[explain text]") || !ReadString(&explanation) ||
        !ReadType("[shield illust image]") ||
        !ReadString(&illustration_path) ||
        !ReadInt(&illustration_index) ||
        !ReadType("[episode open clear effect image]") ||
        !ReadString(&effect_path) || !ReadInt(&effect_index) ||
        !ReadType("[/shield]")) {
        return false;
    }
    return open_quest > 0 && clear_quest > 0 &&
           illustration_index >= 0 && effect_index >= 0 &&
           PublishShield(candidate, item_id, grow_type, true, true);
}

bool PublishShield(ShieldGrowTypeByItem* candidate,
                   int item_id,
                   int grow_type,
                   bool has_item_id,
                   bool has_grow_type) {
    return candidate && has_item_id && has_grow_type && item_id > 0 &&
           (grow_type == 1 || grow_type == 2) &&
           candidate->insert(std::make_pair(item_id, grow_type)).second;
}

}  // namespace

KnightShieldCatalogScript::KnightShieldCatalogScript()
    : shield_grow_type_by_item_(), parsed_(false), prototypes_valid_(false) {}

void KnightShieldCatalogScript::clear() {
    shield_grow_type_by_item_.clear();
    parsed_ = false;
    prototypes_valid_ = false;
}

bool KnightShieldCatalogScript::importScript(const char* filename) {
    if (!filename || !*filename) {
        return false;
    }
    // loadRDARScriptFile owns a process-global lexer.  A failed switch/open
    // may leave a prior stream selected, so every attempted load must close
    // that state as well as all parse-success and parse-failure paths.
    RdarUnloadGuard unload_guard;
    if (!loadRDARScriptFile("", filename)) {
        return false;
    }

    ShieldGrowTypeByItem candidate;
    // The target file proves two nonnegative draw-offset scalars, but no
    // consumer evidence assigns axis semantics to their order.
    int draw_offsets[2] = {-1, -1};
    std::string tab_name;
    if (!ReadImageDefinition("[seal shield image]") ||
        !ReadImageDefinition("[open shield image]") ||
        !ReadImageDefinition("[clear shield image]") ||
        !ReadType("[item draw offset]") || !ReadInt(&draw_offsets[0]) ||
        !ReadInt(&draw_offsets[1]) || draw_offsets[0] < 0 ||
        draw_offsets[1] < 0 || !ReadType("[tab]") ||
        !ReadString(&tab_name) || tab_name != "quest shield tab grid") {
        return false;
    }

    for (int index = 0; index < kExpectedCatalogEntryCount; ++index) {
        if (!ReadShield(&candidate)) {
            return false;
        }
    }
    if (!ReadType("[/tab]") ||
        candidate.size() !=
            static_cast<size_t>(kExpectedCatalogEntryCount)) {
        return false;
    }
    // ScanAnyData skips lexer errors/connectors until it finds a supported
    // value or EOF, so it cannot prove an exact document tail.  ScanAll
    // exposes the next raw token and therefore rejects every non-EOF tail.
    int extra_value = 0;
    float extra_float = 0.0f;
    std::string extra_text;
    if (ScanAll(&extra_value, &extra_float, &extra_text) != DNF_TOK_EOF) {
        return false;
    }

    size_t grow_counts[2] = {0u, 0u};
    for (ShieldGrowTypeByItem::const_iterator it = candidate.begin();
         it != candidate.end(); ++it) {
        ++grow_counts[it->second - 1];
    }
    if (grow_counts[0] !=
            static_cast<size_t>(kExpectedCatalogEntriesPerGrowType) ||
        grow_counts[1] !=
            static_cast<size_t>(kExpectedCatalogEntriesPerGrowType)) {
        return false;
    }

    shield_grow_type_by_item_.swap(candidate);
    parsed_ = true;
    prototypes_valid_ = false;
    return true;
}

bool KnightShieldCatalogScript::validatePrototypes(
    const CDataManager& data_manager) {
    prototypes_valid_ = false;
    std::map<std::string, int>* const item_groups =
        getItemGroupNameTable();
    if (!parsed_ || !item_groups) {
        return false;
    }
    const std::map<std::string, int>::const_iterator shield_group =
        item_groups->find("shield");
    if (shield_group == item_groups->end()) {
        return false;
    }

    for (ShieldGrowTypeByItem::const_iterator it =
             shield_grow_type_by_item_.begin();
         it != shield_grow_type_by_item_.end(); ++it) {
        CItem* const prototype = data_manager.find_item(it->first);
        if (!prototype || !prototype->vtable_ ||
            !prototype->vtable_->get_item_type || prototype->is_stackable() ||
            prototype->vtable_->get_item_type(prototype) !=
                oldsrv::config::kEquipmentTypeSupportWeapon ||
            prototype->check_job_type(
                static_cast<char>(oldsrv::config::kCharacterJobKnight)) != 1 ||
            prototype->getItemGroupName() != shield_group->second) {
            return false;
        }
        const CEquipItem* const equipment =
            static_cast<const CEquipItem*>(prototype);
        if (equipment->GetItemType() !=
                oldsrv::config::kEquipmentTypeSupportWeapon ||
            equipment->get_sub_type() != 3) {
            return false;
        }
    }
    prototypes_valid_ = true;
    return true;
}

bool KnightShieldCatalogScript::isReady() const {
    return parsed_ && prototypes_valid_;
}

bool KnightShieldCatalogScript::isItemForGrowType(
    int item_id,
    int grow_type) const {
    if (!isReady() || item_id <= 0 ||
        (grow_type != 1 && grow_type != 2)) {
        return false;
    }
    const ShieldGrowTypeByItem::const_iterator found =
        shield_grow_type_by_item_.find(item_id);
    return found != shield_grow_type_by_item_.end() &&
           found->second == grow_type;
}

size_t KnightShieldCatalogScript::getEntryCount(int grow_type) const {
    if (!isReady() || (grow_type != 1 && grow_type != 2)) {
        return 0u;
    }
    size_t count = 0u;
    for (ShieldGrowTypeByItem::const_iterator it =
             shield_grow_type_by_item_.begin();
         it != shield_grow_type_by_item_.end(); ++it) {
        if (it->second == grow_type) {
            ++count;
        }
    }
    return count;
}

bool ImportKnightShieldCatalog(const char* filename) {
    CDataManager* const data_manager = G_CDataManager();
    KnightShieldCatalogScript* const catalog = data_manager
        ? data_manager->get_knight_shield_catalog_script()
        : 0;
    return catalog && catalog->importScript(filename);
}

bool ValidateKnightShieldCatalogPrototypes(
    CDataManager& data_manager) {
    KnightShieldCatalogScript* const catalog =
        data_manager.get_knight_shield_catalog_script();
    return catalog && catalog->validatePrototypes(data_manager);
}

bool IsCatalogReady() {
    const CDataManager* const data_manager = G_CDataManager();
    const KnightShieldCatalogScript* const catalog = data_manager
        ? data_manager->get_knight_shield_catalog_script()
        : 0;
    return catalog && catalog->isReady();
}

bool IsShieldItemForGrowType(int item_id, int grow_type) {
    const CDataManager* const data_manager = G_CDataManager();
    const KnightShieldCatalogScript* const catalog = data_manager
        ? data_manager->get_knight_shield_catalog_script()
        : 0;
    return catalog && catalog->isItemForGrowType(item_id, grow_type);
}

size_t GetShieldCatalogEntryCount(int grow_type) {
    const CDataManager* const data_manager = G_CDataManager();
    const KnightShieldCatalogScript* const catalog = data_manager
        ? data_manager->get_knight_shield_catalog_script()
        : 0;
    return catalog ? catalog->getEntryCount(grow_type) : 0u;
}

}  // namespace knight_shield
