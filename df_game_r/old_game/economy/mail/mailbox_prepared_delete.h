#ifndef OLDSRV_MAILBOX_PREPARED_DELETE_H_
#define OLDSRV_MAILBOX_PREPARED_DELETE_H_

class CUser;
class Stream;
class StreamPool;
class MsgQueueMgr;

namespace WongWork {

// An unpublished DB request. A rejected queue retains ownership here, not in
// CMailBox::pending_streams; its caller must undo any staged local attachment.
// DB_Q acceptance is not a durable inventory/postal transaction.
class PreparedMailboxDelete {
public:
    PreparedMailboxDelete();
    ~PreparedMailboxDelete();
    bool Prepare(const CUser* user, unsigned int postal_id);
    bool TryPublish();

private:
    PreparedMailboxDelete(const PreparedMailboxDelete&);
    PreparedMailboxDelete& operator=(const PreparedMailboxDelete&);
    StreamPool* pool_;
    MsgQueueMgr* queues_;
    Stream* stream_;
};

// Only a whole ordinary equipment record in an already validated empty slot.
// No history, packet, dirty marker, weight, token, money or external owner is
// touched before queue acceptance. Assignment preserves all bytes including
// the GUID (the historical Inven_Item::setCopy deliberately omits that GUID).
template <typename Item, typename DeleteRequest>
bool TryCommitStoredEquipment(Item& target, const Item& incoming,
                              DeleteRequest& deletion) {
    if (incoming.item_category_ != 1 || !incoming.item_id_ || target.item_id_)
        return false;
    const Item before = target;
    target = incoming;
    if (!deletion.TryPublish()) {
        target = before;
        return false;
    }
    return true;
}

}  // namespace WongWork
#endif
