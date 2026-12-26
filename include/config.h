#pragma once

#include <string>
#include <vector>
#include <cstdint>

struct Track {
    std::string id;           // hash of path
    std::string title;
    std::string artist;
    std::string album;
    std::string path;         // absolute local file path
    uint32_t duration_ms = 0;
    std::string format;       // flac, mp3, wav, m4a, etc.
    uint32_t sample_rate = 0; // Hz (e.g. 44100, 96000)
    uint32_t bit_depth = 0;   // bits (e.g. 16, 24)
    std::string folder_name;
};

struct DeviceInfo {
    std::string name;
    std::string ip;
    uint16_t tcp_port = 44445;
    bool trusted = false;
    bool is_self = false;
};

struct AppConfig {
    std::string device_name = "HoloPlayer";
    std::vector<std::string> music_folders;
    std::vector<Track> library;
    std::vector<DeviceInfo> trusted_devices;
    bool online_mode = false;
    uint16_t discovery_port = 44444;
    uint16_t control_port = 44445;
    uint16_t stream_port = 44446;
};

// Load / save config.json next to the executable
AppConfig load_config();
void save_config(const AppConfig& cfg);