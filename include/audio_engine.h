#pragma once

#include "config.h"
#include "miniaudio.h"
#include <atomic>
#include <thread>
#include <mutex>
#include <deque>
#include <cstdint>

enum class PlayerState {
    Stopped,
    Playing,
    Paused
};

enum class StreamDirection {
    None,           // not streaming
    Sending,        // this device captures local audio and sends to peer
    Receiving       // this device receives network audio and plays it locally
};

// Core audio engine using miniaudio (VLC-style, single-header C).
//   - Opens local files as raw bytes — no transcoding (MP3, FLAC, WAV, etc.)
//   - Plays through default device with best available quality
//   - Captures local audio for network streaming (Desktop -> Phone)
//   - Plays received network audio (Phone -> Desktop)
class AudioEngine {
public:
    AudioEngine();
    ~AudioEngine();

    bool init();

    bool load_track(const Track& track);
    bool play();
    bool pause();
    bool stop();
    bool seek_ms(uint32_t ms);
    void set_volume(float volume);

    PlayerState state() const;
    uint32_t position_ms() const;
    uint32_t duration_ms() const;
    const Track& current_track() const;

    // Network streaming
    bool start_capture_send();
    void stop_capture();
    uint32_t capture_available(int16_t* out_buffer, uint32_t max_frames);
    bool feed_received_audio(const int16_t* pcm, uint32_t frame_count,
                             uint32_t channels, uint32_t sample_rate);

private:
    // miniaudio handles
    ma_engine* g_engine_ = nullptr;     // ma_engine*
    ma_decoder* g_decoder_ = nullptr;   // ma_decoder*
    ma_device* g_playback_device_ = nullptr; // ma_device*
    ma_device* g_capture_device_ = nullptr;  // ma_device*

    Track current_;
    std::atomic<PlayerState> state_{PlayerState::Stopped};
    std::atomic<uint32_t> position_ms_{0};
    std::atomic<uint32_t> duration_ms_{0};

    // Capture ring buffer (send direction)
    std::mutex capture_mtx_;
    std::deque<int16_t> capture_buffer_;
    std::atomic<bool> capture_running_{false};

    // Receive ring buffer (receive direction)
    std::mutex receive_mtx_;
    std::deque<int16_t> receive_buffer_;
    std::atomic<bool> receive_running_{false};

    float volume_ = 0.8f;
    uint32_t sample_rate_ = 44100;
    uint32_t channels_ = 2;

    static AudioEngine* g_audio_instance;

    static void on_output_data(void* device, void* output,
                               const void* input, uint32_t frame_count);
    static void on_capture_data(void* device, void* output,
                                const void* input, uint32_t frame_count);
};