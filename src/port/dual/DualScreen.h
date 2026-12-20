#pragma once

#ifdef __cplusplus
extern "C" {
#endif

// Called once before Starship builds the original display list.
void DualScreen_NewFrame(void);
// Append a target switch to the deferred display list. Return true if redirected.
int DualScreen_Begin(Gfx** displayList);
void DualScreen_End(Gfx** displayList);
int DualScreen_IsDrawingHud(void);

#ifdef __cplusplus
}
// Called only on the thread owning the graphics context, after a rendered frame.
void DualScreen_Present();
void DualScreen_Shutdown();
#endif
