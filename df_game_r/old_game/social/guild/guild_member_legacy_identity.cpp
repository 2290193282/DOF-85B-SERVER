#include "old_game/social/guild/guild_member_legacy_identity.h"

#include <cstring>
#include <map>
#include <new>
#include <set>
#include <string>
#include <vector>

#include "core/config/env/environment.h"
#include "infra/log/format/trace.h"
#include "old_data/db/core/db_types.h"
#include "old_data/db/core/mysql.h"
#include "old_game/player/core/cuser.h"

namespace {

std::vector<GuildMemberRecordWithIdentity> g_resolved_records;
MySQL* g_identity_db = 0;

bool GetBoundedLength(const char* value, size_t capacity, int& length) {
    const void* const terminator = std::memchr(value, 0, capacity);
    if (!terminator) {
        return false;
    }
    length = static_cast<int>(static_cast<const char*>(terminator) - value);
    return true;
}

MySQL* OpenIdentityDb() {
    CEnvironment* const environment = G_CEnvironment();
    if (!environment) {
        return 0;
    }
    DBConnInfoMap& connections = environment->db_conn_info_map();
    DBConnInfoMap::iterator found = connections.find(DB_HANDLE_2);
    if (found == connections.end()) {
        return 0;
    }
    STDBConnInfo& info = found->second;
    if (!info.db_ip[0] || !info.db_name[0]) {
        return 0;
    }
    MySQL* const created = new (std::nothrow) MySQL();
    if (!created) {
        return 0;
    }
    if (!created->init() ||
        !created->open(info.db_ip, info.db_port, info.db_name, info.db_userid,
                       info.db_passwd)) {
        created->close();
        delete created;
        return 0;
    }
    return created;
}

MySQL* GetIdentityDb() {
    if (!g_identity_db) {
        g_identity_db = OpenIdentityDb();
    }
    return g_identity_db;
}

void ResetIdentityDb() {
    if (g_identity_db) {
        g_identity_db->close();
        delete g_identity_db;
        g_identity_db = 0;
    }
}

bool ExecIdentityQuery(const std::string& sql, MySQL*& db) {
    db = GetIdentityDb();
    if (db && db->set_query("%s", sql.c_str()) && db->exec(true)) {
        return true;
    }
    // The dedicated connection is idle most of the time and may have been
    // dropped by the server; reopen once and retry before giving up.
    ResetIdentityDb();
    db = GetIdentityDb();
    return db && db->set_query("%s", sql.c_str()) && db->exec(true);
}

}  // namespace

namespace guild_legacy_identity {

int ResolveLegacyRecords(const char* payload,
                         int payload_size,
                         size_t prefix_size,
                         uint8_t member_count,
                         const CUser* requester,
                         const GuildMemberRecordWithIdentity*& records) {
    records = 0;
    if (!payload || payload_size < 0 ||
        static_cast<size_t>(payload_size) !=
            prefix_size + static_cast<size_t>(member_count) *
                              sizeof(ST_Guild_Mem_Info)) {
        return -1;
    }

    g_resolved_records.clear();
    if (member_count == 0) {
        return 0;
    }

    const ST_Guild_Mem_Info* const legacy =
        reinterpret_cast<const ST_Guild_Mem_Info*>(payload + prefix_size);
    const char* const requester_name =
        requester ? requester->getCurCharacName() : 0;
    const int requester_charac_no =
        requester ? requester->getCurCharacNo() : 0;

    g_resolved_records.resize(member_count);
    std::set<std::string> pending_names;
    for (unsigned int index = 0; index < member_count; ++index) {
        GuildMemberRecordWithIdentity& out = g_resolved_records[index];
        out.member = legacy[index];
        out.member_charac_no = 0;

        int name_length = 0;
        if (!GetBoundedLength(out.member.character_name,
                              sizeof(out.member.character_name),
                              name_length) ||
            name_length <= 0) {
            continue;
        }
        if (requester_name && requester_charac_no > 0 &&
            std::strcmp(out.member.character_name, requester_name) == 0) {
            out.member_charac_no =
                static_cast<uint32_t>(requester_charac_no);
            continue;
        }
        pending_names.insert(std::string(out.member.character_name,
                                         static_cast<size_t>(name_length)));
    }

    if (!pending_names.empty()) {
        MySQL* db = GetIdentityDb();
        if (!db) {
            LogManager::logFormat(
                1, "InterDispatcher.cpp",
                "guild_legacy_identity::ResolveLegacyRecords", __LINE__,
                "legacy guild member identity DB connection unavailable");
        } else {
            std::string sql =
                "seLect charac_name,charac_no from charac_info where cn12_creation_ready=1 AND charac_name in (";
            bool first = true;
            for (std::set<std::string>::const_iterator it =
                     pending_names.begin();
                 it != pending_names.end(); ++it) {
                char escaped[64];
                std::memset(escaped, 0, sizeof(escaped));
                db->escape_string(escaped, it->c_str());
                if (!first) {
                    sql += ',';
                }
                sql += '\'';
                sql += escaped;
                sql += '\'';
                first = false;
            }
            sql += ')';

            std::map<std::string, uint32_t> resolved_names;
            if (ExecIdentityQuery(sql, db)) {
                const int rows = db->get_n_rows();
                for (int row = 0; row < rows; ++row) {
                    char name[40];
                    int charac_no = 0;
                    if (!db->fetch()) {
                        break;
                    }
                    std::memset(name, 0, sizeof(name));
                    if (!db->get_str(0, name, sizeof(name) - 1) ||
                        !db->get_int(1, charac_no) || charac_no <= 0) {
                        continue;
                    }
                    resolved_names[name] = static_cast<uint32_t>(charac_no);
                }
            } else {
                LogManager::logFormat(
                    1, "InterDispatcher.cpp",
                    "guild_legacy_identity::ResolveLegacyRecords", __LINE__,
                    "legacy guild member identity query failed");
            }

            for (unsigned int index = 0; index < member_count; ++index) {
                GuildMemberRecordWithIdentity& out =
                    g_resolved_records[index];
                if (out.member_charac_no != 0) {
                    continue;
                }
                std::map<std::string, uint32_t>::const_iterator found =
                    resolved_names.find(out.member.character_name);
                if (found != resolved_names.end()) {
                    out.member_charac_no = found->second;
                }
            }
        }
    }

    // Members without a resolvable identity would fail the whole client
    // packet in MakePacketGuildMembersInfoWithIdentity; drop them instead so
    // the rest of the roster still renders.
    size_t resolved_count = 0;
    for (size_t index = 0; index < g_resolved_records.size(); ++index) {
        if (g_resolved_records[index].member_charac_no != 0) {
            g_resolved_records[resolved_count++] = g_resolved_records[index];
        }
    }
    g_resolved_records.resize(resolved_count);
    if (resolved_count != member_count) {
        LogManager::logFormat(
            1, "InterDispatcher.cpp",
            "guild_legacy_identity::ResolveLegacyRecords", __LINE__,
            "legacy guild member roster converted with %u/%u identities",
            static_cast<unsigned int>(resolved_count),
            static_cast<unsigned int>(member_count));
    }

    records = g_resolved_records.empty() ? 0 : &g_resolved_records[0];
    return static_cast<int>(resolved_count);
}

}  // namespace guild_legacy_identity
