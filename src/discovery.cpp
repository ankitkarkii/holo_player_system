#include "discovery.h"
#include <cstring>
#include <iostream>
#include <sstream>
#include <algorithm>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <net/if.h>
#include <ifaddrs.h>
#endif

Discovery::Discovery(uint16_t port, const std::string& deviceName,
                     uint16_t tcpControlPort, DeviceCallback onDeviceFound)
    : port_(port), device_name_(deviceName), tcp_control_port_(tcpControlPort),
      on_device_found_(std::move(onDeviceFound)) {}

Discovery::~Discovery() {
    stop();
}

void Discovery::start() {
    if (running_.exchange(true)) return;

#ifdef _WIN32
    WSADATA wsa;
    WSAStartup(MAKEWORD(2,2), &wsa);
#endif

    thread_ = std::thread(&Discovery::run_loop, this);
    std::cout << "[discovery] started on port " << port_ << "\n";
}

void Discovery::stop() {
    if (!running_.exchange(false)) return;
    if (thread_.joinable()) thread_.join();

#ifdef _WIN32
    WSACleanup();
#endif
    std::cout << "[discovery] stopped\n";
}

void Discovery::scan_once() {
    listen_once();
}

void Discovery::run_loop() {
    while (running_) {
        send_broadcast();
        listen_once();

        // Sleep ~2 seconds between beacons
        for (int i = 0; i < 20 && running_; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }
}

void Discovery::send_broadcast() {
#ifdef _WIN32
    SOCKET sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock == INVALID_SOCKET) return;

    BOOL broadcast = TRUE;
    setsockopt(sock, SOL_SOCKET, SO_BROADCAST, (char*)&broadcast, sizeof(broadcast));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port_);
    inet_pton(AF_INET, "255.255.255.255", &addr.sin_addr);

    std::string msg = "HoloPlayer:" + device_name_ + ":" +
                      std::to_string(tcp_control_port_);

    sendto(sock, msg.c_str(), (int)msg.size(), 0,
           (sockaddr*)&addr, sizeof(addr));
    closesocket(sock);
#else
    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) return;

    int broadcast = 1;
    setsockopt(sock, SOL_SOCKET, SO_BROADCAST, &broadcast, sizeof(broadcast));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port_);
    inet_pton(AF_INET, "255.255.255.255", &addr.sin_addr);

    std::string msg = "HoloPlayer:" + device_name_ + ":" +
                      std::to_string(tcp_control_port_);

    sendto(sock, msg.c_str(), msg.size(), 0,
           (sockaddr*)&addr, sizeof(addr));
    close(sock);
#endif
}

void Discovery::listen_once() {
#ifdef _WIN32
    SOCKET sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock == INVALID_SOCKET) return;

    int timeout = 500;
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, (char*)&timeout, sizeof(timeout));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port_);
    addr.sin_addr.s_addr = INADDR_ANY;

    bind(sock, (sockaddr*)&addr, sizeof(addr));

    char buf[512];
    sockaddr_in from{};
    int fromLen = sizeof(from);
    int len = recvfrom(sock, buf, sizeof(buf)-1, 0, (sockaddr*)&from, &fromLen);
    if (len > 0) {
        buf[len] = '\0';
        process_message(buf, inet_ntoa(from.sin_addr));
    }
    closesocket(sock);
#else
    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) return;

    int timeout_sec = 0, timeout_usec = 500000;
    timeval tv{timeout_sec, timeout_usec};
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port_);
    addr.sin_addr.s_addr = INADDR_ANY;

    bind(sock, (sockaddr*)&addr, sizeof(addr));

    char buf[512];
    sockaddr_in from{};
    socklen_t fromLen = sizeof(from);
    int len = recvfrom(sock, buf, sizeof(buf)-1, 0, (sockaddr*)&from, &fromLen);
    if (len > 0) {
        buf[len] = '\0';
        process_message(buf, inet_ntoa(from.sin_addr));
    }
    close(sock);
#endif
}

void Discovery::process_message(const char* msg, const std::string& ip) {
    // Expected: "HoloPlayer:<name>:<tcpPort>"
    std::string s(msg);
    if (s.compare(0, 12, "HoloPlayer:") != 0) return;

    std::string rest = s.substr(11);
    auto colon1 = rest.find(':');
    if (colon1 == std::string::npos) return;

    std::string name = rest.substr(0, colon1);
    std::string portStr = rest.substr(colon1 + 1);
    uint16_t tcpPort = 0;
    try { tcpPort = static_cast<uint16_t>(std::stoul(portStr)); }
    catch (...) { return; }

    // Don't add self
    if (name == device_name_ && ip == "127.0.0.1") return;

    DeviceInfo info;
    info.name = name;
    info.ip = ip;
    info.tcp_port = tcpPort;
    info.is_self = false;

    {
        std::lock_guard<std::mutex> lock(mtx_);
        auto it = std::find_if(known_.begin(), known_.end(),
            [&](const DeviceInfo& d){ return d.ip == ip && d.name == name; });
        if (it != known_.end()) {
            *it = info; // refresh
        } else {
            known_.push_back(info);
        }
    }

    if (on_device_found_) {
        on_device_found_(info);
    }
}

std::vector<DeviceInfo> Discovery::known_devices() const {
    std::lock_guard<std::mutex> lock(mtx_);
    return known_;
}