#ifndef OLDSRV_OLD_DATA_PVF_STACKABLE_DISGUISE_STACKABLE_REGISTRY_H_
#define OLDSRV_OLD_DATA_PVF_STACKABLE_DISGUISE_STACKABLE_REGISTRY_H_

#include <stdint.h>

#include <vector>

struct STStackableScript;

namespace disguise_pvf {

// Typed projection of the target client's [disguise] stackable contract.
// The first [int data] value is the u16 revision/model id and the second is
// the client-owned local disguise timer in seconds.  Target DNF12 CMD211 has
// only u8 kind + u16 id; its item identity is bound by the preceding CMD44
// continuation rather than carried in the request.
struct DisguiseStackableRule {
    uint8_t kind;
    uint16_t disguise_id;
    int32_t duration_seconds;
};

// `[random disguise]` retains every client-selectable candidate.  The target
// client chooses one candidate before CMD211; the server validates that the
// requested kind/id belongs to this immutable PVF registry.
struct RandomDisguiseStackableRule {
    std::vector<DisguiseStackableRule> candidates;
    // `[need material]` is the NPC acquisition/exchange cost.  It is retained
    // for its actual owner and is never debited again by CMD44 or CMD211.
    int32_t exchange_material_item_id;
    int32_t exchange_material_item_count;
};

// CItemList's PVF import owner calls reset once before loading Stackable.lst
// and registers each successfully parsed prototype.  Register returns true
// for non-disguise items and well-formed disguise items, and false only for a
// malformed [disguise] definition.
void ResetDisguiseStackableRegistry();
bool RegisterDisguiseStackable(const STStackableScript& script);

// Runtime packet owners use the immutable registry; no PVF parser or DB work
// runs on the packet thread.
bool FindDisguiseStackable(uint32_t item_id, DisguiseStackableRule& rule);
bool FindRandomDisguiseStackable(uint32_t item_id,
                                 RandomDisguiseStackableRule& rule);
bool IsRegisteredDisguiseChoice(uint8_t kind, uint16_t disguise_id);
bool IsRegisteredDisguiseChoiceForItem(uint32_t item_id,
                                       uint8_t kind,
                                       uint16_t disguise_id);

}  // namespace disguise_pvf

#endif  // OLDSRV_OLD_DATA_PVF_STACKABLE_DISGUISE_STACKABLE_REGISTRY_H_
