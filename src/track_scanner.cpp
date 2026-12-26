#include "track_scanner.h"
#include <fstream>
#include <sstream>
#include <algorithm>
#include <cctype>

static std::string to_lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c){ return std::tolower(c); });
    return s;
}

static std::string read_tag_safe(const std::string& path, const std::string& tag_name) {
    // TODO: integrate dr_libs / taglib for real metadata parsing.
    // For now return empty — system first, metadata later.
    (void)path; (void)tag_name;
    return {};
}

bool is_audio_file(const fs::path& path) {
    std::string ext = to_lower(path.extension().string());
    return ext == ".mp3" || ext == ".flac" || ext == ".wav" ||
           ext == ".m4a" || ext == ".aac" || ext == ".ogg" ||
           ext == ".wma" || ext == ".opus";
}

std::string make_track_id(const std::string& path) {
    // Simple stable hash of the path (could use std::hash or xxhash later)
    std::size_t h = std::hash<std::string>{}(path);
    return "track-" + std::to_string(h);
}

std::vector<Track> scan_folder(const std::string& folder_path) {
    std::vector<Track> tracks;
    std::error_code ec;

    for (const auto& entry : fs::recursive_directory_iterator(folder_path, ec)) {
        if (ec) { ec.clear(); continue; }
        if (!entry.is_regular_file()) continue;
        if (!is_audio_file(entry.path())) continue;

        Track t;
        t.id = make_track_id(entry.path().string());
        t.path = entry.path().string();
        t.folder_name = fs::path(folder_path).filename().string();

        // Metadata extraction (title/artist/album/duration/sample_rate/bit_depth)
        // goes here via dr_libs when integrated. Placeholders below:
        t.title = entry.path().stem().string();
        t.artist = "Unknown";
        t.album = "Unknown";
        t.format = entry.path().extension().string().substr(1); // strip leading dot

        tracks.push_back(t);
    }

    // Sort by title for stable ordering
    std::sort(tracks.begin(), tracks.end(),
              [](const Track& a, const Track& b){ return a.title < b.title; });

    return tracks;
}

std::vector<Track> scan_all_folders(const std::vector<std::string>& folders) {
    std::vector<Track> all;
    for (const auto& f : folders) {
        auto tracks = scan_folder(f);
        all.insert(all.end(), tracks.begin(), tracks.end());
    }
    return all;
}