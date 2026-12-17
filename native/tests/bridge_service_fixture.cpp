#include "dfbridge/repository.hpp"
#include "dfbridge/channel_info.hpp"
#include <iostream>

namespace dfbridge {
namespace {
class FixtureRepository : public IDChannelRepository {
public:
    std::string ReadScriptVersion() override { return "60"; }
    ChannelSnapshot LoadSnapshot() override {
        ChannelSnapshot result = ChannelInfoParser().Parse(ReadChannelInfoFile("./cfg/channel_info.etc"));
        result.script_version = "60";
        result.gc_groups = {{"cain", 4000}};
        return result;
    }
};
}
std::unique_ptr<IDChannelRepository> MakeMysqlRepository(MysqlConfig) {
    std::cerr << "TEST ONLY: local fixture repository, no database connection\n";
    return std::unique_ptr<IDChannelRepository>(new FixtureRepository);
}
}
