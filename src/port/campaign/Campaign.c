#include "global.h"
#include "Campaign.h"

extern PlanetId Map_GetPlanetId(LevelId level);
extern s32 Map_GetPathId(PlanetId start, PlanetId end);
extern int32_t Map_ValidateCampaignSelection(PlanetId previous, PlanetId selected, MissionStatus status, int32_t alternate);

static CampaignCheckpoint sCheckpoint;
static bool sAvailable;
static bool sContinue;
static bool sActive;
static bool sEnabled = true;
static bool sOwnsCheckpoint;

int32_t Campaign_ValidateRoute(const CampaignCheckpoint* c) {
    switch (c->level) {
        case LEVEL_CORNERIA: case LEVEL_METEO: case LEVEL_SECTOR_X:
        case LEVEL_AREA_6: case LEVEL_SECTOR_Y: case LEVEL_VENOM_1:
        case LEVEL_SOLAR: case LEVEL_ZONESS: case LEVEL_MACBETH:
        case LEVEL_TITANIA: case LEVEL_AQUAS: case LEVEL_FORTUNA:
        case LEVEL_KATINA: case LEVEL_BOLSE: case LEVEL_SECTOR_Z:
        case LEVEL_VENOM_2:
            break;
        default:
            return false;
    }
    if (c->mission < 0 || c->mission >= 7 || c->planets[0] != PLANET_CORNERIA ||
        c->planets[c->mission] != Map_GetPlanetId(c->level)) {
        return false;
    }
    for (s32 i = 1; i <= c->mission; i++) {
        if (c->planets[i] < 0 || c->planets[i] >= PLANET_MAX ||
            Map_GetPathId(c->planets[i - 1], c->planets[i]) >= 24) {
            return false;
        }
    }
    if (c->mapSelection.available &&
        (c->mission == 0 || !Map_ValidateCampaignSelection(c->planets[c->mission - 1], c->planets[c->mission],
                                                           c->mapSelection.previousMissionStatus,
                                                           c->mapSelection.alternateRoute))) {
        return false;
    }
    return true;
}

void Campaign_UpdatePreference(void) {
    bool enabled = CVarGetInteger(CVAR_CAMPAIGN_CHECKPOINTS, 1) != 0;
    if (enabled != sEnabled) {
        sEnabled = enabled;
        Campaign_Refresh();
    }
}

int32_t Campaign_IsEnabled(void) { return sEnabled; }

void Campaign_Refresh(void) {
    sContinue = false;
    sAvailable = sEnabled && CampaignFile_Read(&sCheckpoint);
}

int32_t Campaign_HasCheckpoint(void) { return sEnabled && sAvailable; }

int32_t Campaign_RequestContinue(void) {
    sContinue = sEnabled && CampaignFile_Read(&sCheckpoint);
    sAvailable = sContinue;
    return sContinue;
}

static void Campaign_Save(int32_t level, CampaignMapSelection selection) {
    CampaignCheckpoint c = { 0 };
    if (!sEnabled || !sActive || gVersusMode || gMissionNumber < 0 || gMissionNumber >= 7) return;
    c.level = level;
    c.mission = gMissionNumber;
    c.expert = gExpertMode;
    c.clearPlayerInfo = !!gClearPlayerInfo;
    c.totalHits = gTotalHits;
    c.lives = gLifeCount[0];
    c.bombs = gBombCount[0];
    c.lasers = gLaserStrength[0];
    c.savedRings = gSavedGoldRingCount[0];
    c.greatFoxIntact = !!gGreatFoxIntact;
    c.mapSelection = selection;
    for (s32 i = 0; i < 7; i++) {
        c.planets[i] = gMissionPlanet[i];
        c.missionHits[i] = gMissionHitCount[i];
        c.medals[i] = gMissionMedal[i];
        c.teamStatus[i] = gMissionTeamStatus[i];
    }
    // Venom is entered directly from Bolse/Area 6 without the map overlay.
    c.planets[c.mission] = Map_GetPlanetId(level);
    for (s32 i = 0; i < TEAM_ID_MAX; i++) {
        c.teamShields[i] = gTeamShields[i];
        c.savedTeamShields[i] = gSavedTeamShields[i];
        c.previousTeamShields[i] = gPrevPlanetTeamShields[i];
        c.previousSavedTeamShields[i] = gPrevPlanetSavedTeamShields[i];
        c.retryTeamShields[i] = D_ctx_80177C58[i];
        c.starWolfAlive[i] = !!gStarWolfTeamAlive[i];
        c.savedStarWolfAlive[i] = !!gSavedStarWolfTeamAlive[i];
    }
    for (s32 i = 0; i < 30; i++) c.cleared[i] = gLeveLClearStatus[i];
    for (s32 i = 0; i < 24; i++) c.pathStatus[i] = gPlanetPathStatus[i];
    if (CampaignFile_Write(&c)) {
        sAvailable = true;
        sOwnsCheckpoint = true;
        sCheckpoint = c;
    }
}

void Campaign_SaveMission(int32_t level) {
    Campaign_Save(level, (CampaignMapSelection) { 0 });
}

void Campaign_SaveMap(int32_t level, int32_t previousMissionStatus, int32_t alternateRoute) {
    if (level == LEVEL_UNK_M1) return;
    Campaign_Save(level, (CampaignMapSelection) { true, previousMissionStatus, !!alternateRoute });
}

void Campaign_StartNew(void) {
    sActive = true;
    sContinue = false;
    sOwnsCheckpoint = false;
    if (!sEnabled) return;
    // Match the new-run branch of Player_Setup, even if a prior run was abandoned.
    gClearPlayerInfo = true;
    gTotalHits = gHitCount = 0;
    gLifeCount[0] = 2;
    gBombCount[0] = 3;
    gLaserStrength[0] = LASERS_SINGLE;
    gGoldRingCount[0] = gSavedGoldRingCount[0] = 0;
    gGreatFoxIntact = true;
    for (s32 i = 0; i < TEAM_ID_MAX; i++) {
        gTeamShields[i] = gSavedTeamShields[i] = gPrevPlanetTeamShields[i] = gPrevPlanetSavedTeamShields[i] = 255;
        D_ctx_80177C58[i] = 255;
        gStarWolfTeamAlive[i] = gSavedStarWolfTeamAlive[i] = true;
    }
    for (s32 i = 0; i < 30; i++) gLeveLClearStatus[i] = 0;
    Campaign_SaveMission(LEVEL_CORNERIA);
}

int32_t Campaign_Restore(CampaignMapSelection* selection) {
    if (!sEnabled || !sContinue) return false;
    sContinue = false;
    sActive = true;
    sOwnsCheckpoint = true;
    const CampaignCheckpoint* c = &sCheckpoint;
    *selection = c->mapSelection;
    gCurrentLevel = c->level;
    gMissionNumber = c->mission;
    gExpertMode = c->expert;
    gClearPlayerInfo = c->clearPlayerInfo;
    gTotalHits = c->totalHits;
    gLifeCount[0] = c->lives;
    gBombCount[0] = c->bombs;
    gLaserStrength[0] = c->lasers;
    gGoldRingCount[0] = gSavedGoldRingCount[0] = c->savedRings;
    gGreatFoxIntact = c->greatFoxIntact;
    gHitCount = gSavedHitCount = 0;
    gNextLevelPhase = 0;
    for (s32 i = 0; i < 7; i++) {
        gMissionPlanet[i] = c->planets[i];
        gMissionHitCount[i] = c->missionHits[i];
        gMissionMedal[i] = c->medals[i];
        gMissionTeamStatus[i] = c->teamStatus[i];
    }
    for (s32 i = 0; i < TEAM_ID_MAX; i++) {
        gTeamShields[i] = c->teamShields[i];
        gSavedTeamShields[i] = c->savedTeamShields[i];
        gPrevPlanetTeamShields[i] = c->previousTeamShields[i];
        gPrevPlanetSavedTeamShields[i] = c->previousSavedTeamShields[i];
        D_ctx_80177C58[i] = c->retryTeamShields[i];
        gStarWolfTeamAlive[i] = c->starWolfAlive[i];
        gSavedStarWolfTeamAlive[i] = c->savedStarWolfAlive[i];
    }
    for (s32 i = 0; i < 30; i++) gLeveLClearStatus[i] = c->cleared[i];
    for (s32 i = 0; i < 24; i++) gPlanetPathStatus[i] = c->pathStatus[i];
    return true;
}

void Campaign_End(void) {
    if (sEnabled && sActive && sOwnsCheckpoint) {
        CampaignFile_Remove();
        sAvailable = false;
    }
    Campaign_Leave();
}

void Campaign_Leave(void) {
    sActive = false;
    sContinue = false;
    sOwnsCheckpoint = false;
}
