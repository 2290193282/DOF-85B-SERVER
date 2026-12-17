#include "dfbridge/bridge_core.hpp"
#include "dfbridge/channel_info.hpp"
#include "dfbridge/config.hpp"
#include "dfbridge/protocol.hpp"
#include "dfbridge/repository.hpp"
#include "dfbridge/script_thread.hpp"

#include <atomic>
#include <cassert>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>

namespace {

dfbridge::ChannelSnapshot Fixture() {
    dfbridge::ChannelSnapshot snapshot;
    snapshot.script_version = "60";
    snapshot.dungeons = {
        {"zombie", "<4::channel_info_dname_18>", {3100, 3101}},
        {"tournament", "<4::channel_info_dname_19>", {}},
        {"raid", "<4::chn_channel_info_016>", {210}},
    };
    for (int channel = 186; channel <= 188; ++channel) {
        dfbridge::ChannelRow row;
        row.server_group = 17;
        row.is_use = true;
        row.channel_number = channel;
        row.channel_name = "<4::channel_info_cname_17" + std::to_string(channel - 185) + ">";
        row.channel_kind = dfbridge::kZombieChannelKind;
        row.kind_name = "zombie";
        snapshot.channels.push_back(row);
    }
    dfbridge::ChannelRow tournament;
    tournament.server_group = 98;
    tournament.is_use = true;
    tournament.channel_number = 164;
    tournament.channel_name = "<4::channel_info_cname_515>";
    tournament.channel_kind = dfbridge::kTournamentChannelKind;
    tournament.kind_name = "tournament";
    snapshot.channels.push_back(tournament);
    dfbridge::ChannelRow raid;
    raid.server_group = 98;
    raid.is_use = true;
    raid.channel_number = 165;
    raid.channel_name = "<4::channel_info_cname_516>";
    raid.channel_kind = dfbridge::kRaidChannelKind;
    raid.kind_name = "raid";
    snapshot.channels.push_back(raid);
    snapshot.gc_groups = {{"siroco", 4000}};
    return snapshot;
}

class HookRepository final : public dfbridge::IDChannelRepository {
public:
    HookRepository() : snapshot(Fixture()) {}

    void WorkerEnter() override {
        ++entered;
        const int current = ++active;
        int observed = max_active.load();
        while (current > observed &&
               !max_active.compare_exchange_weak(observed, current)) {
        }
    }

    void WorkerLeave() noexcept override {
        --active;
        ++left;
    }

    dfbridge::ChannelSnapshot LoadSnapshot() override {
        return snapshot;
    }

    std::string ReadScriptVersion() override {
        return "60";
    }

    std::atomic<int> entered{0};
    std::atomic<int> left{0};
    std::atomic<int> active{0};
    std::atomic<int> max_active{0};
    dfbridge::ChannelSnapshot snapshot;
};

std::string AuthoritativeInlineCrlfFixture() {
    return
        "[dungeon]\r\n"
        "`[tournament]`\r\n"
        "`<4::channel_info_dname_19>`\r\n"
        "[/dungeon]\r\n\r\n"
        "[dungeon]\r\n"
        "`[zombie]`\r\n"
        "`<4::channel_info_dname_18>`\r\n"
        "3101 ``\r\n"
        "3100\r\n"
        "[/dungeon]\r\n\r\n"
        "[dungeon]\r\n"
        "`[raid]`\r\n"
        "`<4::chn_channel_info_016>`\r\n"
        "210\r\n"
        "[/dungeon]\r\n\r\n"
        "[server] 98\r\n"
        "164 `<4::channel_info_cname_515>` 20 `[tournament]` 0 0 0 0 0 0 0 0 0 0 0 ``\r\n"
        "165 `<4::channel_info_cname_516>` 23 `[raid]` 0 0 0 0 0 0 0 0 0 0 0 ``\r\n"
        "[/server]\r\n\r\n"
        "[server] 17\r\n"
        "188 `<4::channel_info_cname_173>` 19 `[zombie]` 0.0 0 0 0 0 0 0 0 0 0 0 ``\r\n"
        "187 `<4::channel_info_cname_172>` 19 `[zombie]` 0 0 0 0 0 0 0 0 0 0 0 ``\r\n"
        "186 `<4::channel_info_cname_171>` 19 `[zombie]` 0 0 0 0 0 0 0 0 0 0 0 ``\r\n"
        "[/server]";
}

void WriteBinaryFile(const char* path, const std::string& bytes) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    assert(output.good());
}

bool IsNativeQuotedName(const std::string& token) {
    return token.size() >= 2 && token.front() == '`' && token.back() == '`' &&
           token.find('`', 1) == token.size() - 1;
}

bool NativeQuotedFieldsAccept(const std::string& text) {
    // Independent check of the native 0x769320 badflag gates relevant to
    // this regression: quoted dungeon metadata and all 16 server tokens.
    // Full block/numeric/classification checks remain in ChannelInfoParser.
    std::istringstream input(text);
    bool in_server = false;
    bool server_number_pending = false;
    int dungeon_metadata_pending = 0;
    std::size_t server_rows = 0;
    for (std::string line; std::getline(input, line);) {
        std::istringstream line_stream(line);
        std::vector<std::string> tokens;
        while (line_stream >> std::ws && line_stream.peek() != EOF) {
            std::string token;
            if (line_stream.peek() == '`') {
                line_stream.get();
                if (!std::getline(line_stream, token, '`') || line_stream.eof()) return false;
                const int following = line_stream.peek();
                if (following != EOF &&
                    !std::isspace(static_cast<unsigned char>(following))) return false;
                tokens.push_back("`" + token + "`");
            } else {
                if (!(line_stream >> token) || token.find('`') != std::string::npos) return false;
                tokens.push_back(token);
            }
        }
        if (tokens.empty()) continue;
        if (dungeon_metadata_pending != 0) {
            if (tokens.size() != 1 || !IsNativeQuotedName(tokens[0])) return false;
            --dungeon_metadata_pending;
            continue;
        }
        if (tokens[0] == "[dungeon]") {
            dungeon_metadata_pending = 2;
        } else if (tokens[0] == "[server]") {
            in_server = true;
            server_number_pending = tokens.size() == 1;
        } else if (tokens[0] == "[/server]") {
            in_server = false;
        } else if (server_number_pending) {
            if (tokens.size() != 1) return false;
            server_number_pending = false;
        } else if (in_server) {
            if (tokens.size() != 16 || !IsNativeQuotedName(tokens[1]) ||
                !IsNativeQuotedName(tokens[3]) || tokens[15] != "``") return false;
            ++server_rows;
        }
    }
    return server_rows != 0 && dungeon_metadata_pending == 0 && !server_number_pending;
}

std::string ReplaceFirst(std::string value, const std::string& from,
                         const std::string& to) {
    const std::size_t offset = value.find(from);
    assert(offset != std::string::npos);
    value.replace(offset, from.size(), to);
    return value;
}

void RequireParserRejects(const std::string& text) {
    bool rejected = false;
    try {
        (void)dfbridge::ChannelInfoParser().Parse(text);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    assert(rejected);
}

void TestRenderAndParse() {
    const auto fixture = Fixture();
    const dfbridge::ChannelInfoWriter writer;
    const auto text = writer.Render(fixture);
    assert(text.find("[server]\n17\n") != std::string::npos);
    assert(text.find("186   `<4::channel_info_cname_171>`   19   `[zombie]`") !=
           std::string::npos);
    assert(text.find("165   `<4::channel_info_cname_516>`   23   `[raid]`") !=
           std::string::npos);
    assert(text.find("   21   ") == std::string::npos);
    assert(text.find("   22   ") == std::string::npos);

    const dfbridge::ChannelInfoParser parser;
    const auto parsed = parser.Parse(text);
    const auto counts = dfbridge::CountSnapshot(parsed);
    assert(counts.dungeon_groups == 3);
    assert(counts.dungeon_ids == 3);
    assert(counts.channels == 5);
    assert(counts.server_groups == 2);

    const std::string official_form =
        "[dungeon]\n`[zombie]`\n`<4::channel_info_dname_18>`\n3100\n[/dungeon]\n\n"
        "[server] 17\n"
        "186 `<4::channel_info_cname_171>` 19 `[zombie]` 0 0 0 0 0 0 0 0 0 0 0 ``\n"
        "[/server]\n";
    const auto official = parser.Parse(official_form);
    assert(official.channels.size() == 1);
    assert(official.channels[0].server_group == 17);
    assert(official.channels[0].channel_kind == 19);

    bool truncated_rejected = false;
    try {
        parser.Parse(official_form.substr(0, official_form.find("[/server]")));
    } catch (const std::runtime_error&) {
        truncated_rejected = true;
    }
    assert(truncated_rejected);

    for (const std::int32_t unsupported_kind : {21, 24}) {
        std::string unsupported = official_form;
        const std::size_t kind_offset = unsupported.find(" 19 `[zombie]`");
        assert(kind_offset != std::string::npos);
        unsupported.replace(kind_offset, 4, " " + std::to_string(unsupported_kind) + " ");
        bool kind_rejected = false;
        try {
            parser.Parse(unsupported);
        } catch (const std::runtime_error&) {
            kind_rejected = true;
        }
        assert(kind_rejected);
    }
}

void TestSupportedChannelKinds() {
    for (std::int32_t kind = 0; kind <= 20; ++kind) {
        assert(dfbridge::IsSupportedChannelKind(kind));
    }
    assert(!dfbridge::IsSupportedChannelKind(-1));
    assert(!dfbridge::IsSupportedChannelKind(21));
    assert(dfbridge::IsSupportedChannelKind(22));
    assert(dfbridge::IsSupportedChannelKind(23));
    assert(!dfbridge::IsSupportedChannelKind(24));
    assert(static_cast<std::int32_t>(dfbridge::ChannelKind::IntegratedWorld) == 22);
    assert(static_cast<std::int32_t>(dfbridge::ChannelKind::Raid) == 23);

    for (const std::int32_t unsupported_kind : {21, 24}) {
        auto fixture = Fixture();
        fixture.channels[0].channel_kind = unsupported_kind;
        bool rejected = false;
        try {
            dfbridge::ValidateSnapshot(fixture);
        } catch (const std::runtime_error&) {
            rejected = true;
        }
        assert(rejected);

        fixture.channels[0].is_use = false;
        rejected = false;
        try {
            dfbridge::ValidateSnapshot(fixture);
        } catch (const std::runtime_error&) {
            rejected = true;
        }
        assert(rejected);
    }

    dfbridge::ValidateSnapshot(Fixture());
}

void TestNativeQuotedScriptContract() {
    const dfbridge::ChannelInfoWriter writer;
    const auto fixture = Fixture();
    const std::string valid = writer.Render(fixture);
    assert(NativeQuotedFieldsAccept(valid));
    assert(NativeQuotedFieldsAccept(AuthoritativeInlineCrlfFixture()));

    // Plain DB text and already quoted DB text serialize identically.
    auto quoted = fixture;
    for (auto& dungeon : quoted.dungeons) {
        dungeon.kind_name = "`[" + dungeon.kind_name + "]`";
        dungeon.display_name = "`" + dungeon.display_name + "`";
    }
    for (auto& row : quoted.channels) {
        row.channel_name = "`" + row.channel_name + "`";
        row.kind_name = "`[" + row.kind_name + "]`";
    }
    assert(writer.Render(quoted) == valid);
    assert(dfbridge::ChannelSnapshotsSemanticallyEquivalent(
        dfbridge::ChannelInfoParser().Parse(valid), fixture));

    // Native sub_763480 reads from an opening backtick through the closing
    // backtick, including spaces.  These remain one name token in a row.
    auto spaced = fixture;
    spaced.channels[0].channel_name = "Public World Channel";
    spaced.dungeons[0].display_name = "Public World";
    const std::string spaced_script = writer.Render(spaced);
    assert(NativeQuotedFieldsAccept(spaced_script));
    const auto spaced_parsed = dfbridge::ChannelInfoParser().Parse(spaced_script);
    assert(dfbridge::ChannelSnapshotsSemanticallyEquivalent(spaced_parsed, spaced));
    assert(spaced_parsed.channels[0].channel_name == "Public World Channel");
    auto quoted_spaced = spaced;
    quoted_spaced.channels[0].channel_name = "`Public World Channel`";
    assert(writer.Render(quoted_spaced) == spaced_script);

    const std::string float_dungeon_id = ReplaceFirst(valid, "3100\n", "3100.0 ``\n");
    assert(dfbridge::ChannelSnapshotsSemanticallyEquivalent(
        dfbridge::ChannelInfoParser().Parse(float_dungeon_id), fixture));

    std::vector<std::string> mutants;
    mutants.push_back(ReplaceFirst(valid, "`[zombie]`\n", "[zombie]\n"));
    mutants.push_back(ReplaceFirst(valid, "`<4::channel_info_dname_18>`",
                                   "<4::channel_info_dname_18>"));
    mutants.push_back(ReplaceFirst(valid, "`<4::channel_info_cname_171>`",
                                   "<4::channel_info_cname_171>"));
    mutants.push_back(ReplaceFirst(valid, "   `[zombie]`", "   [zombie]"));
    mutants.push_back(ReplaceFirst(valid, "   ``\n", "\n"));
    mutants.push_back(ReplaceFirst(valid, "   ``\n", "   ``   ``\n"));
    mutants.push_back(ReplaceFirst(valid, "   ``\n", "   `\n"));
    mutants.push_back(ReplaceFirst(valid, "`<4::channel_info_cname_171>`",
                                   "`Public World`extra"));
    mutants.push_back(ReplaceFirst(valid, "`<4::channel_info_cname_171>`",
                                   "extra`Public World`"));
    for (const auto& mutant : mutants) {
        assert(!NativeQuotedFieldsAccept(mutant));
        RequireParserRejects(mutant);
    }

    for (const std::string invalid : {"bad`name", "bad\nname", "bad\rname"}) {
        for (int field = 0; field != 4; ++field) {
            auto bad = fixture;
            if (field == 0) bad.dungeons[0].kind_name = invalid;
            if (field == 1) bad.dungeons[0].display_name = invalid;
            if (field == 2) bad.channels[0].channel_name = invalid;
            if (field == 3) bad.channels[0].kind_name = invalid;
            bool rejected = false;
            try {
                (void)writer.Render(bad);
            } catch (const std::runtime_error&) {
                rejected = true;
            }
            assert(rejected);
        }
    }

    // Old writer bytes must not survive the semantic-cache preservation
    // path, even though all 15 DB business fields are still unchanged.
    const char* path = "dfbridge_invalid_native_cache_test.etc";
    HookRepository repository;
    dfbridge::ScriptCache cache;
    dfbridge::ScriptThread reload(repository, cache, path, std::chrono::milliseconds(1));
    for (const auto& mutant : mutants) {
        WriteBinaryFile(path, mutant);
        reload.ReloadOnce();
        assert(dfbridge::ReadChannelInfoFile(path) == valid);
        assert(cache.Script() == valid && NativeQuotedFieldsAccept(cache.Script()));
    }
    // A valid spaced-name cache also keeps its noncanonical CRLF bytes;
    // it must not be regenerated on each reload after tokenization succeeds.
    std::string spaced_crlf;
    for (const char value : spaced_script) {
        if (value == '\n') spaced_crlf += '\r';
        spaced_crlf += value;
    }
    repository.snapshot = spaced;
    WriteBinaryFile(path, spaced_crlf);
    reload.ReloadOnce();
    assert(dfbridge::ReadChannelInfoFile(path) == spaced_crlf);
    assert(cache.Script() == spaced_crlf);
    std::remove(path);
}

void TestClassificationClosure() {
    auto missing_raid = Fixture();
    missing_raid.dungeons.pop_back();
    bool rejected = false;
    try {
        dfbridge::ValidateSnapshot(missing_raid);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    assert(rejected);

    auto empty_raid = Fixture();
    empty_raid.dungeons.back().dungeon_ids.clear();
    rejected = false;
    try {
        dfbridge::ValidateSnapshot(empty_raid);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    assert(rejected);

    auto fake_none = Fixture();
    fake_none.dungeons.push_back({"none", "none", {}});
    rejected = false;
    try {
        dfbridge::ValidateSnapshot(fake_none);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    assert(rejected);

    auto trade_group = Fixture();
    trade_group.channels.front().channel_kind =
        static_cast<std::int32_t>(dfbridge::ChannelKind::TradeAuction);
    trade_group.channels.front().kind_name = "trade";
    rejected = false;
    try {
        dfbridge::ValidateSnapshot(trade_group);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    assert(rejected);

    const std::string source = AuthoritativeInlineCrlfFixture();
    const std::size_t raid_begin = source.find("[dungeon]\r\n`[raid]`");
    const std::size_t raid_end = source.find("[/dungeon]\r\n\r\n", raid_begin);
    assert(raid_begin != std::string::npos && raid_end != std::string::npos);
    std::string parser_missing_raid = source;
    parser_missing_raid.erase(
        raid_begin, raid_end + std::strlen("[/dungeon]\r\n\r\n") - raid_begin);
    rejected = false;
    try {
        (void)dfbridge::ChannelInfoParser().Parse(parser_missing_raid);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    assert(rejected);
}

void TestIntegratedWorldPublication() {
    auto fixture = Fixture();
    dfbridge::ChannelRow integrated_world;
    integrated_world.server_group = 1;
    integrated_world.is_use = true;
    integrated_world.channel_number = 202;
    integrated_world.channel_name = "integrated_world_test";
    integrated_world.channel_kind = dfbridge::kIntegratedWorldChannelKind;
    integrated_world.kind_name = "none";
    fixture.channels.push_back(integrated_world);
    fixture.gc_groups = {{"cain", 2000}};
    dfbridge::ValidateSnapshot(fixture);

    const dfbridge::ChannelInfoWriter writer;
    const dfbridge::ChannelInfoParser parser;
    const std::string script = writer.Render(fixture);
    assert(script.find("202   `integrated_world_test`   22   `[none]`") != std::string::npos);
    const dfbridge::ChannelSnapshot parsed = parser.Parse(script);
    assert(dfbridge::ChannelSnapshotsSemanticallyEquivalent(parsed, fixture));
    bool public_found = false;
    bool raid_found = false;
    for (const auto& row : parsed.channels) {
        if (row.channel_number == 202) {
            public_found = row.server_group == 1 && row.channel_kind == 22 &&
                           dfbridge::NormalizeKindName(row.kind_name) == "none";
        }
        if (row.channel_number == 165) raid_found = row.channel_kind == 23;
    }
    assert(public_found && raid_found);

    auto disabled = fixture;
    disabled.channels.back().is_use = false;
    assert(writer.Render(disabled).find("integrated_world_test") == std::string::npos);
    auto undefined_group = fixture;
    undefined_group.channels.back().kind_name = "undefined";
    bool rejected = false;
    try {
        dfbridge::ValidateSnapshot(undefined_group);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    assert(rejected);

    // The valid type-22 script row and its normal Game advertisement use
    // the existing endpoint-only MSG2; no PvP routing or extra wire field.
    const auto wire = dfbridge::wire::MakeChannelUpdate(
        1202, 1, integrated_world.channel_number, 1000, 2, "127.0.0.1", 10202);
    assert(wire.size() == 51u);
    dfbridge::wire::CsUpdateChannelInfo update{};
    std::memcpy(&update, wire.data(), sizeof(update));
    dfbridge::ChannelRegistry registry(fixture.gc_groups);
    assert(registry.UpdateGameServer(update));
    const auto endpoints = registry.GameServers();
    assert(endpoints.size() == 1 && registry.GameServerCount(0) == 1);
    assert(endpoints[0].gc_no == 1202 && endpoints[0].channel_no == 202 &&
           endpoints[0].channel_name == "#ch.202" && endpoints[0].group == 1 &&
           endpoints[0].ip == "127.0.0.1" && endpoints[0].port == 10202);
    const auto forwarded = dfbridge::wire::MakeChannelUpdate(
        endpoints[0].gc_no, endpoints[0].group, endpoints[0].channel_no,
        endpoints[0].max_users, endpoints[0].current_users,
        endpoints[0].ip, endpoints[0].port);
    assert(forwarded == wire);
    update.gc_no = 2000;  // boundary itself does not belong to the group
    assert(!registry.UpdateGameServer(update));
    update.gc_no = 1202;
    update.port = 0;
    assert(!registry.UpdateGameServer(update));
    assert(registry.GameServerCount(0) == 1);
}

void TestWire() {
    const auto version = dfbridge::wire::MakeVersionResponse("60", "60");
    assert(version.size() == sizeof(dfbridge::wire::ScCheckScriptVersion));
    const auto* version_packet =
        reinterpret_cast<const dfbridge::wire::ScCheckScriptVersion*>(version.data());
    assert(version_packet->header.classification == 124);
    assert(version_packet->header.msg_no == 6);
    assert(version_packet->is_valid_version == 1);

    const std::string script = "[server]\n17\n[/server]";
    const auto script_packet = dfbridge::wire::MakeScriptResponse(script);
    assert(script_packet.size() == sizeof(dfbridge::wire::PacketHeader) + script.size());
    const auto* script_header =
        reinterpret_cast<const dfbridge::wire::PacketHeader*>(script_packet.data());
    assert(script_header->msg_no == 10);
    assert(script_header->length == script_packet.size());

    const auto gc_packet = dfbridge::wire::MakeGcInfoResponse({{"siroco", 4000}});
    assert(gc_packet.size() == sizeof(dfbridge::wire::ScGetGcInfo) +
                                   sizeof(dfbridge::wire::ServerGcInfo));
    const auto* gc_header =
        reinterpret_cast<const dfbridge::wire::ScGetGcInfo*>(gc_packet.data());
    assert(gc_header->header.msg_no == 14);
    assert(gc_header->count == 1);

    const auto update =
        dfbridge::wire::MakeChannelUpdate(3186, 0, 186, 1000, 10, "127.0.0.1", 7000);
    assert(update.size() == sizeof(dfbridge::wire::CsUpdateChannelInfo));
    const auto* update_packet =
        reinterpret_cast<const dfbridge::wire::CsUpdateChannelInfo*>(update.data());
    assert(update_packet->header.classification == 123);
    assert(update_packet->header.msg_no == 2);
    assert(update_packet->group == 0);
    assert(update_packet->gc_no == 3186);

    dfbridge::wire::PacketHeader legacy_request =
        dfbridge::wire::MakeHeader(7, dfbridge::wire::kCsCheckScriptVersion,
                                   sizeof(dfbridge::wire::CsCheckScriptVersion));
    assert(dfbridge::wire::ClassifyTcpRequest(legacy_request) ==
           dfbridge::wire::TcpRequestKind::CheckScriptVersion);
    assert(version_packet->header.msg_no == dfbridge::wire::kScCheckScriptVersion);
    legacy_request.msg_no = dfbridge::wire::kCsGetScript;
    legacy_request.length = sizeof(dfbridge::wire::PacketHeader);
    assert(dfbridge::wire::ClassifyTcpRequest(legacy_request) ==
           dfbridge::wire::TcpRequestKind::GetScript);
    assert(script_header->msg_no == dfbridge::wire::kScGetScript);
    legacy_request.msg_no = dfbridge::wire::kCsGetGcInfo;
    assert(dfbridge::wire::ClassifyTcpRequest(legacy_request) ==
           dfbridge::wire::TcpRequestKind::GetGcInfo);
    assert(gc_header->header.msg_no == dfbridge::wire::kScGetGcInfo);

    dfbridge::wire::CsUpdateChannelInfo alternate_category = *update_packet;
    alternate_category.header.classification = 7;
    assert(dfbridge::wire::IsChannelUpdatePacket(
        alternate_category.header, sizeof(alternate_category)));
}

void TestFrameDecoder() {
    const auto first = dfbridge::wire::MakeVersionResponse("60", "60");
    const auto second = dfbridge::wire::MakeScriptResponse("abc");
    dfbridge::wire::FrameDecoder decoder;
    std::vector<std::vector<std::uint8_t>> frames;
    std::string error;
    assert(decoder.Push(first.data(), 5, &frames, &error));
    assert(frames.empty());
    assert(decoder.BufferedSize() == 5);

    std::vector<std::uint8_t> tail(first.begin() + 5, first.end());
    tail.insert(tail.end(), second.begin(), second.end());
    assert(decoder.Push(tail.data(), tail.size(), &frames, &error));
    assert(frames.size() == 2);
    assert(frames[0] == first);
    assert(frames[1] == second);
    assert(decoder.BufferedSize() == 0);

    dfbridge::wire::PacketHeader invalid{};
    invalid.length = 10;
    frames.clear();
    assert(!decoder.Push(reinterpret_cast<const std::uint8_t*>(&invalid), sizeof(invalid),
                         &frames, &error));
    assert(!error.empty());

    dfbridge::wire::PacketHeader old_game =
        dfbridge::wire::MakeHeader(7, dfbridge::wire::kCsCheckScriptVersion,
                                   sizeof(dfbridge::wire::PacketHeader));
    assert(dfbridge::wire::ClassifyTcpRequest(old_game) ==
           dfbridge::wire::TcpRequestKind::CheckScriptVersion);
    old_game.msg_no = 1;
    assert(dfbridge::wire::ClassifyTcpRequest(old_game) ==
           dfbridge::wire::TcpRequestKind::Unknown);
    old_game.msg_no = 11;
    assert(dfbridge::wire::ClassifyTcpRequest(old_game) ==
           dfbridge::wire::TcpRequestKind::Unknown);

    decoder.Reset();
    frames.clear();
    old_game.length = sizeof(old_game);
    assert(decoder.Push(reinterpret_cast<const std::uint8_t*>(&old_game),
                        sizeof(old_game), &frames, &error));
    assert(frames.size() == 1);  // unknown/non-123 is still a valid length frame
}

void TestConfig() {
    const std::string text =
        "[server]\r\n"
        "max_client = 1000 # production ceiling\r\n"
        "this_ip = 192.168.200.131\r\n"
        "this_tcp_port = 7000\r\n"
        "this_udp_port = 7000\r\n"
        "[DB]\r\n"
        "db_ip = 127.0.0.1\r\n"
        "db_name = d_channel\r\n"
        "db_id = game\r\n"
        "db_pwd = \"secret#value\"\r\n";
    const dfbridge::BridgeConfig config =
        dfbridge::BridgeConfigParser().Parse(text, "bridge");
    assert(config.instance_name == "bridge");
    assert(config.max_client == 1000);
    assert(config.tcp_port == 7000);
    assert(config.udp_port == 7000);
    assert(config.db_port == 3306);
    assert(config.db_password == "secret#value");
    assert(dfbridge::IsValidInstanceName("bridge_01"));
    assert(!dfbridge::IsValidInstanceName("../bridge"));

    bool missing_rejected = false;
    try {
        dfbridge::BridgeConfigParser().Parse("[server]\nthis_tcp_port=7000\n", "bridge");
    } catch (const std::runtime_error&) {
        missing_rejected = true;
    }
    assert(missing_rejected);
}

void TestRepositoryWorkerHooksAndReloadCommit() {
    const char* worker_output = "dfbridge_worker_hook_test.etc";
    HookRepository repository;
    dfbridge::ScriptCache cache;
    {
        dfbridge::ScriptThread thread(repository, cache, worker_output,
                                      std::chrono::milliseconds(1));
        thread.Start();
        for (int i = 0; i < 100 && repository.entered.load() == 0; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        thread.Stop();
    }
    assert(repository.entered.load() == 1);
    assert(repository.left.load() == 1);
    assert(repository.active.load() == 0);
    assert(repository.max_active.load() == 1);
    std::remove(worker_output);

    const char* retry_output = "dfbridge_reload_commit_test.etc";
    dfbridge::ScriptCache retry_cache;
    retry_cache.Replace("59", "old", std::vector<dfbridge::GcGroup>());
    dfbridge::ScriptThread retry(
        repository, retry_cache, retry_output, std::chrono::milliseconds(1),
        [](const std::string&, const std::vector<dfbridge::GcGroup>&) {
            throw std::runtime_error("injected reload sink failure");
        });
    bool callback_failed = false;
    try {
        retry.ReloadOnce();
    } catch (const std::runtime_error&) {
        callback_failed = true;
    }
    assert(callback_failed);
    assert(retry_cache.Version() == "59");
    assert(retry_cache.Script() == "old");
    std::remove(retry_output);
}

void TestSemanticPreservesAuthoritativeBytes() {
    const char* output_path = "dfbridge_semantic_preserve_test.etc";
    const std::string authoritative = AuthoritativeInlineCrlfFixture();
    const dfbridge::ChannelInfoParser parser;
    dfbridge::ChannelSnapshot parsed = parser.Parse(authoritative);
    const dfbridge::ChannelSnapshot database = Fixture();
    assert(dfbridge::ChannelSnapshotsSemanticallyEquivalent(parsed, database));

    dfbridge::ChannelRow unsupported;
    unsupported.server_group = 17;
    unsupported.is_use = true;
    unsupported.channel_number = 999;
    unsupported.channel_name = "unsupported";
    unsupported.channel_kind = 21;
    unsupported.kind_name = "unsupported";
    parsed.channels.push_back(unsupported);
    assert(!dfbridge::ChannelSnapshotsSemanticallyEquivalent(parsed, database));
    parsed.channels.back().channel_kind = 24;
    assert(!dfbridge::ChannelSnapshotsSemanticallyEquivalent(parsed, database));
    parsed.channels.pop_back();

    WriteBinaryFile(output_path, authoritative);
    HookRepository repository;
    dfbridge::ScriptCache cache;
    dfbridge::ScriptThread preserve(repository, cache, output_path,
                                    std::chrono::milliseconds(1));
    preserve.ReloadOnce();
    assert(dfbridge::ReadChannelInfoFile(output_path) == authoritative);
    assert(cache.Script() == authoritative);
    assert(cache.Version() == "60");
    assert(cache.GcGroups().size() == database.gc_groups.size());

    repository.snapshot.channels[0].exp_rate = 1.0;
    preserve.ReloadOnce();
    const std::string rewritten = dfbridge::ReadChannelInfoFile(output_path);
    assert(rewritten != authoritative);
    assert(dfbridge::ChannelSnapshotsSemanticallyEquivalent(
        parser.Parse(rewritten), repository.snapshot));
    assert(cache.Script() == rewritten);
    std::remove(output_path);
}

void TestRegistry() {
    std::vector<dfbridge::GcGroup> groups;
    dfbridge::GcGroup siroco;
    siroco.group_name = "siroco";
    siroco.upper_gc_no = 4000;
    groups.push_back(siroco);
    dfbridge::ChannelRegistry registry(groups);
    std::size_t group = 99;
    assert(registry.ResolveGcGroupIndex(3186, &group));
    assert(group == 0);

    dfbridge::wire::CsUpdateChannelInfo update{};
    update.gc_no = 3186;
    update.group = 17;  // Original bridge intentionally resolves by gc_no instead.
    update.channel_no = 186;
    update.max_user_num = 1000;
    update.cur_user_num = 1;
    std::strcpy(update.server_ip, "127.0.0.1");
    update.port = 7000;
    assert(registry.UpdateGameServer(update));
    assert(registry.GameServerCount(0) == 1);
    assert(registry.GameServers().size() == 1);

    registry.SetGcGroups({{"siroco", 4000}});
    assert(registry.GameServerCount(0) == 1);  // identical map preserves state
    registry.SetGcGroups({{"renamed-siroco", 4000}});
    assert(registry.GameServerCount(0) == 0);  // name change invalidates index map
    assert(registry.UpdateGameServer(update));
    registry.SetGcGroups({{"renamed-siroco", 4100}});
    assert(registry.GameServerCount(0) == 0);  // upper boundary change clears state
    assert(registry.UpdateGameServer(update));

    dfbridge::ChannelRegistry reordered(
        {{"later", 5000}, {"siroco", 4000}});
    assert(reordered.UpdateGameServer(update));
    reordered.SetGcGroups({{"siroco", 4000}, {"later", 5000}});
    assert(reordered.GameServerCount(0) == 1);  // input order alone is not a change

    dfbridge::wire::CsNoticeChannelServer notice{};
    notice.id = 1;
    notice.port = 7001;
    std::strcpy(notice.server_ip, "127.0.0.1");
    assert(registry.RegisterChannelServer(notice));
    assert(registry.ChannelServerCount() == 1);

    const auto future = std::chrono::system_clock::now() + std::chrono::seconds(21);
    const auto game_expired = registry.ExpireStale(future);
    assert(game_expired.game_servers == 1);
    assert(game_expired.channel_servers == 0);
    assert(registry.GameServerCount(0) == 0);

    const auto far_future = std::chrono::system_clock::now() + std::chrono::seconds(201);
    const auto channel_expired = registry.ExpireStale(far_future);
    assert(channel_expired.channel_servers == 1);
    assert(registry.ChannelServerCount() == 0);
}

}  // namespace

int main() {
    TestRenderAndParse();
    TestSupportedChannelKinds();
    TestNativeQuotedScriptContract();
    TestClassificationClosure();
    TestIntegratedWorldPublication();
    TestWire();
    TestFrameDecoder();
    TestConfig();
    TestRepositoryWorkerHooksAndReloadCommit();
    TestSemanticPreservesAuthoritativeBytes();
    TestRegistry();
    assert(dfbridge::RestoredProtocolTable().size() == 5);
    std::cout << "dfbridge tests passed\n";
    return 0;
}
