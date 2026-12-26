#include "config.h"
#include <fstream>
#include <sstream>
#include <iostream>
#include <filesystem>

namespace fs = std::filesystem;

// Minimal JSON-ish config parser/writer (no dependencies)
// Format: simple key-value and array lines. Human editable.

static std::string config_path() {
    fs::path exe = fs::current_path();
    return (exe / "config.json").string();
}

AppConfig load_config() {
    AppConfig cfg;
    std::ifstream file(config_path());
    if (!file.is_open()) {
        std::cout << "[config] no config.json found, using defaults\n";
        return cfg;
    }

    std::string line;
    while (std::getline(file, line)) {
        // Trim whitespace
        size_t start = line.find_first_not_of(" \t\r\n");
        if (start == std::string::npos) continue;
        if (line[start] == '#' || line[start] == '/') continue; // comments

        // key = value
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;

        std::string key = line.substr(0, eq);
        std::string val = line.substr(eq + 1);

        // Trim
        while (!key.empty() && std::isspace((unsigned char)key.back())) key.pop_back();
        while (!val.empty() && std::isspace((unsigned char)val.front())) val.erase(val.begin());

        if (key == "device_name") cfg.device_name = val;
        else if (key == "online_mode") cfg.online_mode = (val == "1" || val == "true");
        else if (key == "discovery_port") cfg.discovery_port = static_cast<uint16_t>(std::stoi(val));
        else if (key == "control_port") cfg.control_port = static_cast<uint16_t>(std::stoi(val));
        else if (key == "stream_port") cfg.stream_port = static_cast<uint16_t>(std::stoi(val));
        else if (key == "music_folder") cfg.music_folders.push_back(val);
        else if (key == "trusted_device") {
            // format: name=ip:port
            auto colon = val.find(':');
            if (colon != std::string::npos) {
                DeviceInfo d;
                d.name = val.substr(0, colon);
                d.ip = val.substr(colon + 1);
                d.tcp_port = cfg.control_port;
                d.trusted = true;
                cfg.trusted_devices.push_back(d);
            }
        }
    }

    return cfg;
}

void save_config(const AppConfig& cfg) {
    std::ofstream file(config_path());
    if (!file.is_open()) {
        std::cerr << "[config] cannot write config.json\n";
        return;
    }

    file << "# Holo Player config\n";
    file << "device_name=" << cfg.device_name << "\n";
    file << "online_mode=" << (cfg.online_mode ? "true" : "false") << "\n";
    file << "discovery_port=" << cfg.discovery_port << "\n";
    file << "control_port=" << cfg.control_port << "\n";
    file << "stream_port=" << cfg.stream_port << "\n";

    for (const auto& f : cfg.music_folders) {
        file << "music_folder=" << f << "\n";
    }

    for (const auto& d : cfg.trusted_devices) {
        file << "trusted_device=" << d.name << "=" << d.ip << "\n";
    }

    std::cout << "[config] saved\n";
}