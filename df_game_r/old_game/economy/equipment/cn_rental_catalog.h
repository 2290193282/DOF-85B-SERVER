#ifndef OLDSRV_CN_RENTAL_CATALOG_H_
#define OLDSRV_CN_RENTAL_CATALOG_H_

#include <stdint.h>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace cn_rental {

// Native UI contract: DSTR 72629 resets a rental to 24 hours; DSTR 72615
// limits simultaneous character rentals to ten. Neither comes from [section].
const int kLeaseSeconds = 86400;
const int kMaximumCharacterLeases = 10;
extern const char kCatalogPath[];

struct Token {
    enum Kind { Integer = 0, Type = 3, String = 6 };
    Kind kind;
    int integer;
    std::string text;
    explicit Token(int value) : kind(Integer), integer(value) {}
    Token(Kind tag_kind, const std::string& value)
        : kind(tag_kind), integer(0), text(value) {}
};

struct Section {
    int id;
    int minimum_level;
    int max_selected_total;
    std::vector<int> package_selection_limits;
};

struct RentalEntry {
    int item_id;
    int point_price;
    // Client sub_6CFB80/CEA2B0 marks recommendations, not eligibility.
    std::vector<std::string> recommended_grow_names;
};

struct Group {
    int job;
    int section;
    std::vector<std::vector<RentalEntry> > packages;
};

struct Catalog {
    Catalog();
    bool ready;
    bool equipment_rules_loaded;
    int limit_points;
    int discount_percent;
    int discount_charge_event;
    int proper_dungeon_points;
    int gold_per_point;
    std::set<int> except_dungeons;
    std::vector<Section> sections;
    std::map<uint32_t, Group> groups;
    std::set<int> forbidden_equipment_effects;

    const Section* FindSection(int level) const;
    const RentalEntry* FindEntry(int job, int level, int item_id,
                                 uint32_t* group_key = 0,
                                 unsigned int* package_index = 0) const;
    bool IsRentalItem(int item_id) const;
    bool ForbidsEquipmentEffect(int item_id) const;
};

// Exact native 0..12 selectors; unknown spellings are rejected, never job 0.
int JobFromTag(const std::string& tag);
uint32_t GroupKey(int job, int section);
bool ParseCatalog(const std::vector<Token>& tokens, Catalog* output,
                  std::string* error = 0);
// Startup only: uses the existing global RDAR lexer. Do not call per purchase.
bool ImportCatalog(Catalog* output, std::string* error = 0);

// Pure checks only. Overflow rejects without deciding whether an inventory
// item should be consumed or partially credited; that belongs to the owner.
bool CanAddPoints(int current, int amount, int cap, int* after = 0);
bool GoldChargeCost(int amount, int gold_per_point, int* total = 0);
bool ResetLeaseDeadline(int now, int* deadline = 0);
// Event 318 must be checked by the server owner; PVF discount is not a switch.
bool RentalPointCost(const Catalog& catalog, const RentalEntry& entry,
                     bool event_318_active, int* cost = 0);

}  // namespace cn_rental
#endif
