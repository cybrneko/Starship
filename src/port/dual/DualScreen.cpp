#include <libultraship.h>
#include <Fast3D/interpreter.h>
#include <Fast3D/backends/gfx_rendering_api.h>
#include "port/Engine.h"
#include "DualScreen.h"
#include "BottomDisplay.h"

#include <array>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <chrono>
#include <filesystem>
#include <cstdio>

extern "C" void Game_InitViewport(Gfx** displayList, uint8_t cameraCount, uint8_t cameraIndex);

namespace {
constexpr int HudWidth = 320;
constexpr int HudHeight = 240;
constexpr float HudAspect = float(HudWidth) / HudHeight;
std::unique_ptr<BottomDisplay> bottom;
int framebuffer = -1;
bool initialized = false;
bool drawingHud = false;
bool hudUsed = false;
bool lastFrameHadHud = false;
float savedAspect = HudAspect;
std::array<uint16_t, HudWidth * HudHeight> pixels;
std::chrono::steady_clock::time_point nextPresentation;
}

extern "C" void DualScreen_NewFrame() {
    hudUsed = false;
    if (bottom) bottom->Poll();
}

extern "C" int DualScreen_IsDrawingHud() {
    return drawingHud;
}

extern "C" int DualScreen_Begin(Gfx** displayList) {
    static bool reported = false;
    if (!reported) {
        fprintf(stderr, "Starship: HUD pass requested, framebuffer=%d ready=%d\n", framebuffer, bottom && bottom->Ready());
        reported = true;
    }
    if (drawingHud || framebuffer < 0 || !bottom || !bottom->Ready()) return false;
    auto* interpreter = GameEngine_GetInterpreter();
    savedAspect = interpreter->mCurDimensions.aspect_ratio;
    interpreter->mCurDimensions.aspect_ratio = HudAspect;
    drawingHud = true;
    gsSPSetFB((*displayList)++, framebuffer);
    Game_InitViewport(displayList, 1, 0);
    gDPPipeSync((*displayList)++);
    gDPSetScissor((*displayList)++, G_SC_NON_INTERLACE, 0, 0, HudWidth, HudHeight);
    if (!hudUsed) {
        gDPSetCycleType((*displayList)++, G_CYC_FILL);
        gDPSetRenderMode((*displayList)++, G_RM_NOOP, G_RM_NOOP2);
        gDPSetFillColor((*displayList)++, 0);
        gDPFillRectangle((*displayList)++, 0, 0, HudWidth - 1, HudHeight - 1);
        gDPPipeSync((*displayList)++);
        gDPSetCycleType((*displayList)++, G_CYC_1CYCLE);
    }
    hudUsed = true;
    return true;
}

extern "C" void DualScreen_End(Gfx** displayList) {
    if (!drawingHud) return;
    gsSPResetFB((*displayList)++);
    Game_InitViewport(displayList, 1, 0);
    gDPSetScissor((*displayList)++, G_SC_NON_INTERLACE, 0, 0, HudWidth, HudHeight);
    GameEngine_GetInterpreter()->mCurDimensions.aspect_ratio = savedAspect;
    drawingHud = false;
}

void DualScreen_Present() {
#ifdef STARSHIP_BOTTOM_WAYLAND
    auto* interpreter = GameEngine_GetInterpreter();
    auto* api = interpreter->GetCurrentRenderingAPI();
    if (!initialized) {
        initialized = true;
        const char* setting = std::getenv("STARSHIP_DUAL");
        if (setting && std::strcmp(setting, "1") != 0) return;
        if (std::strcmp(api->GetName(), "OpenGL") != 0) return;
        if (!setting) {
            const char* runtime = std::getenv("XDG_RUNTIME_DIR");
            if (!runtime || !std::filesystem::exists(std::filesystem::path(runtime) / "gamescope-secondary")) return;
        }
        bottom = std::make_unique<BottomDisplay>();
    }
    if (!bottom) return;
    bottom->Poll();
    if (!bottom->Ready()) return;
    if (framebuffer < 0) {
        framebuffer = interpreter->CreateFrameBuffer(HudWidth, HudHeight, HudWidth, HudHeight, false);
        fprintf(stderr, "Starship: HUD framebuffer created (%d)\n", framebuffer);
        return;
    }
    if (!bottom->CanPresent()) return;
    auto now = std::chrono::steady_clock::now();
    if (hudUsed && now >= nextPresentation) {
        // The interpreter has finished and flushed the original HUD display list.
        // Offscreen OpenGL targets are inverted by Fast3D, so the first readback row is the top.
        api->ReadFramebufferToCPU(framebuffer, HudWidth, HudHeight, pixels.data());
        static bool reported = false;
        if (!reported) {
            size_t colored = 0;
            for (auto pixel : pixels) if (pixel & 0xfffe) colored++;
            fprintf(stderr, "Starship: first HUD readback, %zu non-black pixels\n", colored);
            reported = true;
        }
        bottom->Present(pixels.data(), HudWidth, HudHeight);
        lastFrameHadHud = true;
        nextPresentation = now + std::chrono::milliseconds(33);
    } else if (!hudUsed && lastFrameHadHud) {
        bottom->Present(nullptr, 0, 0);
        lastFrameHadHud = false;
    }
    bottom->Poll();
#endif
}

void DualScreen_Shutdown() {
    bottom.reset();
}
