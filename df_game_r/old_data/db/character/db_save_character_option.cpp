#include "old_data/db/character/db_save_character_option.h"

#include "old_data/db/core/mysql.h"
#include "common/manager/db_mgr.h"
#include "common/manager/global_data.h"
#include "infra/network/packet/stream.h"

#include <stdint.h>
#include <cstring>

namespace {

enum {
    kSigCharacterOptionSize = 516,
};

}  // namespace

// IDA_EA: 0x844EC42
// IDA_NAME: _ZN22DB_SaveCharacterOptionC2Ev
// DEMANGLED: DB_SaveCharacterOption::DB_SaveCharacterOption(void)
DB_SaveCharacterOption::DB_SaveCharacterOption() {}

// IDA_EA: 0x845DC72
// IDA_NAME: _ZN22DB_SaveCharacterOptionD2Ev
// DEMANGLED: DB_SaveCharacterOption::~DB_SaveCharacterOption()
// IDA_EA: 0x845DCA2
// IDA_NAME: _ZN22DB_SaveCharacterOptionD0Ev
// DEMANGLED: DB_SaveCharacterOption::~DB_SaveCharacterOption() deleting destructor
// NOTE: The D0 wrapper calls this D2 body and then operator delete.
DB_SaveCharacterOption::~DB_SaveCharacterOption() {}

// IDA_EA: 0x8430144
// IDA_NAME: _ZN22DB_SaveCharacterOption8dispatchEiiP6Stream
// DEMANGLED: DB_SaveCharacterOption::dispatch(int,int,Stream *)
bool DB_SaveCharacterOption::dispatch(int signal,
                                      int user_idx,
                                      Stream* stream) {
    (void)signal;
    (void)user_idx;

    if (stream == 0 || !stream->enable_out(kSigCharacterOptionSize) ||
        GlobalData::s_db_mgr == 0) {
        return false;
    }
    MySQL* const db_handle = GlobalData::s_db_mgr->GetDBHandle(
        DB_HANDLE_2, SERVER_GROUP_DEFAULT);
    if (db_handle == 0) {
        return false;
    }
    unsigned char* payload =
        reinterpret_cast<unsigned char*>(stream->get_buffer());
    if (payload == 0) {
        return false;
    }
    stream->out_ptr(kSigCharacterOptionSize);

    uint32_t charac_no = 0;
    std::memcpy(&charac_no, payload, sizeof(charac_no));
    char* option_blob = db_handle->blob_to_str(0, payload + 4, 512);
    if (option_blob == 0) {
        return false;
    }
    // A repeated snapshot may change no bytes. That is still a successful
    // save, not a missing row; never retry a genuine SQL error as an INSERT.
    if (!db_handle->set_query(
        "INSERT INTO charac_option(charac_no, options) VALUES(%u,'%s') "
        "ON DUPLICATE KEY UPDATE options=VALUES(options)",
        charac_no,
        option_blob)) {
        return false;
    }
    return db_handle->exec(true) == true;
}
