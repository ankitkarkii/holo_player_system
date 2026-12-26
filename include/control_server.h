#pragma once

#include "config.h"
#include <atomic>
#include <thread>
#include <mutex>
#include <vector>
#include <functional>
#include <cstdint>

// TCP control server.
// Listens for JSON commands from remote devices:
//   {"action":"play"}
//   {"action":"pause"}
//   {"action":"stop"}
//   {"action":"load","trackId":"..."}
//   {"action":"seek","positionMs":12000}
//   {"action":"volume","level":0.7}
//   {"action":"state"}  -> returns current state JSON
//
// Runs on its own thread. LAN only.
class ControlServer {
public:
    using CommandHandler = std::function<void(const std::string& /*jsonCmd*/,
                                              std::string& /*jsonResp*/)>;

    ControlServer(uint16_t port, CommandHandler onCommand);

    ~ControlServer();

    void start();
    void stop();

    bool is_running() const;

private:
    uint16_t port_;
    CommandHandler on_command_;

    std::atomic<bool> running_{false};
    std::thread thread_;

    void run_loop();
    void handle_client(int client_sock);       // or SOCKET on Windows
};