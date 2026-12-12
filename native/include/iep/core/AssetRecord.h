#pragma once
#include <cstdint>
#include <string>

namespace iep::core {
struct AssetRecord {
    std::int64_t id{0};
    std::string pathUtf8;
    std::string rootUtf8;
    std::string nameUtf8;
    std::string extension;
    std::string format;
    std::string mode;
    std::string sha256;
    std::string metadataJson{"{}"};
    std::string status{"ok"};
    std::string error;
    std::int64_t size{0};
    std::int64_t mtimeNs{0};
    int width{0};
    int height{0};
    int frames{1};
    int bitDepth{0};
    std::string phash;
    std::string dhash;
};
} // namespace iep::core
