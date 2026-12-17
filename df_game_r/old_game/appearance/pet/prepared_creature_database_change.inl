#ifndef OLDSRV_OLD_GAME_APPEARANCE_PET_PREPARED_CREATURE_DATABASE_CHANGE_INL_
#define OLDSRV_OLD_GAME_APPEARANCE_PET_PREPARED_CREATURE_DATABASE_CHANGE_INL_

PreparedCreatureDatabaseChange::PreparedCreatureDatabaseChange()
    : sender_(0) {}

PreparedCreatureDatabaseChange::~PreparedCreatureDatabaseChange() {
    delete sender_;
    sender_ = 0;
}

bool PreparedCreatureDatabaseChange::PrepareOwnerChange(
    CUser* owner,
    Inven_Item* item,
    int charac_no,
    int slot,
    int creature_flag,
    int item_count,
    int old_charac_no,
    int old_creature_flag) {
    if (sender_ || !owner || !item) {
        return false;
    }
    CDBMsgSender* const candidate = new (std::nothrow) CDBMsgSender(
        static_cast<ENUM_INTERNALPACKET>(138), owner);
    if (!candidate ||
        candidate->ChangeOwner(item,
                               charac_no,
                               slot,
                               creature_flag,
                               item_count,
                               old_charac_no,
                               old_creature_flag) != 1) {
        delete candidate;
        return false;
    }
    sender_ = candidate;
    return true;
}

bool PreparedCreatureDatabaseChange::PrepareSlotChange(
    CUser* owner,
    Inven_Item* item,
    int charac_no,
    int slot,
    int creature_flag) {
    if (sender_ || !owner || !item) {
        return false;
    }
    CDBMsgSender* const candidate = new (std::nothrow) CDBMsgSender(
        static_cast<ENUM_INTERNALPACKET>(138), owner);
    if (!candidate ||
        candidate->ChangeSlotNo(
            item, charac_no, slot, creature_flag) != 1) {
        delete candidate;
        return false;
    }
    sender_ = candidate;
    return true;
}

bool PreparedCreatureDatabaseChange::Commit() {
    if (!sender_) {
        return false;
    }
    CDBMsgSender* const prepared = sender_;
    sender_ = 0;
    const bool sent = prepared->Send() == 1;
    delete prepared;
    return sent;
}

bool PreparedCreatureDatabaseChange::IsPrepared() const {
    return sender_ != 0;
}

#endif
