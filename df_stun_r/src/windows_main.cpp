#include "dnf/platform/windows_service.hpp"
#include "global_func.h"
#include "stun.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <thread>

namespace net = ::dnf::platform;
Socket socketRealIp_ = -1;
Socket socketNat_ = -1;
Socket socketPortResctric_ = -1;

void write_log(const char* message, int value) {
    std::ofstream output("./log/stun.log", std::ios::app);
    output << message << " value=" << value << '\n';
}

int main(int argc, char** argv) {
    // Accept both legacy `df_stun_r start` and the common `<instance> start`.
    const std::string instance = argc == 3 ? argv[1] : "udp_server";
    const std::string command = argc == 3 ? argv[2] : (argc == 2 ? argv[1] : "");
    if (instance.empty() || instance.size() > 64 ||
        instance.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") != std::string::npos)
        return 2;
    if (command == "stop") return net::windows::Stop("./pid/" + instance + ".pid");
    if (command == "start") return net::windows::Start(instance);
    if (command != "run" && command != "test") {
        std::cerr << "usage: df_stun_r [instance] <start|run|test|stop>\n";
        return 2;
    }
    net::windows::Instance process;
    std::string error;
    if (!process.Acquire("./pid/" + instance + ".pid", &error)) {
        std::cerr << error << '\n'; return 1;
    }
    if (!net::MakeDirectory("./log")) return 1;
    Socket* sockets[] = {&socketRealIp_, &socketNat_, &socketPortResctric_};
    for (int i = 0; i < 3; ++i) {
        *sockets[i] = openPort(static_cast<unsigned short>(2311 + i), 0);
        if (*sockets[i] < 0) {
            for (int j = 0; j < i; ++j) net::CloseSocket(*sockets[j]);
            return 1;
        }
    }
    net::windows::MarkReady();
    net::PollFd poll[] = {{socketRealIp_, POLLIN, 0}, {socketNat_, POLLIN, 0},
                          {socketPortResctric_, POLLIN, 0}};
    while (!net::windows::StopRequested()) {
        if (net::Poll(poll, 3, 100) <= 0) continue;
        for (int i = 0; i < 3; ++i) {
            if (!(poll[i].revents & POLLIN)) continue;
            char buffer[1500];
            int length = i == 2 ? 1500 : 8;
            Address peer{};
            if (!getMessage(poll[i].fd, buffer, &length, &peer.ip, &peer.port)) continue;
            if (i == 2) {
                MSG_MTU_ECHO reply{static_cast<unsigned short>(length)};
                sendMessage(poll[i].fd, reinterpret_cast<char*>(&reply), sizeof(reply), peer.ip, peer.port);
            } else {
                msgProcess(poll[i].fd, buffer, length, peer);
            }
        }
    }
    for (int i = 0; i < 3; ++i) net::CloseSocket(*sockets[i]);
    return 0;
}
