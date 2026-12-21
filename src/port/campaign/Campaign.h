#pragma once
#include <stdint.h>

#define CVAR_CAMPAIGN_CHECKPOINTS "gCampaignCheckpointsEnabled"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct CampaignMapSelection {
    int32_t available, previousMissionStatus, alternateRoute;
} CampaignMapSelection;

// Campaign boundary values only. File encoding is explicit in CampaignFile.cpp.
typedef struct CampaignCheckpoint {
    int32_t level, mission, expert, clearPlayerInfo;
    int32_t totalHits, lives, bombs, lasers, savedRings, greatFoxIntact;
    int32_t planets[7], missionHits[7], medals[7], teamStatus[7];
    int32_t teamShields[6], savedTeamShields[6], previousTeamShields[6];
    int32_t previousSavedTeamShields[6], retryTeamShields[6];
    int32_t starWolfAlive[6], savedStarWolfAlive[6];
    int32_t cleared[30], pathStatus[24];
    CampaignMapSelection mapSelection;
} CampaignCheckpoint;

void Campaign_UpdatePreference(void);
int32_t Campaign_IsEnabled(void);
void Campaign_Refresh(void);
int32_t Campaign_HasCheckpoint(void);
int32_t Campaign_RequestContinue(void);
int32_t Campaign_Restore(CampaignMapSelection* selection);
void Campaign_StartNew(void);
void Campaign_SaveMission(int32_t level);
void Campaign_SaveMap(int32_t level, int32_t previousMissionStatus, int32_t alternateRoute);
void Campaign_End(void);
void Campaign_Leave(void);

int32_t Campaign_ValidateRoute(const CampaignCheckpoint* checkpoint);
int32_t CampaignFile_Read(CampaignCheckpoint* checkpoint);
int32_t CampaignFile_Write(const CampaignCheckpoint* checkpoint);
void CampaignFile_Remove(void);

#ifdef __cplusplus
}
#endif
