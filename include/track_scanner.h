#pragma once

#include "config.h"
#include <filesystem>

namespace fs = std::filesystem;

// Scan a folder recursively for audio files.
// Returns tracks with raw file paths (no decoding, no conversion).
std::vector<Track> scan_folder(const std::string& folder_path);

// Scan all configured folders and merge into library
std::vector<Track> scan_all_folders(const std::vector<std::string>& folders);

// Helper: is file an audio extension?
bool is_audio_file(const fs::path& path);

// Helper: generate stable track id from path
std::string make_track_id(const std::string& path);