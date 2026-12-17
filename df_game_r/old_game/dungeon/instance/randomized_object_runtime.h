#ifndef OLDSRV_RANDOMIZED_OBJECT_RUNTIME_H_
#define OLDSRV_RANDOMIZED_OBJECT_RUNTIME_H_
class CRidable;
// Run-local metadata owned by CRidable, released by Clear/destruction.
// The official CRidable/map and Battlefield ABI remain unchanged. Keys are
// INTERNAL entry keys, never network template/actor IDs.
namespace randomized_object_runtime {
void Remember(const CRidable* owner, int key, bool regenerate, bool minimap);
void Clear(const CRidable* owner);
bool Regenerate(const CRidable* owner, int key, bool fallback);
bool Minimap(const CRidable* owner, int key);
int SetStateInRoom(CRidable& owner, int template_id, int state, int x, int y);
}
#endif
