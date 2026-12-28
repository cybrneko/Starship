#pragma once

#define CVAR_DUAL_SCREEN_ENABLED "gDualScreenEnabled"
#define CVAR_DUAL_SCREEN_DEVICE_STATUS "gDualScreenDeviceStatus"
#define CVAR_DUAL_SCREEN_DYNAMIC_LAYOUT "gDualScreenDynamicLayout"

// Logical coordinates at exactly the Thor's 1240:1080 aspect ratio.
#define DUAL_HUD_WIDTH 310
#define DUAL_HUD_HEIGHT 270
#define DUAL_RADAR_VIEWPORT_OFFSET (DUAL_HUD_HEIGHT - 240)
#define DUAL_RADIO_PORTRAIT_X 14
#define DUAL_RADIO_PORTRAIT_Y 98
#define DUAL_RADIO_BOX_X 84
#define DUAL_RADIO_NAME_Y 85
#define DUAL_RADIO_TEAM_Y 78
#define DUAL_STATUS_LEFT 214
#define DUAL_STATUS_TOP 235

typedef enum {
    DUAL_BATTERY_NORMAL,
    DUAL_BATTERY_CHARGING,
    DUAL_BATTERY_FULL,
} DualScreenBatteryState;

typedef struct {
    char clockText[6];
    int batteryPercent;
    DualScreenBatteryState batteryState;
} DualScreenDeviceStatus;

typedef enum {
    DUAL_IDLE_NONE,
    DUAL_IDLE_BLACK,
    DUAL_IDLE_TITLE,
    DUAL_IDLE_MENU,
} DualScreenIdleMode;

#ifdef __cplusplus
extern "C" {
#endif

// Called once before Starship builds the original display list.
void DualScreen_NewFrame(void);
void DualScreen_SetPaused(int paused);
int DualScreen_IsAvailable(void);
// Append a target switch to the deferred display list. Return true if redirected.
int DualScreen_Begin(Gfx** displayList);
// Draw the idle panel only when no other lower-display content is active.
int DualScreen_BeginIdle(Gfx** displayList, DualScreenIdleMode mode);
void DualScreen_End(Gfx** displayList);
int DualScreen_IsDrawingHud(void);
int DualScreen_IsDeviceStatusEnabled(void);
int DualScreen_HudWidth(void);
int DualScreen_HudHeight(void);
float DualScreen_UIScale(void);
void DualScreen_SetViewport(Gfx** displayList, int orthographic);
void DualScreen_SetRadarViewport(Gfx** displayList);
void DualScreen_SetMapViewport(Gfx** displayList, int route);
void DualScreen_SetPrologueViewport(Gfx** displayList);
const DualScreenDeviceStatus* DualScreen_GetDeviceStatus(void);
void DualScreen_DrawDeviceStatus(void);
void DualScreen_DrawMapDeviceStatus(void);

// Keep the original Thor layout as a minimum-size canvas. Extra space
// is distributed between the existing groups without stretching glyphs.
static inline int DualScreen_ExtraWidth(void) { return DualScreen_HudWidth() - DUAL_HUD_WIDTH; }
static inline int DualScreen_ExtraHeight(void) { return DualScreen_HudHeight() - DUAL_HUD_HEIGHT; }
static inline int DualScreen_CenterOffsetX(void) { return DualScreen_ExtraWidth() / 2; }
static inline int DualScreen_RadioOffsetY(void) { return DualScreen_ExtraHeight() / 4; }
static inline int DualScreen_RadarOffsetY(void) { return DualScreen_ExtraHeight() * 3 / 4; }
static inline int DualScreen_MapOffsetX(void) { return (DualScreen_HudWidth() - 320) / 2; }
static inline int DualScreen_MapRouteOffsetY(void) { return DualScreen_HudHeight() / 2 - 199; }

#ifdef __cplusplus
}
// Called only on the thread owning the graphics context, after a rendered frame.
void DualScreen_Present();
void DualScreen_Shutdown();
bool DualScreen_LaunchAllows();
bool DualScreen_LayoutChanged();
extern double perfHudCaptureMs;
extern double perfHudReadMs;
extern double perfHudSubmitMs;
#endif
