#include "old_data/db/character/db_request_tag_charac_info.h"

#include "old_data/db/character/db_load_charac.h"
#include "old_data/db/character/db_load_etc.h"
#include "old_data/db/inventory/db_load_inventory.h"
#include "old_data/db/core/mysql.h"
#include "common/manager/db_mgr.h"
#include "common/types/compressed_blob.h"
#include "infra/log/format/trace.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "common/manager/global_data.h"

#include <string.h>


namespace {

enum {
    kRequestTagCharacInfoInterSignal = 766,
    kRequestTagCharacInfoLineCharac = 45595,
    kRequestTagCharacInfoLineInven = 45603,
    kRequestTagCharacInfoLineAvatar = 45612,
    kRequestTagCharacInfoLineQuestShop = 45620,
    kRequestTagCharacInfoLineSend = 45631,
};

}  // namespace

// IDA_EA: 0x844FCC6
// IDA_NAME: _ZN23DB_RequestTagCharacInfoC2Ev
// DEMANGLED: DB_RequestTagCharacInfo::DB_RequestTagCharacInfo(void)
DB_RequestTagCharacInfo::DB_RequestTagCharacInfo() {}

// IDA_EA: 0x845B0E0
// IDA_NAME: _ZN23DB_RequestTagCharacInfoD2Ev
// DEMANGLED: DB_RequestTagCharacInfo::~DB_RequestTagCharacInfo()
// IDA_EA: 0x845B110
// IDA_NAME: _ZN23DB_RequestTagCharacInfoD0Ev
// DEMANGLED: DB_RequestTagCharacInfo::~DB_RequestTagCharacInfo() deleting destructor
// NOTE: The D0 wrapper calls this D2 body and then operator delete.
DB_RequestTagCharacInfo::~DB_RequestTagCharacInfo() {}

// IDA_EA: 0x844768C
// IDA_NAME: _ZN23DB_RequestTagCharacInfo8dispatchEiiP6Stream
// DEMANGLED: DB_RequestTagCharacInfo::dispatch(int,int,Stream *)
bool DB_RequestTagCharacInfo::dispatch(int signal,
                                       int user_idx,
                                       Stream* stream) {
    if (signal != kRequestTagCharacInfoInterSignal || !stream ||
        stream->length() != static_cast<int>(sizeof(SIG_REQUEST_TAG_CHARAC_INFO))) {
        return false;
    }

    SIG_REQUEST_TAG_CHARAC_INFO* payload =
        stream->GetOutBuffer<SIG_REQUEST_TAG_CHARAC_INFO>();
    if (!payload || !payload->charac_no) {
        return false;
    }
    if (!tag_charac_snapshot::ValidEnvelope(*payload)) return false;
    payload->load_result = 19;
    payload->skills_loaded = 0;
    payload->skill_data.clear();
    const auto fail = [&]() -> bool {
        sendResult(user_idx, payload);
        return false;
    };

    const unsigned int charac_no = payload->charac_no;
    if (!GlobalData::s_db_mgr) return fail();
    MySQL* const identity_db = GlobalData::s_db_mgr->GetDBHandle(
        static_cast<ENUM_DB_HANDLE_IDX>(2), static_cast<ENUM_SERVER_GROUP>(0));
    unsigned int actual_owner = 0;
    if (!identity_db || !identity_db->set_query(
            "SELECT m_id FROM charac_info WHERE charac_no=%u AND delete_flag!=1 and cn12_creation_ready=1",
            charac_no) || !identity_db->exec(true) || !identity_db->fetch() ||
        !identity_db->get_uint(0, actual_owner) ||
        actual_owner != payload->requester_account) return fail();
    if (DB_LoadCharac::_GetTagCharacInfo(
            charac_no, &payload->tag_charac_data) != true) {
        cMyTrace trace(
            "virtual bool DB_RequestTagCharacInfo::dispatch(int, int, Stream*)",
            kRequestTagCharacInfoLineCharac,
            5);
        trace("DB_RequestTagChracInfo::_GetTagCharacInfo fail, characNo(%d)",
              charac_no);
        return fail();
    }
    if (DB_LoadInventory::_GetTagCharacInven(
            charac_no, &payload->inventory) != true) {
        cMyTrace trace(
            "virtual bool DB_RequestTagCharacInfo::dispatch(int, int, Stream*)",
            kRequestTagCharacInfoLineInven,
            5);
        trace("DB_RequestTagChracInfo::_GetTagCharacInven fail, characNo(%d)",
              charac_no);
        return fail();
    }
    if (DB_LoadInventory::_GetUserAvatar(
            charac_no,
            payload->inventory.avatar_detail,
            payload->inventory.avatar_equipment,
            payload->inventory.avatar_inventory,
            payload->inventory.avatar_count) != true) {
        cMyTrace trace(
            "virtual bool DB_RequestTagCharacInfo::dispatch(int, int, Stream*)",
            kRequestTagCharacInfoLineAvatar,
            5);
        trace("DB_RequestTagCharacInfo::_GetUserAvatar fail, characNo(%d)",
              charac_no);
        return fail();
    }
    if (DB_LoadEtc::_LoadQuestShop(charac_no, &payload->quest_shop) != true) {
        cMyTrace trace(
            "virtual bool DB_RequestTagCharacInfo::dispatch(int, int, Stream*)",
            kRequestTagCharacInfoLineQuestShop,
            5);
        trace("DB_RequestTagCharacInfo::_LoadQuestShop fail, characNo(%d)",
              charac_no);
        return fail();
    }

    if (payload->tag_charac_data.character_no != static_cast<int32_t>(charac_no) ||
        !tag_charac_snapshot::ValidTree(payload->tag_charac_data.skill_tree_index))
        return fail();
    MySQL* const skills_db = GlobalData::s_db_mgr->GetDBHandle(
        static_cast<ENUM_DB_HANDLE_IDX>(3), static_cast<ENUM_SERVER_GROUP>(0));
    if (!skills_db || !skills_db->set_query(
            "SELECT skill_slot,skill_slot_2nd FROM skill WHERE charac_no=%u", charac_no) ||
        !skills_db->exec(true) || !skills_db->fetch()) return fail();
    for (int tree = 0; tree < 2; ++tree) {
        if (get_compressed_blob_data(skills_db, tree,
                reinterpret_cast<char*>(payload->skill_data.skill_trees[tree]),
                sizeof(payload->skill_data.skill_trees[tree]), sizeof(_Mastered_skill)) != 1)
            return fail();
    }
    payload->skills_loaded = 1;
    payload->load_result = 0;

    sendResult(user_idx, payload);
    return true;
}

// IDA_EA: 0x84478A6
// IDA_NAME: _ZN23DB_RequestTagCharacInfo10sendResultEiP27SIG_REQUEST_TAG_CHARAC_INFO
// DEMANGLED: DB_RequestTagCharacInfo::sendResult(int,SIG_REQUEST_TAG_CHARAC_INFO *)
void DB_RequestTagCharacInfo::sendResult(int user_idx,
                                         SIG_REQUEST_TAG_CHARAC_INFO* payload_data) {
    if (!payload_data || !GlobalData::big_stream_pool() ||
        !GlobalData::msgq_mgr()) return;
    Stream* stream = GlobalData::big_stream_pool()->Acquire(
        "DBThread.cpp",
        kRequestTagCharacInfoLineSend);
    if (!stream) return;
    CStreamGuard guard(stream, true);
    *guard << kRequestTagCharacInfoInterSignal;
    *guard << user_idx;
    SIG_REQUEST_TAG_CHARAC_INFO* dest =
        guard->GetInBuffer<SIG_REQUEST_TAG_CHARAC_INFO>();
    if (!dest) return;
    memcpy(dest, payload_data, sizeof(SIG_REQUEST_TAG_CHARAC_INFO));
    if (GlobalData::msgq_mgr()->put(MsgQueueMgr::DISPATCH_Q, guard) != 1) {
        cMyTrace trace("DB_RequestTagCharacInfo::sendResult",
                      kRequestTagCharacInfoLineSend, 5);
        trace("[TAG_INFO][QUEUE_REJECT] uid=%d charac=%u", user_idx,
              payload_data->charac_no);
    }
}
