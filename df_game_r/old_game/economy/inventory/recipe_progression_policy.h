#ifndef OLDSRV_RECIPE_PROGRESSION_POLICY_H_
#define OLDSRV_RECIPE_PROGRESSION_POLICY_H_
namespace recipe_progression {
// STStackableScript resets [minimum itemmaking level] to -1 when absent.
// A real configured minimum may be zero; C++ truthiness reverses these cases.
inline bool HasConfiguredMinimum(int minimum) { return minimum >= 0; }
}
#endif
