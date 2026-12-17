#ifndef OLDSRV_AVATAR_PURCHASE_SELECTION_H_
#define OLDSRV_AVATAR_PURCHASE_SELECTION_H_
#include <stddef.h>

namespace avatar_purchase_selection {
// DNF12 equipment import prepends a default row at index 0. The catalog and
// CMD64 use indices 1..N into that SAME vector; index 0 is never a paid row.
// Price, duration and socket selection must all retain this index.
inline bool Resolve(unsigned int catalog_index, unsigned int wire_index,
                    size_t row_count, unsigned char& runtime_index) {
    if (!wire_index || wire_index > 255u || wire_index != catalog_index ||
        static_cast<size_t>(wire_index) >= row_count) return false;
    runtime_index = static_cast<unsigned char>(wire_index);
    return true;
}
}  // namespace avatar_purchase_selection
#endif
