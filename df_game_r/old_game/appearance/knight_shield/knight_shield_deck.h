#ifndef OLDSRV_OLD_GAME_APPEARANCE_KNIGHT_SHIELD_KNIGHT_SHIELD_DECK_H_
#define OLDSRV_OLD_GAME_APPEARANCE_KNIGHT_SHIELD_KNIGHT_SHIELD_DECK_H_

#include "common/config.h"

#include <stdint.h>
#include <map>


namespace knight_shield {

enum {
    kKnightJob = oldsrv::config::kCharacterJobKnight,
    kDeckSlotCount = 5,
    kFirstGrowType = 1,
    kLastGrowType = 2,
};

struct Deck {
    Deck();

    int32_t item_ids[kDeckSlotCount];
};

bool IsKnightGrowType(int grow_type);
bool IsWellFormedDeck(const Deck& deck);
bool DecksEqual(const Deck& lhs, const Deck& rhs);

// The process-local owner is a dispatch-thread cache of committed database
// state.  It does not change CUser's frozen i386 layout and it never publishes
// a candidate before the database reply has confirmed the write.
class DeckOwner {
public:
    DeckOwner();

    struct PendingOperation {
        PendingOperation();

        uint8_t operation;
        int user_idx;
        uint32_t account_id;
        uint32_t charac_no;
        int server_group;
        uint32_t login_tick;
        uint32_t correlation;
        uint32_t expected_revision;
        int grow_type;
        Deck deck;
    };

    struct Record {
        Record();

        int user_idx;
        uint32_t login_tick;
        int grow_type;
        uint32_t revision;
        Deck deck;
    };

    bool Publish(uint32_t charac_no,
                 int user_idx,
                 uint32_t login_tick,
                 int grow_type,
                 uint32_t revision,
                 const Deck& deck);
    bool Find(uint32_t charac_no, Record* record) const;
    // Pending database work and its correlation sequence belong to the same
    // dispatch-thread owner as the committed deck records.  BeginOperation
    // assigns the nonzero correlation before the request is serialized.
    bool BeginOperation(PendingOperation* operation);
    bool FindPendingOperation(int user_idx,
                              PendingOperation* operation) const;
    bool HasPendingOperation(int user_idx) const;
    bool EndOperation(int user_idx, uint32_t correlation);
    bool EndPendingSession(int user_idx,
                           uint32_t charac_no,
                           uint32_t login_tick);
    bool EraseSession(int user_idx,
                      uint32_t charac_no,
                      uint32_t login_tick);
    void Erase(uint32_t charac_no);
    void Clear();

private:
    typedef std::map<uint32_t, Record> RecordMap;
    typedef std::map<int, PendingOperation> PendingOperationMap;

    uint32_t NextCorrelation();

    RecordMap records_;
    PendingOperationMap pending_operations_;
    uint32_t next_correlation_;
};

DeckOwner& GetDeckOwner();

}  // namespace knight_shield

#endif  // OLDSRV_OLD_GAME_APPEARANCE_KNIGHT_SHIELD_KNIGHT_SHIELD_DECK_H_
