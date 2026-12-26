#pragma once

#include "config.h"
#include <atomic>
#include <thread>
#include <mutex>
#include <vector>
#include <functional>

// UDP-based LAN discovery.
// Broadcasts: "HoloPlayer:<deviceName>:<tcpControlPort>" every 2 seconds.
// Listens for other devices on the same subnet.
// No internet. No accounts. LAN only.
class Discovery {
public:
    using DeviceCallback = std::function<void(const DeviceInfo&)>;

    Discovery(uint16_t port, const std::string& deviceName,
              uint16_t tcpControlPort, DeviceCallback onDeviceFound);

    ~Discovery();

    // Start broadcasting + listening (call when Online mode toggled ON)
    void start();

    // Stop broadcasting + listening (call when Online mode toggled OFF)
    void stop();

    // Manually trigger a discovery scan (for UI refresh)
    void scan_once();

    // Get currently known devices
    std::vector<DeviceInfo> known_devices() const;

private:
    uint16_t port_;
    std::string device_name_;
    uint16_t tcp_control_port_;
    DeviceCallback on_device_found_;

    std::atomic<bool> running_{false};
    std::thread thread_;
    mutable std::mutex mtx_;
    std::vector<DeviceInfo> known_;

    void run_loop();
    void send_broadcast();
    void listen_once();
};