#ifndef OLDSRV_OLD_DATA_DB_CHARACTER_KNIGHT_SHIELD_DB_KNIGHT_SHIELD_DECK_H_
#define OLDSRV_OLD_DATA_DB_CHARACTER_KNIGHT_SHIELD_DB_KNIGHT_SHIELD_DECK_H_

#include "old_data/db/core/db_dispatcher.h"
#include "old_game/appearance/knight_shield/knight_shield_deck.h"

#include <stddef.h>
#include <stdint.h>


namespace knight_shield_deck_db {

// Signal numbers are scoped by dispatcher domain.  Slot 820 is owned here by
// FEATURE_DB_Q's FeatureDBTask and by the matching outer InterDispatcher
// reply.  Legacy DB_Q also uses numeric 820 for the expert-job barrier, but it
// is a different queue/table and returns through Taiwan envelope 846/inner 36;
// it never enters either Knight dispatcher.  FeatureDBTask rejects duplicate
// registration at startup; the legacy outer Inter map can overwrite silently,
// so its slot-820 uniqueness is a required static migration validation gate.
enum {
    kDbSignal = 820,
    kMessageMagic = 0x4448534Bu,  // "KSHD" in little-endian storage.
    kMessageVersion = 1,
    kOperationLoad = 1,
    kOperationSave = 2,
    kResultOk = 0,
    kResultFailed = 1,
    kResultRequest = 0xff,
};

#pragma pack(push, 4)
struct Message {
    uint32_t magic;
    uint16_t version;
    uint8_t operation;
    uint8_t result;
    int32_t user_idx;
    uint32_t account_id;
    uint32_t charac_no;
    int32_t server_group;
    uint32_t login_tick;
    uint32_t correlation;
    uint32_t revision;
    uint8_t deck_grow_type;
    uint8_t row_present;
    uint8_t reserved[2];
    int32_t item_ids[knight_shield::kDeckSlotCount];
};
#pragma pack(pop)

static_assert(offsetof(Message, item_ids) == 40u,
              "Knight shield DB slots must begin at +0x28");
static_assert(sizeof(Message) == 60u,
              "Knight shield DB message ABI must remain pointer-free");

class DB_KnightShieldDeck : public DBDispatcher {
public:
    DB_KnightShieldDeck();
    virtual ~DB_KnightShieldDeck();

    virtual bool dispatch(int signal, int user_idx, Stream* stream);

    static bool Queue(int user_idx, const Message& request);
};

}  // namespace knight_shield_deck_db

#endif  // OLDSRV_OLD_DATA_DB_CHARACTER_KNIGHT_SHIELD_DB_KNIGHT_SHIELD_DECK_H_
