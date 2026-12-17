#include "old_data/db/character/gm_legacy_durability.h"
#include "old_data/db/core/mysql.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cstring>
#include <memory>
#include <new>
#include <vector>
#ifdef _WIN32
#include "dnf/platform/windows_file_sync.hpp"
#endif

namespace gm_legacy_durability {
namespace {

struct Descriptor { uint32_t bit; const char* name; };
const Descriptor tables[] = {
    {kInventory, "inventory"}, {kQuestShop, "charac_quest_shop"},
    {kCharacterQuest, "new_charac_quest"}, {kCharacterInfo, "charac_info"},
    {kCharacterStat, "charac_stat"}, {kSkill, "skill"},
    {kFairPvpSkill, "skill_fair_pvp"}, {kPostal, "postal"}, {kLetter, "letter"},
    {kTitleBook, "charac_titlebook"}, {kAchievement, "charac_achievement"},
};
const uint32_t all_tables = 2047u;

class File {
public:
    explicit File(int descriptor) : value_(descriptor) {}
    ~File() { if (value_ >= 0) ::close(value_); }
    int get() const { return value_; }
    void replace(int descriptor) { if (value_ >= 0) ::close(value_); value_ = descriptor; }
private:
    File(const File&);
    File& operator=(const File&);
    int value_;
};


bool Identifier(const std::string& value) {
    if (value.empty() || value.size() > 29u) return false;
    for (size_t i = 0; i < value.size(); ++i) {
        const unsigned char ch = value[i];
        if (!(ch >= 'a' && ch <= 'z') && !(ch >= 'A' && ch <= 'Z') &&
            !(ch >= '0' && ch <= '9') && ch != '_') return false;
    }
    return true;
}


#ifndef _WIN32
int OpenDirectory(const std::string& path) {
    if (path.empty() || path[0] != '/' || path.size() > 1024u || path.find('\0') != std::string::npos) return -1;
    File directory(::open("/", O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (directory.get() < 0) return -1;
    size_t start = 1u;
    while (start < path.size()) {
        const size_t slash = path.find('/', start);
        const size_t stop = slash == std::string::npos ? path.size() : slash;
        const std::string component = path.substr(start, stop - start);
        if (component.empty() || component == "." || component == "..") return -1;
        const int next = ::openat(directory.get(), component.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (next < 0) return -1;
        directory.replace(next);
        start = stop + 1u;
    }
    // Duplicate the held descriptor. No unresolved path is opened again.
    return ::fcntl(directory.get(), F_DUPFD_CLOEXEC, 0);
}


bool SameFile(const struct stat& left, const struct stat& right) {
    return S_ISREG(left.st_mode) && S_ISREG(right.st_mode) &&
        left.st_dev == right.st_dev && left.st_ino == right.st_ino;
}


bool SyncFile(int directory, const std::string& filename) {
    File file(::openat(directory, filename.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC));
    struct stat before, after, named;
    if (file.get() < 0 || ::fstat(file.get(), &before) || !S_ISREG(before.st_mode) ||
        ::fsync(file.get()) || ::fstat(file.get(), &after) ||
        ::fstatat(directory, filename.c_str(), &named, AT_SYMLINK_NOFOLLOW)) return false;
    return SameFile(before, after) && SameFile(after, named);
}
#endif


bool Sql(MySQL* database, const std::string& query) {
    return database && database->set_query("%s", query.c_str()) && database->exec_redacted();
}


bool Text(MySQL* database, int column, size_t maximum, std::string& output) {
    if (!database->is_valid_data(column)) return false;
    const int length = database->get_binary_length(column);
    if (length < 1 || static_cast<size_t>(length) > maximum) return false;
    std::vector<char> bytes(length);
    if (!database->get_binary(column, &bytes[0], length)) return false;
    output.assign(&bytes[0], bytes.size());
    return output.find('\0') == std::string::npos;
}


bool Connection(MySQL* database, uint64_t expected) {
    unsigned long long actual = 0u;
    return Sql(database, "SELECT CONNECTION_ID()") && database->get_n_rows() == 1 &&
        database->fetch() && database->get_ulonglong(0, actual) && actual == expected;
}

}  // namespace


bool SyncClosedMyisamFiles(const std::string& data_directory,
                          const std::string& database, uint32_t mask) {
    if (!Identifier(database) || !mask || (mask & ~all_tables)) return false;
#ifdef _WIN32
    std::vector<std::string> names;for(const auto& table:tables)if(mask&table.bit){names.push_back(std::string(table.name)+".MYD");names.push_back(std::string(table.name)+".MYI");}return dnf::platform::SyncClosedWindowsFiles(data_directory,database,names);
#else
    File root(OpenDirectory(data_directory));
    if (root.get() < 0) return false;
    File directory(::openat(root.get(), database.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    struct stat before, after, named;
    if (directory.get() < 0 || ::fstat(directory.get(), &before) || !S_ISDIR(before.st_mode)) return false;
    for (size_t i = 0; i < sizeof(tables) / sizeof(tables[0]); ++i) {
        if (!(mask & tables[i].bit)) continue;
        if (!SyncFile(directory.get(), std::string(tables[i].name) + ".MYD") ||
            !SyncFile(directory.get(), std::string(tables[i].name) + ".MYI")) return false;
    }
    if (::fsync(directory.get()) || ::fstat(directory.get(), &after) ||
        ::fstatat(root.get(), database.c_str(), &named, AT_SYMLINK_NOFOLLOW)) return false;
    return S_ISDIR(named.st_mode) && before.st_dev == after.st_dev && before.st_ino == after.st_ino &&
        named.st_dev == after.st_dev && named.st_ino == after.st_ino;
#endif
}


bool FlushAndSync(MySQL* database, uint32_t mask) {
    if (!database || !database->is_configured_loopback_endpoint() || !mask || (mask & ~all_tables) ||
        !Sql(database, "SELECT CONNECTION_ID(),@@port,DATABASE(),@@datadir,@@version") ||
        database->get_n_rows() != 1 || !database->fetch()) return false;
    unsigned long long original_connection = 0u, port = 0u;
    std::string original_schema, original_path, original_version;
    if (!database->get_ulonglong(0, original_connection) || !original_connection ||
        !database->get_ulonglong(1, port) || !port || port > 65535u ||
        !Text(database, 2, 29u, original_schema) || !Text(database, 3, 1024u, original_path) ||
        !Text(database, 4, 100u, original_version)) return false;
    std::unique_ptr<MySQL> flush_database(new (std::nothrow) MySQL);
    if (!flush_database || !database->clone_local_connection(*flush_database, static_cast<unsigned>(port))) return false;
    MySQL* const original = database;
    database = flush_database.get();
    if (!Sql(database, "SET SESSION lock_wait_timeout=2") || !Sql(database,
        "SELECT @@datadir,@@version,DATABASE(),CONNECTION_ID(),@@GLOBAL.innodb_flush_log_at_trx_commit,@@autocommit") ||
        database->get_n_rows() != 1 || !database->fetch()) return false;
    std::string path, version, schema;
    unsigned long long connection = 0u, innodb_flush = 0u, autocommit = 0u;
    if (!Text(database, 0, 1024u, path) || !Text(database, 1, 100u, version) || version != "5.5.27" ||
        !Text(database, 2, 29u, schema) || !Identifier(schema) ||
        schema != original_schema || path != original_path || version != original_version ||
        !database->get_ulonglong(3, connection) || !connection ||
        !database->get_ulonglong(4, innodb_flush) || innodb_flush != 1u ||
        !database->get_ulonglong(5, autocommit) || autocommit != 1u) return false;
    // This newly opened session has executed no BEGIN, writes or LOCK TABLES.
    // It cannot implicitly commit the original caller's journal transaction.
    if (!Connection(database, connection)) return false;
    uint32_t myisam = 0u;
    std::string names;
    for (size_t i = 0; i < sizeof(tables) / sizeof(tables[0]); ++i) {
        if (!(mask & tables[i].bit)) continue;
        const std::string name(tables[i].name);
        std::string engine;
        if (!Sql(database, "SELECT ENGINE FROM information_schema.TABLES WHERE TABLE_SCHEMA='" + schema +
            "' AND TABLE_NAME='" + name + "' LIMIT 2") || database->get_n_rows() != 1 || !database->fetch() ||
            !Text(database, 0, 20u, engine) || (engine != "MyISAM" && engine != "InnoDB") ||
            !Connection(database, connection)) return false;
        if (engine == "MyISAM") {
            myisam |= tables[i].bit;
            if (!names.empty()) names += ',';
            names += '`' + schema + "`.`" + name + '`';
        }
    }
    if (!myisam) return Connection(database, connection) && Connection(original, original_connection);
    if (!Sql(database, "FLUSH NO_WRITE_TO_BINLOG TABLES " + names) || !Connection(database, connection) ||
        !SyncClosedMyisamFiles(path, schema, myisam)) return false;
    return Connection(database, connection) && Connection(original, original_connection);
}

}  // namespace gm_legacy_durability
