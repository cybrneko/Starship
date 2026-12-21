#include "Companion.h"
#include <filesystem>
#include <iostream>
#include <memory>
#include <string_view>

// Use the same pinned Torch implementation as Starship's interactive extractor.
// Run from the source or release directory containing config.yml, assets/
// and port/. The port archive can also be packed independently of the ROM.
int main(int argc, char** argv) {
    namespace fs = std::filesystem;
    const bool portOnly = argc >= 2 && std::string_view(argv[1]) == "--port-only";
    if ((!portOnly && argc != 2) || (portOnly && argc > 3)) {
        std::cerr << "Usage: starship-assets <path-to-supported-player-ROM.z64>\n"
                     "       starship-assets --port-only [output.o2r]\n";
        return 2;
    }
    const fs::path portArchive = portOnly && argc == 3 ? argv[2] : "starship.o2r";

    try {
        if (!portOnly) {
            if (fs::is_regular_file("sf64.o2r")) {
                std::cout << "Keeping existing sf64.o2r.\n";
            } else {
                if (fs::exists("sf64.o2r") || !fs::is_regular_file(argv[1]) ||
                    !fs::is_regular_file("config.yml") || !fs::is_directory("assets")) {
                    std::cerr << "Run from the Starship source or release directory and supply your own supported ROM.\n";
                    return 2;
                }
                auto extractor = std::make_unique<Companion>(fs::path(argv[1]), ArchiveType::O2R, false);
                Companion::Instance = extractor.get();
                extractor->Init(ExportType::Binary);
                Companion::Instance = nullptr;
                if (!fs::is_regular_file("sf64.o2r")) return 1;
            }
        }

        if (fs::is_regular_file(portArchive)) {
            std::cout << "Keeping existing " << portArchive.string() << ".\n";
        } else {
            if (fs::exists(portArchive) || !fs::is_directory("port")) {
                std::cerr << "Run from a directory containing the Starship port/ assets and use a new output path.\n";
                return 2;
            }
            Companion::Pack("port", portArchive.string(), ArchiveType::O2R);
        }
        return fs::is_regular_file(portArchive) ? 0 : 1;
    } catch (const std::exception& e) {
        std::cerr << "Asset extraction failed: " << e.what() << '\n';
        return 1;
    }
}
