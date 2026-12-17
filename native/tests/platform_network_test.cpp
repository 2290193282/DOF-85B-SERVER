#include "dnf/platform/network.hpp"
#include <cstring>
#include <iostream>
#include <stdexcept>

namespace net = ::dnf::platform;
void Require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
struct Owner {
    net::Socket value;
    Owner(int type) : value(net::OpenSocket(AF_INET, type, 0)) { Require(value >= 0, "socket"); }
    ~Owner() { net::CloseSocket(value); }
};
int main() {
    try {
        Owner listener(SOCK_STREAM), client(SOCK_STREAM);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        Require(net::Bind(listener.value, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0, "bind TCP");
        net::SocketLength length = sizeof(address);
        Require(::getsockname(listener.value, reinterpret_cast<sockaddr*>(&address), &length) == 0, "getsockname");
        Require(net::Listen(listener.value, 4) == 0, "listen");
        Require(net::Connect(client.value, reinterpret_cast<sockaddr*>(&address), length) == 0, "connect");
        net::PollFd item{listener.value, POLLIN, 0};
        Require(net::Poll(&item, 1, 2000) > 0 && (item.revents & POLLIN), "poll listener");
        net::Socket accepted = net::Accept(listener.value, nullptr, nullptr);
        Require(accepted >= 0, "accept");
        Require(net::NonBlocking(accepted), "nonblocking");
        char buffer[16]{};
        Require(net::Receive(accepted, buffer, sizeof(buffer), 0) < 0 &&
                (errno == EWOULDBLOCK || errno == EAGAIN), "nonblocking errno");
        Require(net::Send(client.value, "tcp", 3, net::NoSignal) == 3, "TCP send");
        item.fd = accepted;
        Require(net::Poll(&item, 1, 2000) > 0, "poll data");
        Require(net::Receive(accepted, buffer, sizeof(buffer), 0) == 3 && !std::memcmp(buffer, "tcp", 3), "TCP bytes");
        net::CloseSocket(accepted);
        Owner udp(SOCK_DGRAM), sender(SOCK_DGRAM);
        address.sin_port = 0;
        Require(net::Bind(udp.value, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0, "bind UDP");
        length = sizeof(address);
        Require(::getsockname(udp.value, reinterpret_cast<sockaddr*>(&address), &length) == 0, "UDP port");
        Require(net::SendTo(sender.value, "udp", 3, 0, reinterpret_cast<sockaddr*>(&address), length) == 3, "UDP send");
        item.fd = udp.value;
        Require(net::Poll(&item, 1, 2000) > 0, "poll UDP");
        Require(net::ReceiveFrom(udp.value, buffer, sizeof(buffer), 0, reinterpret_cast<sockaddr*>(&address), &length) == 3 &&
                !std::memcmp(buffer, "udp", 3), "UDP bytes");
        std::cout << "native platform TCP/UDP, poll, nonblocking errno: PASS\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n'; return 1;
    }
}
