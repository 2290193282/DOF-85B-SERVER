#ifndef OLDSRV_PROTOCOL_PACKET_BUF_H_
#define OLDSRV_PROTOCOL_PACKET_BUF_H_

#include <stddef.h>
#include <stdint.h>

#include "infra/network/packet/PacketHeader.h"

struct Inven_Item;

class PacketBuf {
public:
    enum PACKETBUF_ERROR_TYPE {
        PACKETBUF_ERROR_NONE = 0,
        PACKETBUF_ERROR_OVERFLOW = 1,
        // A serializer rejected the semantic state after one or more fields
        // may already have been staged.  This is distinct from buffer capacity
        // overflow and must prevent PacketGuard finalization.
        PACKETBUF_ERROR_SERIALIZATION = 2,
    };

    enum {
        PACKET_INDEX_BEGIN = static_cast<int>(sizeof(CS_Header)),
        PACKET_HEADER_SIZE = static_cast<int>(sizeof(SC_Header)),
        PACKET_BUFFER_LIMIT = 94900,
        PACKET_MAX_SIZE = 95000,
        PACKET_STORAGE_SIZE = 95000,
    };

    PacketBuf();
    ~PacketBuf();

    int put_byte(int value);
    int put_int(int value);
    int put_short(int value);
    int get_index();
    // Incoming packet readers use this after their final field to reject
    // stale or version-mismatched trailing payload without exposing storage.
    bool is_read_complete() const { return index_ == length_; }
    // CN command encryption leaves zero bytes in the decrypted PacketBuf when
    // rounding the business body to the selected cipher block size.  This
    // verifies that only a bounded framework tail remains.  A leading opaque
    // tail (for example the four-byte primary integrity hash) can be reserved
    // for the post-dispatch checker with framework_owned_bytes.
    bool is_business_read_complete(int framework_owned_bytes = 0,
                                   int maximum_zero_padding = 15) const;
    int put_binary(char* data, int size);
    PacketBuf* set_index(int index);
    int put_binary(const char* data, int size);
    int put_str(char* data, int size);
    int put_str(const char* data, int size);
    int put_item_idx(unsigned long item_idx);
    int at(int index);
    int get_item_idx(unsigned long& item_idx);
    char* get_packet(int index);
    bool is_finallized() const;
    int clear();
    PacketBuf* clear_ptr();
    int put_header(int packet_class, int packet_id);
    int put_byte(int& index, int value);
    int put_short(int& index, int value);
    int put_int(int& index, int value);
    int put_str(int& index, char* data, int size);
    int put_str(int& index, const char* data, int size);
    int put_binary(int& index, char* data, int size);
    int put_binary(int& index, const char* data, int size);
    int is_ptr_end(int index, int size);
    bool is_len_end(int size);
    int get_byte(char& value);
    int get_byte(unsigned char& value);
    int get_short(short& value);
    int get_short(unsigned short& value);
    int get_int(int& value);
    int get_int(unsigned int& value);
    int get_int(unsigned long& value);
    int get_str(char* data, int capacity, int size);
    int get_binary(char* data, int size);
    PacketBuf* set_packet(const char* packet, int size);
    int bind_packet(char* packet, int size);
    PacketBuf* finalize(bool encrypt);
    void encrypt_packet();
    bool isEncryptRequired() const;
    char* get_buf_ptr(int index);
    int get_len() const;
    int compress_packet();
    int put_packet(const Inven_Item& item);
    int put_standard_item_tail(const Inven_Item& item);
    // CMD465 reads only the canonical raw RandomOption block before the
    // seven-field upgrade/trade/growth suffix.  It must not inherit the
    // Chronicle packed list or equipment-effect prefix.
    int put_direct_structured_item_tail(const Inven_Item& item);
    // CMD21 and CMD25 share the target item-result layout but retain separate
    // functional entry points so neither packet family depends on the legacy
    // put_packet wire.
    int put_buy_item_result_tail(const Inven_Item& item);
    int put_compound_item_result_tail(const Inven_Item& item);
    // Private-store CMD82/CMD83 use the target client's full item tail.
    int put_private_store_item_tail(const Inven_Item& item);
    // NOTI97 starts its item tail after the mailbox-specific amplify fields
    // (and the optional creature period).  Keep the remainder isolated from
    // put_packet until every legacy caller has its own target-client proof.
    int put_mailbox_item_tail(const Inven_Item& item);
    // CMD27 uses the standard full item tail plus one final reserved dword.
    int put_lottery_result_item(const Inven_Item& item);
    // CMD208 result rows use C+V+E+Q followed by one family-specific byte;
    // no raw family consumes the standard seven-state tail.
    int put_random_box_result_item(const Inven_Item& item,
                                   unsigned char raw_family,
                                   unsigned char special_flag);
    void copy(const PacketBuf& rhs);
    unsigned char* encFinalize();
    bool isCompressRequired(char* packet_id) const;
    PacketBuf* setLastError(PACKETBUF_ERROR_TYPE error);
    int getLastError();
    int getLastError() const;

private:
    int byte_encoding_;
    int index_;
    int length_;
    bool finalized_;
    unsigned char align_after_finalized_[3];
    int last_error_;
    char* packet_;
    char storage_[PACKET_STORAGE_SIZE];
    bool encrypt_required_;
};

static_assert(PacketBuf::PACKET_INDEX_BEGIN == static_cast<int>(sizeof(CS_Header)),
              "PacketBuf C2S read cursor must match CS_Header");
static_assert(PacketBuf::PACKET_HEADER_SIZE == static_cast<int>(sizeof(SC_Header)),
              "PacketBuf S2C write cursor must match SC_Header");

#if defined(__i386__)
static_assert(sizeof(PacketBuf) == 0x17334,
              "PacketBuf must retain the old 32-bit df_game_r layout");
#endif


#endif  // OLDSRV_PROTOCOL_PACKET_BUF_H_
