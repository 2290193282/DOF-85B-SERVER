#include "channel/channel_client.hpp"
#include "channel/legacy_codec.hpp"
#include <zlib.h>
#include <array>
#include <chrono>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace wire = ::dnf::channel;
void Require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
wire::Bytes Plaintext(const wire::Bytes& frame, const wire::LegacyCodec& codec) {
    wire::Bytes encrypted(655360);
    uLongf size = static_cast<uLongf>(encrypted.size());
    Require(uncompress(encrypted.data(), &size, frame.data() + sizeof(wire::PacketHeader),
                       static_cast<uLong>(frame.size() - sizeof(wire::PacketHeader))) == Z_OK, "inflate actual reply");
    wire::Bytes plain;
    Require(codec.Decrypt(encrypted.data(), size, &plain), "decrypt actual reply");
    return plain;
}
int main(int argc, char** argv) {
    try {
        Require(argc == 2, "expected TCP port");
        wire::PosixBridgeConnection connection;
        Require(connection.Connect("127.0.0.1", std::stoi(argv[1])), "connect channel");
        wire::CsConnect request{};
        request.header = wire::MakeHeader(wire::Category::ClientToServer, wire::MessageId::Connect, sizeof(request));
        request.header.classification = 0;
        Require(connection.Send(wire::PodFrame(request)), "send handshake");
        wire::Bytes frame;
        Require(connection.Receive(&frame), "read handshake");
        wire::ScConnect reply{};
        Require(frame.size() == sizeof(reply) && wire::ReadPod(frame, &reply), "handshake size");
        Require(reply.header.message_id == 12 && reply.header.ack == 1, "handshake fields");
        std::array<std::uint8_t, 32> key{};
        std::memcpy(key.data(), reply.key, key.size());
        wire::LegacyCodec codec(key);
        for (int i = 0; i < 50; ++i) {
            wire::PacketHeader ask = wire::MakeHeader(wire::Category::ClientToServer,
                wire::MessageId::AskChannelInfo, sizeof(wire::PacketHeader));
            ask.classification = 0;
            wire::Bytes bytes = wire::PodFrame(ask);
            Require(connection.Send(wire::Bytes(bytes.begin(), bytes.begin() + 5)), "send split header");
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            Require(connection.Send(wire::Bytes(bytes.begin() + 5, bytes.end())), "send header remainder");
            Require(connection.Receive(&frame), "receive channel info");
            wire::Bytes plain = Plaintext(frame, codec);
            std::int32_t count = 0;
            Require(wire::ReadPod(plain, &count), "read group count");
            if (count == 0) { std::this_thread::sleep_for(std::chrono::milliseconds(100)); continue; }
            wire::ServerGroupInfoWire group{};
            wire::ServerInfoWire server{};
            Require(count == 1 && wire::ReadPod(plain, &group, 4) && wire::ReadPod(plain, &server, 4 + sizeof(group)), "wire group");
            Require(wire::FixedString(group.server_group_name, 20) == "cain" && group.server_count == 1, "forwarded group");
            Require(server.max_user_num == 1000 && server.cur_user_num == 3, "UDP to Bridge to Channel state");
            std::cout << "channel TCP fragmentation, AES/zlib, Bridge UDP forwarding: PASS\n";
            return 0;
        }
        throw std::runtime_error("timed out waiting for forwarded game state");
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
