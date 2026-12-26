#include "stream_server.h"
#include <iostream>
#include <cstring>
#include <deque>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
#define CLOSE_SOCKET(s) closesocket(s)
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#define CLOSE_SOCKET(s) close(s)
#endif

StreamServer::StreamServer(uint16_t port, AudioEngine& audio,
                           PeerConnectedCallback onPeer)
    : port_(port), audio_(audio), on_peer_(std::move(onPeer)) {}

StreamServer::~StreamServer() {
    stop_listener();
    disconnect();
}

void StreamServer::start_listener() {
    if (running_.exchange(true)) return;
    listener_thread_ = std::thread(&StreamServer::run_listener, this);
    std::cout << "[stream] listener on port " << port_ << "\n";
}

void StreamServer::stop_listener() {
    if (!running_.exchange(false)) return;
    if (listener_thread_.joinable()) listener_thread_.join();
}

void StreamServer::run_listener() {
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
        running_ = false;
        return;
    }

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port_);
    addr.sin_addr.s_addr = INADDR_ANY;

    int opt = 1;
    setsockopt(listen_sock, SOL_SOCKET, SO_REUSEADDR,
#ifdef _WIN32
               (char*)&opt, sizeof(opt)
#else
               &opt, sizeof(opt)
#endif
    );

    if (bind(listen_sock, (sockaddr*)&addr, sizeof(addr)) < 0) {
        CLOSE_SOCKET(listen_sock);
        running_ = false;
        return;
    }

    if (listen(listen_sock, 4) < 0) {
        CLOSE_SOCKET(listen_sock);
        running_ = false;
        return;
    }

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
        int client = accept(listen_sock, (sockaddr*)&clientAddr, &clientLen);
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

        std::string peerIp = inet_ntoa(clientAddr.sin_addr);
        std::cout << "[stream] peer connected: " << peerIp << "\n";

        // First 4 bytes tell us direction: 0x01 = peer is sending to us (we receive)
        //                                          0x02 = we send to peer
        char dirBuf[4] = {0};
        int len = recv(client, dirBuf, 4, 0);
        if (len <= 0) {
            CLOSE_SOCKET(client);
            continue;
        }

        uint8_t dir = dirBuf[0];
        if (dir == 0x01) {
            // Peer is sending audio TO us -> we are receiving
            direction_ = StreamDirection::Receiving;
            streaming_ = true;
            if (on_peer_) on_peer_(peerIp, false);

            {
                std::lock_guard<std::mutex> lock(sock_mtx_);
                peer_sock_ = client;
            }

            recv_thread_ = std::thread(&StreamServer::run_recv_loop, this, client);
        } else if (dir == 0x02) {
            // We are sending audio TO peer
            direction_ = StreamDirection::Sending;
            streaming_ = true;
            if (on_peer_) on_peer_(peerIp, true);

            {
                std::lock_guard<std::mutex> lock(sock_mtx_);
                peer_sock_ = client;
            }

            send_thread_ = std::thread(&StreamServer::run_send_loop, this, client);
        } else {
            CLOSE_SOCKET(client);
        }
    }

    CLOSE_SOCKET(listen_sock);

#ifdef _WIN32
    WSACleanup();
#endif
}

bool StreamServer::connect_to_peer(const std::string& peerIp) {
    // We initiate connection -> we will be the sender (capture -> peer)
#ifdef _WIN32
    WSADATA wsa;
    WSAStartup(MAKEWORD(2,2), &wsa);
#endif

#ifdef _WIN32
    SOCKET sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
#else
    int sock = socket(AF_INET, SOCK_STREAM, 0);
#endif
    if (sock < 0) return false;

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port_);
    if (inet_pton(AF_INET, peerIp.c_str(), &addr.sin_addr) <= 0) {
        CLOSE_SOCKET(sock);
        return false;
    }

    if (connect(sock, (sockaddr*)&addr, sizeof(addr)) < 0) {
        CLOSE_SOCKET(sock);
        return false;
    }

    // Tell peer we are sending (0x02)
    uint8_t dir = 0x02;
    send(sock, (const char*)&dir, 1, 0);

    {
        std::lock_guard<std::mutex> lock(sock_mtx_);
        peer_sock_ = sock;
    }

    direction_ = StreamDirection::Sending;
    streaming_ = true;
    if (on_peer_) on_peer_(peerIp, true);

    send_thread_ = std::thread(&StreamServer::run_send_loop, this, sock);
    std::cout << "[stream] connected to " << peerIp << " as sender\n";
    return true;
}

void StreamServer::disconnect() {
    streaming_ = false;
    direction_ = StreamDirection::None;

    {
        std::lock_guard<std::mutex> lock(sock_mtx_);
        if (peer_sock_ >= 0) {
            CLOSE_SOCKET(peer_sock_);
            peer_sock_ = -1;
        }
    }

    if (send_thread_.joinable()) send_thread_.join();
    if (recv_thread_.joinable()) recv_thread_.join();

    std::lock_guard<std::mutex> lock(send_mtx_);
    send_buffer_.clear();

    std::cout << "[stream] disconnected\n";
}

void StreamServer::push_captured_frames(const int16_t* pcm, uint32_t frameCount) {
    if (direction_.load() != StreamDirection::Sending) return;

    std::lock_guard<std::mutex> lock(send_mtx_);
    uint32_t samples = frameCount * 2; // stereo
    for (uint32_t i = 0; i < samples; ++i) {
        send_buffer_.push_back(pcm[i]);
    }
}

bool StreamServer::send_all(int sock, const char* data, int len) {
    int sent = 0;
    while (sent < len) {
        int n = send(sock, data + sent, len - sent, 0);
        if (n <= 0) return false;
        sent += n;
    }
    return true;
}

void StreamServer::run_send_loop(int sock) {
    // Send header: sample_rate(4) + channels(4) + format(1: 0=s16le)
    uint32_t sampleRate = 44100;
    uint32_t channels = 2;
    uint8_t format = 0;

    char header[9];
    std::memcpy(header, &sampleRate, 4);
    std::memcpy(header + 4, &channels, 4);
    header[8] = format;

    if (!send_all(sock, header, 9)) {
        disconnect();
        return;
    }

    // Stream loop: read from send_buffer_, packetize, send
    constexpr uint32_t CHUNK_FRAMES = 1024; // ~23ms at 44.1kHz stereo
    std::vector<int16_t> chunk(CHUNK_FRAMES * 2);

    while (streaming_.load() && direction_.load() == StreamDirection::Sending) {
        std::lock_guard<std::mutex> lock(send_mtx_);
        uint32_t available = static_cast<uint32_t>(send_buffer_.size());
        if (available < CHUNK_FRAMES * 2) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            continue;
        }

        for (uint32_t i = 0; i < CHUNK_FRAMES * 2; ++i) {
            chunk[i] = send_buffer_.front();
            send_buffer_.pop_front();
        }

        // Packet: 4-byte length + PCM data
        uint32_t pktLen = CHUNK_FRAMES * 2 * sizeof(int16_t);
        char lenBuf[4];
        std::memcpy(lenBuf, &pktLen, 4);

        if (!send_all(sock, lenBuf, 4)) break;
        if (!send_all(sock, (const char*)chunk.data(), pktLen)) break;
    }

    CLOSE_SOCKET(sock);
    {
        std::lock_guard<std::mutex> lock(sock_mtx_);
        if (peer_sock_ == sock) peer_sock_ = -1;
    }
    streaming_ = false;
    direction_ = StreamDirection::None;
}

void StreamServer::run_recv_loop(int sock) {
    // Read header: sample_rate(4) + channels(4) + format(1)
    char header[9];
    int total = 0;
    while (total < 9 && streaming_.load()) {
        int n = recv(sock, header + total, 9 - total, 0);
        if (n <= 0) break;
        total += n;
    }
    if (total < 9) {
        CLOSE_SOCKET(sock);
        disconnect();
        return;
    }

    uint32_t sampleRate, channels;
    uint8_t format;
    std::memcpy(&sampleRate, header, 4);
    std::memcpy(&channels, header + 4, 4);
    format = header[8];

    std::cout << "[stream] receiving: " << sampleRate << "Hz " << channels << "ch\n";

    // Receive loop: 4-byte length + PCM data
    char lenBuf[4];
    std::vector<int16_t> chunk;

    while (streaming_.load() && direction_.load() == StreamDirection::Receiving) {
        int totalLen = 0;
        while (totalLen < 4 && streaming_.load()) {
            int n = recv(sock, lenBuf + totalLen, 4 - totalLen, 0);
            if (n <= 0) break;
            totalLen += n;
        }
        if (totalLen < 4) break;

        uint32_t pktLen;
        std::memcpy(&pktLen, lenBuf, 4);

        chunk.resize(pktLen / sizeof(int16_t));
        uint32_t received = 0;
        while (received < pktLen && streaming_.load()) {
            int n = recv(sock, (char*)chunk.data() + received,
                         pktLen - received, 0);
            if (n <= 0) break;
            received += n;
        }
        if (received < pktLen) break;

        // Feed to audio engine
        audio_.feed_received_audio(chunk.data(), pktLen / (sizeof(int16_t) * channels),
                                   channels, sampleRate);
    }

    CLOSE_SOCKET(sock);
    {
        std::lock_guard<std::mutex> lock(sock_mtx_);
        if (peer_sock_ == sock) peer_sock_ = -1;
    }
    streaming_ = false;
    direction_ = StreamDirection::None;
}