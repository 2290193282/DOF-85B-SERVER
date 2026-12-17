#ifndef OLDSRV_PLAYER_SOCIAL_WEDDING_NATIVE_WEDDING_PROTOCOL_H_
#define OLDSRV_PLAYER_SOCIAL_WEDDING_NATIVE_WEDDING_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>
#include <string.h>


namespace native_wedding_protocol {

enum {
    kWeddingInfoNotification = 808,
    kWeddingRingGradeNotification = 809,
    kCoupleSimpleInfoNotification = 821,
    kWeddingInfoBodyBytes = 20,
    kWeddingRingGradeBodyBytes = 1,
    kCoupleSimpleInfoBodyBytes = 14,
    kNativeMarriedState = 4
};

// Body-only codecs, not a marriage owner, authorization check or publisher.
// The keys remain neutral: the native consumers do not establish their DB
// identity domains. Numeric state/grade/room business rules belong to a future
// authoritative owner; here only wire widths and state4/peer0 are checked.
// Byte-valued semantic fields are widened so an encoder rejects overflow
// instead of silently truncating a caller's value. Do not memcpy these models.
struct WeddingInfoSnapshot {
    uint32_t peer_key;
    uint32_t state;
    uint32_t ceremony_kind;
    uint32_t unknown_time;
    uint32_t love_points;
    uint32_t ring_grade;
};

struct WeddingRingGradeUpdate {
    uint32_t ring_grade;
};

struct CoupleSimpleInfoSnapshot {
    uint32_t unique_key;
    uint32_t peer_key;
    uint32_t state;
    uint32_t ring_grade;
    uint32_t room_points;
};


inline uint32_t ReadLittleEndian32(const unsigned char* bytes) {
    return static_cast<uint32_t>(bytes[0]) |
           (static_cast<uint32_t>(bytes[1]) << 8) |
           (static_cast<uint32_t>(bytes[2]) << 16) |
           (static_cast<uint32_t>(bytes[3]) << 24);
}


inline void WriteLittleEndian32(unsigned char* bytes, uint32_t value) {
    bytes[0] = static_cast<unsigned char>(value);
    bytes[1] = static_cast<unsigned char>(value >> 8);
    bytes[2] = static_cast<unsigned char>(value >> 16);
    bytes[3] = static_cast<unsigned char>(value >> 24);
}


inline bool FitsNativeByte(uint32_t value) {
    return value <= 0xffu;
}


inline bool HasConsistentMarriedPeer(uint32_t state, uint32_t peer_key) {
    return state != kNativeMarriedState || peer_key != 0u;
}


inline bool IsRepresentable(const WeddingInfoSnapshot& snapshot) {
    return FitsNativeByte(snapshot.state) &&
           FitsNativeByte(snapshot.ceremony_kind) &&
           FitsNativeByte(snapshot.ring_grade) &&
           HasConsistentMarriedPeer(snapshot.state, snapshot.peer_key);
}


inline bool IsRepresentable(const CoupleSimpleInfoSnapshot& snapshot) {
    return FitsNativeByte(snapshot.state) &&
           FitsNativeByte(snapshot.ring_grade) &&
           HasConsistentMarriedPeer(snapshot.state, snapshot.peer_key);
}


// NOTI808: client 0x6F8050 reads a raw20-byte body and 0x6F78D0
// projects the six fields. Offsets6..7 and17..19 are native padding, not
// additional fields. Emit deterministic zero padding, ignoring it on decode.
// has_role must come from a trusted selected-role owner, never the client.
// size is the exact logical body length, not spare destination capacity.
inline bool EncodeWeddingInfo(const WeddingInfoSnapshot& snapshot,
                              bool has_role, unsigned char* destination,
                              size_t size) {
    if (!has_role || !destination || size != kWeddingInfoBodyBytes ||
        !IsRepresentable(snapshot)) {
        return false;
    }
    unsigned char body[kWeddingInfoBodyBytes] = {};
    WriteLittleEndian32(body, snapshot.peer_key);
    body[4] = static_cast<unsigned char>(snapshot.state);
    body[5] = static_cast<unsigned char>(snapshot.ceremony_kind);
    WriteLittleEndian32(body + 8, snapshot.unknown_time);
    WriteLittleEndian32(body + 12, snapshot.love_points);
    body[16] = static_cast<unsigned char>(snapshot.ring_grade);
    memcpy(destination, body, sizeof(body));
    return true;
}


// Decoding proves only body shape/consistency, not role presence or consent.
// Both input and destination remain untouched on every failure.
inline bool DecodeWeddingInfo(const unsigned char* bytes, size_t size,
                              WeddingInfoSnapshot* destination) {
    if (!bytes || !destination || size != kWeddingInfoBodyBytes) {
        return false;
    }
    WeddingInfoSnapshot candidate = {};
    candidate.peer_key = ReadLittleEndian32(bytes);
    candidate.state = bytes[4];
    candidate.ceremony_kind = bytes[5];
    candidate.unknown_time = ReadLittleEndian32(bytes + 8);
    candidate.love_points = ReadLittleEndian32(bytes + 12);
    candidate.ring_grade = bytes[16];
    if (!IsRepresentable(candidate)) {
        return false;
    }
    *destination = candidate;
    return true;
}


// NOTI809: 0x6F5360 reads one unsigned byte and 0x6F5200 refreshes
// the native ring. This codec does not apply that update or grant a grade.
inline bool EncodeWeddingRingGrade(const WeddingRingGradeUpdate& update,
                                   bool has_role, unsigned char* destination,
                                   size_t size) {
    if (!has_role || !destination || size != kWeddingRingGradeBodyBytes ||
        !FitsNativeByte(update.ring_grade)) {
        return false;
    }
    destination[0] = static_cast<unsigned char>(update.ring_grade);
    return true;
}


inline bool DecodeWeddingRingGrade(const unsigned char* bytes, size_t size,
                                   WeddingRingGradeUpdate* destination) {
    if (!bytes || !destination || size != kWeddingRingGradeBodyBytes) {
        return false;
    }
    WeddingRingGradeUpdate candidate = {};
    candidate.ring_grade = bytes[0];
    *destination = candidate;
    return true;
}


// NOTI821: 0x6F5A60 reads DWORD/DWORD/byte/byte/DWORD and updates
// an existing other-user CPUser, not the local wedding manager. unique_key
// is not assumed to be a DB character number or a nonzero routing slot.
inline bool EncodeCoupleSimpleInfo(const CoupleSimpleInfoSnapshot& snapshot,
                                   bool has_role, unsigned char* destination,
                                   size_t size) {
    if (!has_role || !destination || size != kCoupleSimpleInfoBodyBytes ||
        !IsRepresentable(snapshot)) {
        return false;
    }
    unsigned char body[kCoupleSimpleInfoBodyBytes] = {};
    WriteLittleEndian32(body, snapshot.unique_key);
    WriteLittleEndian32(body + 4, snapshot.peer_key);
    body[8] = static_cast<unsigned char>(snapshot.state);
    body[9] = static_cast<unsigned char>(snapshot.ring_grade);
    WriteLittleEndian32(body + 10, snapshot.room_points);
    memcpy(destination, body, sizeof(body));
    return true;
}


inline bool DecodeCoupleSimpleInfo(const unsigned char* bytes, size_t size,
                                   CoupleSimpleInfoSnapshot* destination) {
    if (!bytes || !destination || size != kCoupleSimpleInfoBodyBytes) {
        return false;
    }
    CoupleSimpleInfoSnapshot candidate = {};
    candidate.unique_key = ReadLittleEndian32(bytes);
    candidate.peer_key = ReadLittleEndian32(bytes + 4);
    candidate.state = bytes[8];
    candidate.ring_grade = bytes[9];
    candidate.room_points = ReadLittleEndian32(bytes + 10);
    if (!IsRepresentable(candidate)) {
        return false;
    }
    *destination = candidate;
    return true;
}


}  // namespace native_wedding_protocol

#endif  // OLDSRV_PLAYER_SOCIAL_WEDDING_NATIVE_WEDDING_PROTOCOL_H_
