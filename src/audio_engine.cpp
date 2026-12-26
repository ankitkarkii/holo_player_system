#include "audio_engine.h"
#include <algorithm>
#include <iostream>
#include <cstring>

// ===========================================================================
// miniaudio integration
// Download: https://github.com/mackron/miniaudio
// Place: third_party/miniaudio.h  +  third_party/miniaudio.c
// ===========================================================================
#include "miniaudio.h"

AudioEngine* AudioEngine::g_audio_instance = nullptr;

// ---------------------------------------------------------------------------
// Construction / destruction
// ---------------------------------------------------------------------------
AudioEngine::AudioEngine() {
    g_audio_instance = this;
}

AudioEngine::~AudioEngine() {
    stop();
    g_audio_instance = nullptr;
}

// ---------------------------------------------------------------------------
// Init: open playback device (and prepare for capture later)
// ---------------------------------------------------------------------------
bool AudioEngine::init() {
    ma_result result;

    // 1. Initialize the engine (mixing, volume, etc.)
    result = ma_engine_init(nullptr, &g_engine_);
    if (result != MA_SUCCESS) {
        std::cerr << "[audio] ma_engine_init failed\n";
        return false;
    }

    ma_engine_set_volume(g_engine_, volume_);

    // 2. Open default playback device
    ma_device_config deviceConfig = ma_device_config_init(ma_device_type_playback);
    deviceConfig.playback.format   = ma_format_f32;
    deviceConfig.playback.channels = channels_;
    deviceConfig.sampleRate        = sample_rate_;
    deviceConfig.dataCallback      = AudioEngine::on_output_data;
    deviceConfig.pUserData         = this;

    result = ma_device_init(nullptr, &deviceConfig, &g_playback_device_);
    if (result != MA_SUCCESS) {
        std::cerr << "[audio] ma_device_init (playback) failed\n";
        ma_engine_uninit(g_engine_);
        return false;
    }

    result = ma_device_start(g_playback_device_);
    if (result != MA_SUCCESS) {
        std::cerr << "[audio] ma_device_start (playback) failed\n";
        ma_device_uninit(&g_playback_device_);
        ma_engine_uninit(g_engine_);
        return false;
    }

    std::cout << "[audio] engine + playback device ready\n";
    return true;
}

// ---------------------------------------------------------------------------
// Track loading: decode file info, no playback yet
// ---------------------------------------------------------------------------
bool AudioEngine::load_track(const Track& track) {
    stop();

    if (g_decoder_) {
        ma_decoder_uninit(g_decoder_);
        delete g_decoder_;
        g_decoder_ = nullptr;
    }

    g_decoder_ = new ma_decoder();
    ma_result result = ma_decoder_init_file(track.path.c_str(), nullptr, g_decoder_);
    if (result != MA_SUCCESS) {
        std::cerr << "[audio] failed to decode: " << track.path << "\n";
        delete g_decoder_;
        g_decoder_ = nullptr;
        return false;
    }

    // Compute duration in ms from PCM frame count
    uint64_t totalFrames = 0;
    ma_decoder_get_length_in_pcm_frames(g_decoder_, &totalFrames);
    duration_ms_ = (uint32_t)((totalFrames * 1000) / g_decoder_->outputSampleRate);

    current_ = track;
    position_ms_ = 0;
    state_ = PlayerState::Stopped;

    std::cout << "[audio] loaded: " << track.title
              << " | " << track.format
              << " | " << g_decoder_->outputSampleRate << "Hz"
              << " | " << duration_ms_ << "ms\n";
    return true;
}

// ---------------------------------------------------------------------------
// Playback control
// ---------------------------------------------------------------------------
bool AudioEngine::play() {
    if (!g_decoder_) return false;
    state_ = PlayerState::Playing;
    ma_engine_set_volume(g_engine_, volume_);
    return true;
}

bool AudioEngine::pause() {
    state_ = PlayerState::Paused;
    return true;
}

bool AudioEngine::stop() {
    state_ = PlayerState::Stopped;
    position_ms_ = 0;
    if (g_decoder_) {
        ma_decoder_seek_to_pcm_frame(g_decoder_, 0);
    }
    return true;
}

bool AudioEngine::seek_ms(uint32_t ms) {
    if (!g_decoder_) return false;
    uint64_t frame = (uint64_t)ms * g_decoder_->outputSampleRate / 1000;
    ma_decoder_seek_to_pcm_frame(g_decoder_, frame);
    position_ms_ = ms;
    return true;
}

void AudioEngine::set_volume(float volume) {
    volume_ = std::clamp(volume, 0.0f, 1.0f);
    if (g_engine_) ma_engine_set_volume(g_engine_, volume_);
}

PlayerState AudioEngine::state() const { return state_.load(); }
uint32_t AudioEngine::position_ms() const { return position_ms_.load(); }
uint32_t AudioEngine::duration_ms() const { return duration_ms_.load(); }
const Track& AudioEngine::current_track() const { return current_; }

// ---------------------------------------------------------------------------
// Output device callback: feed decoded PCM to speakers
// ---------------------------------------------------------------------------
void AudioEngine::on_output_data(void* device, void* output,
                                 const void* /*input*/, uint32_t frame_count) {
    if (!g_audio_instance || !g_audio_instance->g_decoder_) {
        std::memset(output, 0, frame_count * sizeof(float) * 2);
        return;
    }

    AudioEngine* self = g_audio_instance;
    if (self->state_ != PlayerState::Playing) {
        std::memset(output, 0, frame_count * sizeof(float) * 2);
        return;
    }

    // Read decoded frames. miniaudio decoder outputs f32 by default.
    ma_decoder_read_pcm_frames(self->g_decoder_, output, frame_count, nullptr);

    // Update position tracker
    self->position_ms_ += (frame_count * 1000) / self->sample_rate_;

    // If decoder reached end, auto-stop
    uint64_t cursor = 0;
    ma_decoder_get_cursor_in_pcm_frames(self->g_decoder_, &cursor);
    uint64_t length = 0;
    ma_decoder_get_length_in_pcm_frames(self->g_decoder_, &length);
    if (cursor >= length) {
        self->state_ = PlayerState::Stopped;
        self->position_ms_ = self->duration_ms_;
    }
}

// ---------------------------------------------------------------------------
// Capture (send direction): microphone / loopback -> network
// ---------------------------------------------------------------------------
bool AudioEngine::start_capture_send() {
    if (capture_running_) return true;

    ma_device_config capConfig = ma_device_config_init(ma_device_type_capture);
    capConfig.capture.format   = ma_format_s16;
    capConfig.capture.channels = channels_;
    capConfig.sampleRate       = sample_rate_;
    capConfig.dataCallback     = AudioEngine::on_capture_data;
    capConfig.pUserData        = this;

    ma_result result = ma_device_init(nullptr, &capConfig, &g_capture_device_);
    if (result != MA_SUCCESS) {
        std::cerr << "[audio] capture device init failed\n";
        return false;
    }

    capture_running_ = true;
    result = ma_device_start(g_capture_device_);
    if (result != MA_SUCCESS) {
        std::cerr << "[audio] capture device start failed\n";
        ma_device_uninit(&g_capture_device_);
        capture_running_ = false;
        return false;
    }

    std::cout << "[audio] capture started (sending to network)\n";
    return true;
}

void AudioEngine::stop_capture() {
    if (!capture_running_) return;
    capture_running_ = false;
    if (g_capture_device_) {
        ma_device_stop(g_capture_device_);
        ma_device_uninit(&g_capture_device_);
        g_capture_device_ = nullptr;
    }
    std::lock_guard<std::mutex> lock(capture_mtx_);
    capture_buffer_.clear();
    std::cout << "[audio] capture stopped\n";
}

uint32_t AudioEngine::capture_available(int16_t* out_buffer, uint32_t max_frames) {
    std::lock_guard<std::mutex> lock(capture_mtx_);
    uint32_t available = static_cast<uint32_t>(capture_buffer_.size());
    uint32_t to_copy = std::min(available, max_frames);
    for (uint32_t i = 0; i < to_copy; ++i) {
        out_buffer[i] = capture_buffer_.front();
        capture_buffer_.pop_front();
    }
    return to_copy;
}

// ---------------------------------------------------------------------------
// Receive (receive direction): network PCM -> local playback
// ---------------------------------------------------------------------------
bool AudioEngine::feed_received_audio(const int16_t* pcm, uint32_t frame_count,
                                      uint32_t channels, uint32_t sample_rate) {
    // Write into receive buffer; output callback will drain it
    std::lock_guard<std::mutex> lock(receive_mtx_);
    uint32_t samples = frame_count * channels;
    for (uint32_t i = 0; i < samples; ++i) {
        receive_buffer_.push_back(pcm[i]);
    }
    receive_running_ = true;
    return true;
}

void AudioEngine::on_capture_data(void* /*device*/, void* /*output*/,
                                  const void* input, uint32_t frame_count) {
    if (!g_audio_instance || !g_audio_instance->capture_running_) return;

    const int16_t* in = static_cast<const int16_t*>(input);
    uint32_t frame_channels = 2; // stereo capture

    std::lock_guard<std::mutex> lock(g_audio_instance->capture_mtx_);
    for (uint32_t i = 0; i < frame_count * frame_channels; ++i) {
        g_audio_instance->capture_buffer_.push_back(in[i]);
    }
}