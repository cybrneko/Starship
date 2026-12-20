#include "Companion.h"
#include <filesystem>
#include <iostream>
#include <memory>

// Use the same pinned Torch implementation as Starship's interactive extractor.
// Run from the source directory, where config.yml, assets/ and port/ reside.
int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "Usage: starship-assets <path-to-supported-player-ROM.z64>\n";
        return 2;
    }
    if (!std::filesystem::is_regular_file(argv[1]) || !std::filesystem::exists("config.yml") ||
        !std::filesystem::is_directory("port")) {
        std::cerr << "Run from the Starship source directory and supply your own supported ROM.\n";
        return 2;
    }
    if (std::filesystem::exists("sf64.o2r") || std::filesystem::exists("starship.o2r")) {
        std::cerr << "An asset archive already exists. Keep it or move it aside before extracting again.\n";
        return 2;
    }
    try {
        auto extractor = std::make_unique<Companion>(std::filesystem::path(argv[1]), ArchiveType::O2R, false);
        Companion::Instance = extractor.get();
        extractor->Init(ExportType::Binary);
        Companion::Pack("port", "starship.o2r", ArchiveType::O2R);
        Companion::Instance = nullptr;
        return std::filesystem::is_regular_file("sf64.o2r") && std::filesystem::is_regular_file("starship.o2r") ? 0 : 1;
    } catch (const std::exception& e) {
        std::cerr << "Asset extraction failed: " << e.what() << '\n';
        return 1;
    }
}
