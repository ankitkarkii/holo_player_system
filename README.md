# Holo Player — System Core (Headless)

VLC-style audio engine in C/C++. **No UI. System only.**  
Extremely light. Best audio quality. LAN remote control + bidirectional audio transfer.

## Stack
- **C++17** — compiled native, no garbage collector, no framework overhead
- **miniaudio** (single-header C) — audio engine, WASAPI/AAudio/Custom, bit-perfect capable
- **dr_libs** — MP3/FLAC/WAV decoding, no transcoding
- **Raw sockets** — UDP discovery + TCP control + TCP audio streaming
- **CMake** — Windows + Android NDK ready

## File layout
```
holo_player_system/
├── CMakeLists.txt
├── include/
│   ├── config.h          # config.json load/save, track + device structs
│   ├── track_scanner.h   # recursive folder scan, audio extension filter
│   ├── audio_engine.h    # load/play/pause/stop/seek/volume + capture + network feed
│   ├── discovery.h       # UDP beacon broadcast + listener
│   ├── control_server.h  # TCP JSON command server (play/pause/load/seek/volume)
│   └── stream_server.h   # TCP bidirectional audio stream (send/receive PCM)
└── src/
    ├── main.cpp          # headless CLI: folders, library, play, online, stream
    ├── config.cpp
    ├── track_scanner.cpp
    ├── audio_engine.cpp
    ├── discovery.cpp
    ├── control_server.cpp
    └── stream_server.cpp
```

## Build (Windows)

```bash
# 1. Install CMake + Visual Studio (Desktop C++ workload)
# 2. Download miniaudio.h from https://github.com/mackron/miniaudio
#    Place it in holo_player_system/third_party/miniaudio.h
# 3. Add to CMakeLists.txt:
#      target_sources(holo_player PRIVATE third_party/miniaudio.c)
# 4. Configure & build
cmake -S . -B build
cmake --build build --config Release
```

## CLI commands (once running)

| Key | Action |
|-----|--------|
| `a` | Add a music folder |
| `s` | Scan all folders (build library) |
| `l` | List all tracks |
| `p` | Play next track |
| `x` | Pause |
| `c` | Toggle Online/Offline (LAN discovery on/off) |
| `d` | List discovered devices on LAN |
| `r` | Remote-control a peer (send load+play via TCP) |
| `t` | Stream local audio TO a peer (capture → network) |
| `q` | Quit |

## Architecture (LAN only)

```
Device A                         Device B
┌─────────┐                  ┌─────────┐
│  App    │                  │  App    │
│(headless│                  │(headless│
│ CLI)    │                  │ CLI)    │
└──┬──────┘                  └──┬──────┘
   │ UDP 44444                  │ UDP 44444
   │◄─── HoloPlayer beacon ───►│
   │                            │
   │ TCP 4445 (control)         │ TCP 4445 (control)
   │◄── JSON: play/pause/load ─►│
   │                            │
   │ TCP 4446 (audio stream)    │ TCP 4446 (audio stream)
   │◄── raw PCM frames ────────►│
   └────────────────────────────┘
         Same Wi-Fi / LAN
```

## What's built vs. what needs miniaudio

**Built (compiles as-is):**
- Config load/save
- Folder scanning + library
- Control server (TCP command handling)
- Discovery (UDP beacon + listener)
- Stream server (TCP send/receive framing)
- Headless CLI main loop

**Needs miniaudio header added (marked `TODO_MINIAUDIO`):**
- Actual playback device open/start
- File decoding (MP3/FLAC/WAV → PCM)
- Capture device open for network sending
- Received PCM → local playback output

Once miniaudio.h is in `third_party/`, uncomment the miniaudio lines in `audio_engine.cpp` and rebuild. Until then, the system structure is complete and runs as a stub (prints to console, no actual audio output yet).
