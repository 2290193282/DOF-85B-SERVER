#ifndef OLDSRV_OLD_DATA_PVF_CHARACTER_KNIGHT_KNIGHT_SHIELD_CATALOG_H_
#define OLDSRV_OLD_DATA_PVF_CHARACTER_KNIGHT_KNIGHT_SHIELD_CATALOG_H_

#include <stddef.h>
#include <map>

class CDataManager;


namespace knight_shield {

enum {
    kExpectedCatalogEntryCount = 20,
    kExpectedCatalogEntriesPerGrowType = 10,
};

// Typed PVF child owned by CDataManager.  The object keeps parsed and
// prototype-validated state together, so startup can publish the catalog
// atomically without process-global side storage.
class KnightShieldCatalogScript {
public:
    typedef std::map<int, int> ShieldGrowTypeByItem;

    KnightShieldCatalogScript();

    void clear();
    bool importScript(const char* filename);
    bool validatePrototypes(const CDataManager& data_manager);
    bool isReady() const;
    bool isItemForGrowType(int item_id, int grow_type) const;
    size_t getEntryCount(int grow_type) const;

private:
    ShieldGrowTypeByItem shield_grow_type_by_item_;
    bool parsed_;
    bool prototypes_valid_;

    KnightShieldCatalogScript(const KnightShieldCatalogScript&);
    KnightShieldCatalogScript& operator=(
        const KnightShieldCatalogScript&);
};

#if defined(__i386__)
static_assert(sizeof(KnightShieldCatalogScript) == 0x1Cu,
              "KnightShieldCatalogScript i386 ABI size must stay 0x1c");
#endif

// Strictly consumes the complete target shield-window document. Presentation
// values are validated but not retained; the game owner consumes only item
// and grow type. Publication is all-or-nothing after all 20 entries pass.
bool ImportKnightShieldCatalog(const char* filename);
// Runs after CItemList::init(). Every catalog member must resolve to a Knight
// support-weapon prototype with subtype 3 and item-group "shield".
bool ValidateKnightShieldCatalogPrototypes(
    CDataManager& data_manager);
bool IsCatalogReady();
bool IsShieldItemForGrowType(int item_id, int grow_type);
size_t GetShieldCatalogEntryCount(int grow_type);

}  // namespace knight_shield

#endif  // OLDSRV_OLD_DATA_PVF_CHARACTER_KNIGHT_KNIGHT_SHIELD_CATALOG_H_
