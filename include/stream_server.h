#pragma once

#include "config.h"
#include "audio_engine.h"
#include <atomic>
#include <thread>
#include <mutex>
#include <deque>
#include <functional>

// Bidirectional audio stream server over TCP.
// Two directions:
//   SEND:   capture local audio -> encode -> send to peer (this device -> peer)
//   RECEIVE: receive PCM from peer -> feed to local audio engine (peer -> this device)
//
// Protocol: raw PCM frames (int16, stereo, 44.1kHz) prefixed with a 4-byte length.
// No internet. LAN only.
class StreamServer {
public:
    using PeerConnectedCallback = std::function<void(const std::string& /*peerIp*/,
                                                     bool /*isSender*/)>;

    StreamServer(uint16_t port, AudioEngine& audio,
                 PeerConnectedCallback onPeer);

    ~StreamServer();

    // Start listening for incoming stream connections
    void start_listener();

    // Stop listener
    void stop_listener();

    // Connect to a peer and start sending captured audio to them
    bool connect_to_peer(const std::string& peerIp);

    // Disconnect from peer
    void disconnect();

    // Called by audio engine capture callback to push frames into send buffer
    void push_captured_frames(const int16_t* pcm, uint32_t frameCount);

    bool is_streaming() const { return streaming_.load(); }
    StreamDirection direction() const { return direction_.load(); }

private:
    uint16_t port_;
    AudioEngine& audio_;
    PeerConnectedCallback on_peer_;

    std::atomic<bool> running_{false};
    std::atomic<bool> streaming_{false};
    std::atomic<StreamDirection> direction_{StreamDirection::None};

    std::thread listener_thread_;
    std::thread send_thread_;
    std::thread recv_thread_;

    int peer_sock_ = -1;  // or SOCKET on Windows
    std::mutex sock_mtx_;

    // Send buffer (captured audio waiting to be transmitted)
    std::mutex send_mtx_;
    std::deque<int16_t> send_buffer_;

    void run_listener();
    void handle_peer_connection(int client_sock, const std::string& ip);
    void run_send_loop();
    void run_recv_loop();
    bool send_all(int sock, const char* data, int len);
};