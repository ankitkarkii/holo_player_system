#include "config.h"
#include "track_scanner.h"
#include "audio_engine.h"
#include "discovery.h"
#include "control_server.h"
#include "stream_server.h"

#include <iostream>
#include <string>
#include <thread>
#include <chrono>
#include <algorithm>
#include <cstring>

#ifdef _WIN32
#include <conio.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
#else
#include <termios.h>
#include <unistd.h>
#include <fcntl.h>
#endif

// ===========================================================================
// Holo Player — System Core (Headless)
// ===========================================================================
// No UI. Command-line driven. Builds the full audio + LAN system first.
// UI (Flutter/C++/whatever) plugs into this later via command line or IPC.
// ===========================================================================

static AppConfig g_cfg;
static AudioEngine g_audio;
static ControlServer* g_control = nullptr;
static Discovery* g_discovery = nullptr;
static StreamServer* g_stream = nullptr;

static bool g_running = true;

// Non-blocking single-key read (for CLI control)
static char get_key_nonblock() {
#ifdef _WIN32
    if (_kbhit()) return (char)_getch();
    return 0;
#else
    struct termios oldt, newt;
    tcgetattr(STDIN_FILENO, &oldt);
    newt = oldt;
    newt.c_lflag &= ~(ICANON | ECHO);
    tcsetattr(STDIN_FILENO, TCSANOW, &newt);

    char ch = 0;
    struct timeval tv{0, 10000};
    fd_set fds;
    FD_ZERO(&fds);
    FD_SET(STDIN_FILENO, &fds);
    if (select(STDIN_FILENO + 1, &fds, nullptr, nullptr, &tv) > 0) {
        read(STDIN_FILENO, &ch, 1);
    }

    tcsetattr(STDIN_FILENO, TCSANOW, &oldt);
    return ch;
#endif
}

void print_help() {
    std::cout << "\n=== Holo Player (Headless System) ===\n";
    std::cout << "a  - Add music folder\n";
    std::cout << "s  - Scan folders (build library)\n";
    std::cout << "l  - List library tracks\n";
    std::cout << "p  - Play current / next track\n";
    std::cout << "x  - Pause\n";
    std::cout << "c  - Toggle Online / Offline (LAN discovery)\n";
    std::cout << "d  - List discovered devices\n";
    std::cout << "r  - Remote control: load track on peer (enter IP + track index)\n";
    std::cout << "t  - Stream audio TO peer (enter IP)\n";
    std::cout << "q  - Quit\n";
    std::cout << "===============================\n\n";
}

int main(int argc, char** argv) {
    // 1. Load config
    g_cfg = load_config();

    // 2. Initialize audio engine
    if (!g_audio.init()) {
        std::cerr << "[fatal] audio engine init failed\n";
        return 1;
    }

    // 3. Set up control server (handles remote commands)
    g_control = new ControlServer(g_cfg.control_port, [&](const std::string& req, std::string& resp) {
        // Very simple JSON command parser (no dependency)
        // Expected: {"action":"play"} etc.
        if (req.find("\"action\":\"play\"") != std::string::npos) {
            g_audio.play();
            resp = "{\"status\":\"ok\",\"action\":\"play\"}";
        } else if (req.find("\"action\":\"pause\"") != std::string::npos) {
            g_audio.pause();
            resp = "{\"status\":\"ok\",\"action\":\"pause\"}";
        } else if (req.find("\"action\":\"stop\"") != std::string::npos) {
            g_audio.stop();
            resp = "{\"status\":\"ok\",\"action\":\"stop\"}";
        } else if (req.find("\"action\":\"state\"") != std::string::npos) {
            resp = "{\"status\":\"ok\",\"state\":\""
                   + std::string(g_audio.state() == PlayerState::Playing ? "playing"
                            : g_audio.state() == PlayerState::Paused ? "paused" : "stopped")
                   + "\",\"track\":\"" + g_audio.current_track().title + "\"}";
        } else {
            resp = "{\"error\":\"unknown command\"}";
        }
        return;
    });
    g_control->start();

    // 4. Set up discovery
    g_discovery = new Discovery(g_cfg.discovery_port, g_cfg.device_name,
                                g_cfg.control_port,
                                [&](const DeviceInfo& dev) {
                                    std::cout << "[discovery] found: " << dev.name
                                              << " at " << dev.ip << ":" << dev.tcp_port << "\n";
                                });

    if (g_cfg.online_mode) {
        g_discovery->start();
    }

    // 5. Set up stream server
    g_stream = new StreamServer(g_cfg.stream_port, g_audio,
        [&](const std::string& peerIp, bool isSender) {
            std::cout << "[stream] peer " << peerIp
                      << (isSender ? " (we send to them)" : " (they send to us)") << "\n";
        });
    g_stream->start_listener();

    // 6. Initial scan if folders configured
    if (!g_cfg.music_folders.empty()) {
        g_cfg.library = scan_all_folders(g_cfg.music_folders);
        std::cout << "[library] " << g_cfg.library.size() << " tracks scanned\n";
    }

    print_help();

    size_t track_index = 0;

    // 7. Main CLI loop
    while (g_running) {
        char key = get_key_nonblock();

        switch (key) {
        case 'a': {
            std::cout << "Enter folder path: ";
            std::string folder;
            std::getline(std::cin, folder);
            if (!folder.empty()) {
                g_cfg.music_folders.push_back(folder);
                auto tracks = scan_folder(folder);
                g_cfg.library.insert(g_cfg.library.end(), tracks.begin(), tracks.end());
                save_config(g_cfg);
                std::cout << "[library] added " << tracks.size() << " tracks from " << folder << "\n";
            }
            break;
        }
        case 's': {
            g_cfg.library = scan_all_folders(g_cfg.music_folders);
            save_config(g_cfg);
            std::cout << "[library] rescanned: " << g_cfg.library.size() << " tracks\n";
            break;
        }
        case 'l': {
            std::cout << "\n--- Library (" << g_cfg.library.size() << " tracks) ---\n";
            for (size_t i = 0; i < g_cfg.library.size(); ++i) {
                std::cout << i << ": " << g_cfg.library[i].title
                          << " - " << g_cfg.library[i].artist
                          << " [" << g_cfg.library[i].format << "]\n";
            }
            std::cout << "----------------------\n";
            break;
        }
        case 'p': {
            if (g_cfg.library.empty()) {
                std::cout << "[library] empty. Add a folder first.\n";
                break;
            }
            g_audio.load_track(g_cfg.library[track_index % g_cfg.library.size()]);
            g_audio.play();
            std::cout << "[playing] " << g_audio.current_track().title << "\n";
            track_index++;
            break;
        }
        case 'x':
            g_audio.pause();
            std::cout << "[paused]\n";
            break;
        case 'c': {
            g_cfg.online_mode = !g_cfg.online_mode;
            if (g_cfg.online_mode) {
                g_discovery->start();
                std::cout << "[online] ON — discoverable on LAN\n";
            } else {
                g_discovery->stop();
                g_stream->disconnect();
                std::cout << "[online] OFF — local only\n";
            }
            save_config(g_cfg);
            break;
        }
        case 'd': {
            auto devs = g_discovery->known_devices();
            std::cout << "\n--- Discovered Devices (" << devs.size() << ") ---\n";
            for (const auto& d : devs) {
                std::cout << d.name << " @ " << d.ip << ":" << d.tcp_port << "\n";
            }
            std::cout << "----------------------\n";
            break;
        }
        case 'r': {
            std::cout << "Enter peer IP: ";
            std::string ip;
            std::getline(std::cin, ip);
            std::cout << "Enter track index: ";
            size_t idx;
            std::cin >> idx;
            std::cin.ignore();

            if (idx >= g_cfg.library.size()) {
                std::cout << "[error] invalid index\n";
                break;
            }

            // Send JSON command to peer's control server
            // Simple TCP client
#ifdef _WIN32
            WSADATA wsa;
            WSAStartup(MAKEWORD(2,2), &wsa);
#endif
            int sock = socket(AF_INET, SOCK_STREAM, 0);
            sockaddr_in addr{};
            addr.sin_family = AF_INET;
            addr.sin_port = htons(g_cfg.control_port);
            inet_pton(AF_INET, ip.c_str(), &addr.sin_addr);

            if (connect(sock, (sockaddr*)&addr, sizeof(addr)) == 0) {
                std::string cmd = "{\"action\":\"load\",\"trackId\":\""
                                + g_cfg.library[idx].id + "\"}";
                send(sock, cmd.c_str(), (int)cmd.size(), 0);

                std::string cmd2 = "{\"action\":\"play\"}";
                send(sock, cmd2.c_str(), (int)cmd2.size(), 0);

                std::cout << "[remote] sent load+play to " << ip << "\n";
            } else {
                std::cout << "[error] cannot connect to " << ip << "\n";
            }
#ifdef _WIN32
            closesocket(sock);
#else
            close(sock);
#endif
            break;
        }
        case 't': {
            std::cout << "Enter peer IP to stream audio TO: ";
            std::string ip;
            std::getline(std::cin, ip);
            if (g_stream->connect_to_peer(ip)) {
                g_audio.start_capture_send();
                std::cout << "[stream] streaming local audio to " << ip << "\n";
            } else {
                std::cout << "[error] stream connect failed\n";
            }
            break;
        }
        case 'q':
            g_running = false;
            break;
        }

        // Audio position heartbeat
        if (g_audio.state() == PlayerState::Playing) {
            // could print position here periodically
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    // Cleanup
    g_stream->disconnect();
    delete g_stream;
    g_discovery->stop();
    delete g_discovery;
    g_control->stop();
    delete g_control;
    g_audio.stop();

    save_config(g_cfg);
    std::cout << "[holo] shutdown complete\n";
    return 0;
}