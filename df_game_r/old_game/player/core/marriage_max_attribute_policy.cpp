#include "old_game/player/core/marriage_max_attribute_policy.h"

#include <stdio.h>
#include <string.h>

#include <set>
#include <string>
#include <utility>
#include <vector>

#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "old_data/PVF/common/rdar_script.h"
#include "old_game/player/core/cuser.h"


namespace marriage_max_attributes {
namespace {

typedef std::pair<int, int> StatusPair;
typedef std::vector<StatusPair> StatusList;

struct MaximumCache {
    MaximumCache() : ready(false), ring_grade(0), room_points(0) {}
    bool ready;
    uint16_t ring_grade;
    uint32_t room_points;
    StatusList ring;
    StatusList room;
};

MaximumCache g_maximum;
const char kTogglePath[] =
    "/home/neople/game/cfg/marriage_max_attributes.cfg";

const StatusPair kRingMaximum[] = {
    StatusPair(2, 10), StatusPair(3, 10), StatusPair(0, 15),
    StatusPair(1, 15), StatusPair(34, 200), StatusPair(11, 20),
    StatusPair(15, 2), StatusPair(16, 2), StatusPair(10, 20),
    StatusPair(12, 20)
};
const StatusPair kRoomMaximum[] = {
    StatusPair(13, 200), StatusPair(48, 200), StatusPair(63, 10),
    StatusPair(46, 8), StatusPair(4, 10), StatusPair(31, 10),
    StatusPair(53, 20)
};

class ScriptUnloadGuard {
public:
    ~ScriptUnloadGuard() { unloadRDARScriptFile(); }
};


bool ReadInteger(int* value) {
    int type = 0;
    std::string text;
    return ScanAnyData(type, text, *value, false) == 1 && type == 1;
}


bool ReadMaximumSection(const char* close_tag, int* maximum_tier,
                        StatusList* maximum, unsigned int* tier_count) {
    int previous_tier = -1;
    *tier_count = 0u;
    while (*tier_count < 64u) {
        int type = 0;
        int tier = 0;
        std::string text;
        if (ScanAnyData(type, text, tier, false) != 1) return false;
        if (type == 2) {
            return text == close_tag && *tier_count != 0u;
        }
        int count = 0;
        if (type != 1 || tier <= previous_tier || tier > 32767 ||
            !ReadInteger(&count) || count < 1 || count > 64) {
            return false;
        }
        StatusList row;
        std::set<int> unique_types;
        for (int index = 0; index < count; ++index) {
            int status_type = 0;
            int value = 0;
            if (!ReadInteger(&status_type) || !ReadInteger(&value) ||
                status_type < 0 || status_type > 83 ||
                value <= 0 || value > 1000000 ||
                !unique_types.insert(status_type).second) {
                return false;
            }
            row.push_back(StatusPair(status_type, value));
        }
        // Each tier is a complete native list, never an additive delta.
        maximum->swap(row);
        *maximum_tier = tier;
        previous_tier = tier;
        ++*tier_count;
    }
    return false;
}


bool LoadMaximum(const char* filename, const char* open_tag,
                 const char* close_tag, int* tier, StatusList* statuses,
                 unsigned int* tier_count) {
    if (!loadRDARScriptFile("", filename)) return false;
    ScriptUnloadGuard unload;
    bool found = false;
    for (unsigned int token = 0; token < 100000u; ++token) {
        int type = 0;
        int value = 0;
        std::string text;
        if (ScanAnyData(type, text, value, false) != 1) return found;
        if (type == 2 && text == open_tag) {
            if (found || !ReadMaximumSection(close_tag, tier, statuses,
                                             tier_count)) {
                return false;
            }
            found = true;
        }
    }
    return false;
}


bool SameMaximum(const StatusList& actual, const StatusPair* expected,
                 unsigned int count) {
    if (actual.size() != count) return false;
    std::set<StatusPair> expected_set(expected, expected + count);
    return std::set<StatusPair>(actual.begin(), actual.end()) == expected_set;
}


bool ValidRequest(const Request& request) {
    return request.magic == kWireMagic && request.version == kWireVersion &&
           request.hooks_ready <= 1u && request.sequence != 0u;
}


bool IsWhitespace(unsigned char value) {
    return value == ' ' || value == '\t' || value == '\r' || value == '\n';
}

}  // namespace


bool LoadConfiguration() {
    // No runtime handler touches the process-global RDAR parser.
    g_maximum = MaximumCache();
    MaximumCache parsed;
    int ring_tier = -1;
    int room_tier = -1;
    unsigned int ring_count = 0u;
    unsigned int room_count = 0u;
    if (!LoadMaximum("etc/weddingsystem.etc", "[wedding ring buff]",
                     "[/wedding ring buff]", &ring_tier, &parsed.ring,
                     &ring_count) ||
        !LoadMaximum("decoration/coupleroomiteminfo.etc",
                     "[couple room buff]", "[/couple room buff]",
                     &room_tier, &parsed.room, &room_count) ||
        ring_tier != 5 || room_tier != 1000 ||
        ring_count != 6u || room_count != 7u ||
        !SameMaximum(parsed.ring, kRingMaximum, 10u) ||
        !SameMaximum(parsed.room, kRoomMaximum, 7u)) {
        return false;
    }
    std::set<int> unique_types;
    for (StatusList::const_iterator i = parsed.ring.begin();
         i != parsed.ring.end(); ++i) {
        unique_types.insert(i->first);
    }
    for (StatusList::const_iterator i = parsed.room.begin();
         i != parsed.room.end(); ++i) {
        unique_types.insert(i->first);
    }
    if (unique_types.size() != 17u) return false;
    parsed.ring_grade = static_cast<uint16_t>(ring_tier);
    parsed.room_points = static_cast<uint32_t>(room_tier);
    parsed.ready = true;
    g_maximum = parsed;
    return true;
}


bool IsConfigurationReady() {
    return g_maximum.ready;
}


uint16_t MaximumRingGrade() {
    return g_maximum.ready ? g_maximum.ring_grade : 0u;
}


uint32_t MaximumRoomPoints() {
    return g_maximum.ready ? g_maximum.room_points : 0u;
}


bool ReadEnabledToggleFile(const char* filename) {
    if (!filename || !*filename) return false;
    FILE* const file = fopen(filename, "rb");
    if (!file) return false;
    unsigned char bytes[64];
    const size_t size = fread(bytes, 1u, sizeof(bytes), file);
    const bool readable = !ferror(file) && size < sizeof(bytes);
    const bool closed = fclose(file) == 0;
    if (!readable || !closed) return false;
    size_t first = 0u;
    size_t last = size;
    while (first < last && IsWhitespace(bytes[first])) ++first;
    while (last > first && IsWhitespace(bytes[last - 1u])) --last;
    return last - first == 9u &&
           memcmp(bytes + first, "enabled=1", 9u) == 0;
}


bool ReadRequest(PacketBuf& packet, Request* request) {
    if (!request || packet.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        packet.get_index() != PacketBuf::PACKET_INDEX_BEGIN ||
        packet.is_len_end(kRequestBodySize)) {
        return false;
    }
    const CS_Header* const header = reinterpret_cast<const CS_Header*>(
        packet.get_buf_ptr(0));
    if (!header || header->cmd != ENUM_PACKETCLASS_CMDPACKET ||
        header->type != kCommandId) {
        return false;
    }
    Request parsed = {0u, 0u, 0u, 0u};
    if (packet.get_int(parsed.magic) != 1 ||
        packet.get_int(parsed.version) != 1 ||
        packet.get_int(parsed.hooks_ready) != 1 ||
        packet.get_int(parsed.sequence) != 1 ||
        !packet.is_read_complete() || !ValidRequest(parsed)) {
        return false;
    }
    *request = parsed;
    return true;
}


bool BuildResponse(PacketBuf& packet, const Request& request,
                   bool toggle_enabled) {
    if (!ValidRequest(request) ||
        packet.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    const bool enabled = request.hooks_ready == 1u &&
                         g_maximum.ready && toggle_enabled;
    return packet.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                             kNotificationId) == 1 &&
           packet.put_int(static_cast<int>(kWireMagic)) == 1 &&
           packet.put_int(kWireVersion) == 1 &&
           packet.put_int(static_cast<int>(request.sequence)) == 1 &&
           packet.put_int(enabled ? 1 : 0) == 1 &&
           packet.put_short(enabled ? g_maximum.ring_grade : 0u) == 1 &&
           packet.put_short(0) == 1 &&
           packet.put_int(enabled ? static_cast<int>(g_maximum.room_points)
                                  : 0) == 1 &&
           packet.get_index() == PacketBuf::PACKET_HEADER_SIZE +
                                 kResponseBodySize &&
           packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace marriage_max_attributes


Dispatcher_MarriageMaxAttributePolicy::Dispatcher_MarriageMaxAttributePolicy() {}


Dispatcher_MarriageMaxAttributePolicy::~Dispatcher_MarriageMaxAttributePolicy() {}


int Dispatcher_MarriageMaxAttributePolicy::dispatch_template(
    CUser* user, PacketBuf& packet) {
    return dispatch_sig(user, packet);
}


int Dispatcher_MarriageMaxAttributePolicy::dispatch_sig(
    CUser* user, PacketBuf& packet) {
    if (!user || user->get_state() < 3 || user->get_acc_id() <= 0 ||
        !user->getCurCharacR() || user->getCurCharacNo() <= 0) {
        return 0;
    }
    marriage_max_attributes::Request request;
    if (!marriage_max_attributes::ReadRequest(packet, &request)) return 0;
    PacketBuf storage;
    PacketGuard reply(&storage);
    if (marriage_max_attributes::BuildResponse(
            storage, request,
            marriage_max_attributes::ReadEnabledToggleFile(
                marriage_max_attributes::kTogglePath)) &&
        reply.finalize(true) != 0 && reply.is_finallized() &&
        reply.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE) {
        (void)user->Send(reply);
    }
    return 0;
}
