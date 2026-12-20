#include "Campaign.h"
#include "libultraship/src/Context.h"
#include <nlohmann/json.hpp>
#include <filesystem>
#include <fstream>
#include <cstdio>
#include <system_error>
#ifdef __linux__
#include <unistd.h>
#endif

using nlohmann::json;
namespace fs = std::filesystem;

namespace {
constexpr int FormatVersion = 2;
constexpr size_t MaxFileSize = 64 * 1024;

fs::path CheckpointPath() {
    return Ship::Context::GetPathRelativeToAppDirectory("campaign-checkpoint.json");
}

int32_t Int(const json& node, int32_t low, int32_t high) {
    if (!node.is_number_integer()) throw std::runtime_error("expected an integer");
    if (node.is_number_unsigned() && node.get<uint64_t>() > uint64_t(high)) {
        throw std::runtime_error("integer out of range");
    }
    int64_t value = node.get<int64_t>();
    if (value < low || value > high) throw std::runtime_error("integer out of range");
    return static_cast<int32_t>(value);
}

template<size_t N>
void ReadArray(const json& node, int32_t (&values)[N], int32_t low, int32_t high) {
    if (!node.is_array() || node.size() != N) throw std::runtime_error("invalid array size");
    for (size_t i = 0; i < N; i++) values[i] = Int(node.at(i), low, high);
}

json Encode(const CampaignCheckpoint& c) {
    return {
        { "version", FormatVersion }, { "level", c.level }, { "mission", c.mission },
        { "expert", c.expert }, { "new_run", c.clearPlayerInfo }, { "total_hits", c.totalHits },
        { "lives", c.lives }, { "bombs", c.bombs }, { "lasers", c.lasers },
        { "saved_rings", c.savedRings }, { "great_fox_intact", c.greatFoxIntact },
        { "planets", c.planets }, { "mission_hits", c.missionHits }, { "medals", c.medals },
        { "team_status", c.teamStatus }, { "team_shields", c.teamShields },
        { "saved_team_shields", c.savedTeamShields }, { "previous_team_shields", c.previousTeamShields },
        { "previous_saved_team_shields", c.previousSavedTeamShields }, { "retry_team_shields", c.retryTeamShields },
        { "star_wolf_alive", c.starWolfAlive }, { "saved_star_wolf_alive", c.savedStarWolfAlive },
        { "level_clear_status", c.cleared }, { "path_status", c.pathStatus },
        { "map_selection", c.mapSelection.available },
        { "previous_mission_status", c.mapSelection.previousMissionStatus },
        { "alternate_route", c.mapSelection.alternateRoute },
    };
}

CampaignCheckpoint Decode(const json& data) {
    const int version = Int(data.at("version"), 1, FormatVersion);
    CampaignCheckpoint c{};
    c.level = Int(data.at("level"), 0, 19);
    c.mission = Int(data.at("mission"), 0, 6);
    c.expert = Int(data.at("expert"), 0, 1);
    c.clearPlayerInfo = Int(data.at("new_run"), 0, 1);
    c.totalHits = Int(data.at("total_hits"), 0, 1000000);
    c.lives = Int(data.at("lives"), 0, 99);
    c.bombs = Int(data.at("bombs"), 0, 9);
    c.lasers = Int(data.at("lasers"), 0, 3);
    c.savedRings = Int(data.at("saved_rings"), 0, 255);
    c.greatFoxIntact = Int(data.at("great_fox_intact"), 0, 1);
    ReadArray(data.at("planets"), c.planets, -1, 14);
    ReadArray(data.at("mission_hits"), c.missionHits, 0, 1000000);
    ReadArray(data.at("medals"), c.medals, 0, 1);
    ReadArray(data.at("team_status"), c.teamStatus, 0, 0x00ffffff);
    ReadArray(data.at("team_shields"), c.teamShields, -2, 255);
    ReadArray(data.at("saved_team_shields"), c.savedTeamShields, -2, 255);
    ReadArray(data.at("previous_team_shields"), c.previousTeamShields, -2, 255);
    ReadArray(data.at("previous_saved_team_shields"), c.previousSavedTeamShields, -2, 255);
    ReadArray(data.at("retry_team_shields"), c.retryTeamShields, -2, 255);
    ReadArray(data.at("star_wolf_alive"), c.starWolfAlive, 0, 1);
    ReadArray(data.at("saved_star_wolf_alive"), c.savedStarWolfAlive, 0, 1);
    ReadArray(data.at("level_clear_status"), c.cleared, 0, 2);
    ReadArray(data.at("path_status"), c.pathStatus, 0, 11);
    if (version >= 2) {
        c.mapSelection.available = Int(data.at("map_selection"), 0, 1);
        c.mapSelection.previousMissionStatus = Int(data.at("previous_mission_status"), 0, 2);
        c.mapSelection.alternateRoute = Int(data.at("alternate_route"), 0, 1);
    }
    if (!Campaign_ValidateRoute(&c)) throw std::runtime_error("invalid campaign route");
    return c;
}
}

extern "C" int32_t CampaignFile_Read(CampaignCheckpoint* checkpoint) {
    try {
        auto path = CheckpointPath();
        if (!fs::exists(path)) return false;
        if (fs::file_size(path) > MaxFileSize) throw std::runtime_error("checkpoint is too large");
        std::ifstream file(path);
        if (!file) throw std::runtime_error("cannot open checkpoint");
        *checkpoint = Decode(json::parse(file));
        return true;
    } catch (const std::exception& e) {
        fprintf(stderr, "Starship: campaign checkpoint ignored (%s)\n", e.what());
        return false;
    }
}

extern "C" int32_t CampaignFile_Write(const CampaignCheckpoint* checkpoint) {
    fs::path temporary;
    try {
        auto data = Encode(*checkpoint);
        Decode(data); // Validate snapshots using the same rules as loaded checkpoints.
        auto path = CheckpointPath();
        auto contents = data.dump(2) + "\n";
#ifdef __linux__
        std::string pattern = path.string() + ".tmp.XXXXXX";
        int fd = mkstemp(pattern.data());
        if (fd < 0) throw std::runtime_error("cannot create checkpoint temporary file");
        temporary = pattern;
        FILE* file = fdopen(fd, "wb");
        if (!file) { close(fd); throw std::runtime_error("cannot open checkpoint temporary file"); }
        bool ok = fwrite(contents.data(), 1, contents.size(), file) == contents.size();
        ok = fflush(file) == 0 && ok;
        ok = fsync(fd) == 0 && ok;
        ok = fclose(file) == 0 && ok;
        if (!ok) throw std::runtime_error("cannot write checkpoint");
#else
        temporary = path.string() + ".tmp";
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        file << contents;
        file.close();
        if (!file) throw std::runtime_error("cannot write checkpoint");
#endif
        fs::rename(temporary, path);
        fprintf(stderr, "Starship: saved campaign %s mission %d (level %d)\n",
                checkpoint->mapSelection.available ? "map before" : "start of",
                checkpoint->mission + 1, checkpoint->level);
        return true;
    } catch (const std::exception& e) {
        std::error_code ec;
        if (!temporary.empty()) fs::remove(temporary, ec);
        fprintf(stderr, "Starship: campaign checkpoint save failed (%s)\n", e.what());
        return false;
    }
}

extern "C" void CampaignFile_Remove() {
    std::error_code ec;
    fs::remove(CheckpointPath(), ec);
    if (ec) fprintf(stderr, "Starship: could not remove campaign checkpoint (%s)\n", ec.message().c_str());
}
