#include "control_server.h"
#include <iostream>
#include <cstring>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
#define CLOSE_SOCKET(s) closesocket(s)
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <unistd.h>
#include <fcntl.h>
#define CLOSE_SOCKET(s) close(s)
#endif

ControlServer::ControlServer(uint16_t port, CommandHandler onCommand)
    : port_(port), on_command_(std::move(onCommand)) {}

ControlServer::~ControlServer() {
    stop();
}

void ControlServer::start() {
    if (running_.exchange(true)) return;
    thread_ = std::thread(&ControlServer::run_loop, this);
    std::cout << "[control] listening on port " << port_ << "\n";
}

void ControlServer::stop() {
    if (!running_.exchange(false)) return;
    if (thread_.joinable()) thread_.join();
    std::cout << "[control] stopped\n";
}

bool ControlServer::is_running() const { return running_.load(); }

void ControlServer::run_loop() {
#ifdef _WIN32
    WSADATA wsa;
    WSAStartup(MAKEWORD(2,2), &wsa);
#endif

#ifdef _WIN32
    SOCKET listen_sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
#else
    int listen_sock = socket(AF_INET, SOCK_STREAM, 0);
#endif
    if (listen_sock < 0) {
        std::cerr << "[control] socket failed\n";
        running_ = false;
        return;
    }

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port_);
    addr.sin_addr.s_addr = INADDR_ANY;

    int opt = 1;
    setsockopt(listen_sock, SOL_SOCKET, SO_REUSEADDR, (char*)&opt, sizeof(opt));

    if (bind(listen_sock, (sockaddr*)&addr, sizeof(addr)) < 0) {
        std::cerr << "[control] bind failed\n";
        CLOSE_SOCKET(listen_sock);
        running_ = false;
        return;
    }

    if (listen(listen_sock, 8) < 0) {
        std::cerr << "[control] listen failed\n";
        CLOSE_SOCKET(listen_sock);
        running_ = false;
        return;
    }

    // Non-blocking accept so we can check running_ flag
#ifdef _WIN32
    u_long nonblock = 1;
    ioctlsocket(listen_sock, FIONBIO, &nonblock);
#else
    int flags = fcntl(listen_sock, F_GETFL, 0);
    fcntl(listen_sock, F_SETFL, flags | O_NONBLOCK);
#endif

    while (running_) {
        sockaddr_in clientAddr{};
#ifdef _WIN32
        int clientLen = sizeof(clientAddr);
        SOCKET client = accept(listen_sock, (sockaddr*)&clientAddr, &clientLen);
        if (client == INVALID_SOCKET) {
            int err = WSAGetLastError();
            if (err == WSAEWOULDBLOCK) {
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
                continue;
            }
            continue;
        }
#else
        socklen_t clientLen = sizeof(clientAddr);
        int client = accept(listen_sock, (sockaddr*)&clientAddr, &clientLen);
        if (client < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
                continue;
            }
            continue;
        }
#endif

        handle_client(client);
    }

    CLOSE_SOCKET(listen_sock);

#ifdef _WIN32
    WSACleanup();
#endif
}

void ControlServer::handle_client(int client_sock) {
    char buf[1024];
    int len = recv(client_sock, buf, sizeof(buf) - 1, 0);
    if (len <= 0) {
        CLOSE_SOCKET(client_sock);
        return;
    }
    buf[len] = '\0';

    std::string req(buf);
    std::string resp;

    if (on_command_) {
        on_command_(req, resp);
    } else {
        resp = "{\"error\":\"no handler\"}";
    }

    send(client_sock, resp.c_str(), (int)resp.size(), 0);
    CLOSE_SOCKET(client_sock);
}