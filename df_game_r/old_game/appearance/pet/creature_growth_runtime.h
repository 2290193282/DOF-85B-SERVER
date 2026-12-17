#ifndef CN12_CREATURE_GROWTH_RUNTIME_H
#define CN12_CREATURE_GROWTH_RUNTIME_H

#include <stdint.h>
#include <vector>

class CUser;

namespace creature_growth_db {
struct Result;
}

namespace creature_growth {

enum {
  kMaterial = 2683441,
  kAction = 104
};

struct Rule {
  uint32_t group, type, material, count;
  std::vector<uint32_t> sources, targets, weights;


  Rule() : group(0), type(0), material(0), count(0) {
  }


};

struct Catalog {
  std::vector<Rule> rules;
  bool valid;


  Catalog() : valid(false) {
  }


};

const Catalog& Config();
const Rule* FindRule(uint32_t material, uint32_t source_item);
uint32_t TargetForRoll(const Rule&, uint32_t roll);
bool TargetAllowed(const Rule&, uint32_t target);
bool Initialize();
int Check(CUser*, int material_slot, int item_space, int pet_slot, uint32_t arg4 = 0);
// Zero means the immutable DB operation was queued. The CMD516 owner suppresses
// its synchronous response and generic one-item debit for action104.
int Use(CUser*, int material_slot, int item_space, int pet_slot, uint32_t arg4 = 0);
bool HasPendingUser(int uid);
void ClearLiveSidecar(CUser*);
void LoadState(CUser*);
void TickPendingFailures();
void OnDatabaseResult(CUser*, const creature_growth_db::Result&);

} // namespace creature_growth
#endif
