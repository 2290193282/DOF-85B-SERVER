#include "channel/script_store.hpp"

#include <cassert>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {

dnf::channel::Bytes ReadBytes(const char* path) {
    std::ifstream input(path, std::ios::binary);
    assert(input.good());
    return dnf::channel::Bytes(std::istreambuf_iterator<char>(input),
                               std::istreambuf_iterator<char>());
}

dnf::channel::Bytes TextBytes(const std::string& text) {
    return dnf::channel::Bytes(text.begin(), text.end());
}

bool Validate(const std::string& text) {
    std::vector<dnf::channel::ChannelTableRow> rows;
    dnf::channel::ChannelScriptStats stats;
    std::string error;
    return dnf::channel::ScriptStore::ValidateChannelScript(
        TextBytes(text), &rows, &stats, &error);
}

}  // namespace

int main(int argc, char** argv) {
    assert(argc == 2);
    const dnf::channel::Bytes source = ReadBytes(argv[1]);
    std::vector<dnf::channel::ChannelTableRow> rows;
    dnf::channel::ChannelScriptStats stats;
    std::string error;
    assert(dnf::channel::ScriptStore::ValidateChannelScript(
        source, &rows, &stats, &error));
    assert(stats.dungeon_groups == 16u);
    assert(stats.dungeon_mappings == 61u);
    assert(stats.channel_rows == 14u);

    bool ordinary_found = false;
    bool trade_found = false;
    bool raid_found = false;
    bool integrated_world_found = false;
    for (std::vector<dnf::channel::ChannelTableRow>::const_iterator row =
             rows.begin();
         row != rows.end(); ++row) {
        if (row->channel_no == 6) {
            trade_found = row->channel_type == 3 &&
                          row->dungeon_group == "none";
        } else if (row->channel_no == 11) {
            ordinary_found = row->server_group == 1;
        } else if (row->channel_no == 201) {
            raid_found = row->server_group == 1 &&
                         row->channel_type == 23 &&
                         row->dungeon_group == "raid";
        } else if (row->channel_no == 202) {
            integrated_world_found = row->server_group == 1 &&
                                     row->channel_type == 22 &&
                                     row->dungeon_group == "none";
        }
    }
    assert(ordinary_found && trade_found && raid_found && integrated_world_found);

    const std::string missing_raid =
        "[dungeon]\n`[test]`\ntest\n1\n[/dungeon]\n"
        "[server]\n1\n"
        "201 raid 23 `[raid]` 5 0 0 0 0 0 0 0 0 0 0\n"
        "[/server]\n";
    assert(!Validate(missing_raid));

    const std::string empty_raid =
        "[dungeon]\n`[raid]`\nraid\n[/dungeon]\n"
        "[server]\n1\n"
        "201 raid 23 `[raid]` 5 0 0 0 0 0 0 0 0 0 0\n"
        "[/server]\n";
    assert(!Validate(empty_raid));

    const std::string fake_trade =
        "[dungeon]\n`[trade]`\ntrade\n1\n[/dungeon]\n"
        "[server]\n1\n"
        "6 trade 3 `[trade]` 0 0 0 0 0 0 0 0 0 0 0\n"
        "[/server]\n";
    assert(!Validate(fake_trade));
    return 0;
}
