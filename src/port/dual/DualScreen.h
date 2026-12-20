#pragma once

// 320:278 approximates the Thor's 1240:1080 panel without stretching assets.
#define DUAL_HUD_WIDTH 320
#define DUAL_HUD_HEIGHT 278
#define DUAL_RADIO_PORTRAIT_X 14
#define DUAL_RADIO_PORTRAIT_Y 198
#define DUAL_RADIO_BOX_X 84
#define DUAL_RADIO_NAME_Y 185
#define DUAL_RADIO_TEAM_Y 178

#ifdef __cplusplus
extern "C" {
#endif

// Called once before Starship builds the original display list.
void DualScreen_NewFrame(void);
void DualScreen_SetPaused(int paused);
// Append a target switch to the deferred display list. Return true if redirected.
int DualScreen_Begin(Gfx** displayList);
void DualScreen_End(Gfx** displayList);
int DualScreen_IsDrawingHud(void);
float DualScreen_UIScale(void);
void DualScreen_SetViewport(Gfx** displayList, int orthographic);

#ifdef __cplusplus
}
// Called only on the thread owning the graphics context, after a rendered frame.
void DualScreen_Present();
void DualScreen_Shutdown();
#endif
