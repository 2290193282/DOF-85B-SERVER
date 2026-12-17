#ifndef OLDSRV_COMPOUND_AVATAR_CN_WIRE_H_
#define OLDSRV_COMPOUND_AVATAR_CN_WIRE_H_

#include <stdint.h>
#include <stddef.h>
#include <vector>

namespace compound_avatar_cn_wire {

// ABACA CMD99 handler B19EB0 always reads two result records. The current
// owner creates one avatar. The second record therefore uses the missing
// template sentinel (-1), not a duplicate avatar or an invented reward.
// FC7540 / ReadLengthPrefixedItemExpansionByFormat(format=3) do not read
// length-prefixed blocks when the template does not exist. The missing row
// has only its twelve scalar bytes; adding empty binary lengths is wrong.
template <typename Writer>
bool PutAbsentResult(Writer& writer) {
    return writer.put_short(0xffff) == 1 &&
           writer.put_int(-1) == 1 && writer.put_int(0) == 1 &&
           writer.put_short(0) == 1;
}

template <typename Writer>
bool PutMutations(Writer& writer, const std::vector<int>& values) {
    if (values.size() % 3u != 0u || values.size() / 3u > 255u) return false;
    for (size_t i=0u;i<values.size();i+=3u) {
        if (values[i] < 0 || values[i] > 255 ||
            values[i+1u] < 0 || values[i+1u] > 65535) return false;
    }
    if (writer.put_byte(static_cast<int>(values.size()/3u)) != 1) return false;
    for (size_t i=0u;i<values.size();i+=3u) {
        if (writer.put_byte(values[i]) != 1 ||
            writer.put_short(values[i+1u]) != 1 ||
            writer.put_int(values[i+2u]) != 1) return false;
    }
    return true;
}

template <typename Writer>
bool PutCreatedAvatar(Writer& writer, uint16_t slot, int item_id,
                      int remaining_seconds, uint16_t option,
                      const char* sockets30, const char* expansion4) {
    if (slot == 0xffffu || item_id <= 0 || !sockets30 || !expansion4) return false;
    return writer.put_short(slot) == 1 && writer.put_int(item_id) == 1 &&
           writer.put_int(remaining_seconds) == 1 &&
           writer.put_short(option) == 1 && writer.put_int(30) == 1 &&
           writer.put_binary(sockets30,30) == 1 && writer.put_int(4) == 1 &&
           writer.put_binary(expansion4,4) == 1;
}

}  // namespace compound_avatar_cn_wire
#endif
