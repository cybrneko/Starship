#include <libultraship.h>
#include <Fast3D/interpreter.h>
#include <Fast3D/backends/gfx_rendering_api.h>
#include <window/Window.h>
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
constexpr int HudWidth = DUAL_HUD_WIDTH;
constexpr int HudHeight = DUAL_HUD_HEIGHT;
// Render at twice the logical resolution. The 1.5x HUD assets get three
// render pixels per texel, and the Thor panel has a further exact 2x scale.
constexpr int HudPixelWidth = HudWidth * 2;
constexpr int HudPixelHeight = HudHeight * 2;
// Game-side anchor helpers retain the original 320x240 coordinate system.
constexpr float HudAspect = 4.0f / 3.0f;
std::unique_ptr<BottomDisplay> bottom;
int framebuffer = -1;
bool initialized = false;
bool drawingHud = false;
bool hudUsed = false;
bool lastFrameHadHud = false;
bool hudPaused = false;
float savedAspect = HudAspect;
std::array<uint8_t, HudPixelWidth * HudPixelHeight * 4> pixels;
std::chrono::steady_clock::time_point nextPresentation;
// Texture rectangles use the entire framebuffer directly. The radar models
// use a bottom-aligned 320x240 viewport so their marks can reach the lower edge.
Vp perspectiveViewport = { { { 640, 480, G_MAXZ / 2, 0 }, { 640, (HudHeight - 120) * 4, G_MAXZ / 2, 0 } } };
Vp radarViewport = { { { 640, 480, G_MAXZ / 2, 0 }, { 640, (HudHeight - 120 - DUAL_RADAR_VIEWPORT_OFFSET) * 4, G_MAXZ / 2, 0 } } };
Vp orthoViewport = { { { 640, HudHeight * 2, G_MAXZ / 2, 0 }, { 640, HudHeight * 2, G_MAXZ / 2, 0 } } };
}

extern "C" void DualScreen_NewFrame() {
    hudUsed = false;
    hudPaused = false;
    if (bottom) bottom->Poll();
}

extern "C" void DualScreen_SetPaused(int paused) {
    hudPaused = paused;
}

extern "C" int DualScreen_IsDrawingHud() {
    return drawingHud;
}

extern "C" float DualScreen_UIScale() {
    return drawingHud ? 1.5f : 1.0f;
}

extern "C" void DualScreen_SetViewport(Gfx** displayList, int orthographic) {
    if (drawingHud) {
        Vp* viewport = orthographic ? &orthoViewport : &perspectiveViewport;
        gSPViewport((*displayList)++, viewport);
    }
}

extern "C" void DualScreen_SetRadarViewport(Gfx** displayList) {
    if (drawingHud) {
        gSPViewport((*displayList)++, &radarViewport);
    }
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
    Gfx* select = (*displayList)++;
    gsSPSetFB(select, framebuffer);
    // Our pinned interpreter uses bit 0 of this command to clear color.
    if (!hudUsed) select->words.w0 |= 1;
    DualScreen_SetViewport(displayList, false);
    gDPPipeSync((*displayList)++);
    gDPSetScissor((*displayList)++, G_SC_NON_INTERLACE, 0, 0, HudWidth, HudHeight);
    hudUsed = true;
    return true;
}

extern "C" void DualScreen_End(Gfx** displayList) {
    if (!drawingHud) return;
    gsSPResetFB((*displayList)++);
    Game_InitViewport(displayList, 1, 0);
    gDPSetScissor((*displayList)++, G_SC_NON_INTERLACE, 0, 0, 320, 240);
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
        framebuffer = interpreter->CreateFixedFrameBuffer(HudWidth, HudHeight, HudPixelWidth, HudPixelHeight);
        fprintf(stderr, "Starship: HUD framebuffer created (%d, %dx%d)\n", framebuffer, HudPixelWidth, HudPixelHeight);
        const char* fullscreen = std::getenv("STARSHIP_DUAL_FULLSCREEN");
        auto window = Ship::Context::GetInstance()->GetWindow();
        if ((!fullscreen || std::strcmp(fullscreen, "0") != 0) && !window->IsFullscreen()) {
            window->SetFullscreen(true);
        }
        return;
    }
    if (!bottom->CanPresent()) return;
    // Keep the last presented gameplay frame stable during pause. The
    // original HUD functions still run, with their commands offscreen.
    if (hudUsed && hudPaused && lastFrameHadHud) return;
    auto now = std::chrono::steady_clock::now();
    if (hudUsed && now >= nextPresentation) {
        // The interpreter has finished and flushed the original HUD display list.
        // Offscreen OpenGL targets are inverted by Fast3D, so the first readback row is the top.
        auto readStart = std::chrono::steady_clock::now();
        if (!api->ReadFramebufferRGBA8(framebuffer, HudPixelWidth, HudPixelHeight, pixels.data())) {
            fprintf(stderr, "Starship: HUD readback failed, using the primary HUD\n");
            bottom.reset();
            return;
        }
        static bool reported = false;
        static const bool diagnostics = std::getenv("STARSHIP_DUAL_DIAGNOSTICS") != nullptr;
        static unsigned samples = 0, changed = 0;
        static uint64_t previousHash = 0;
        static double readTimeMs = 0;
        if (!reported || diagnostics) {
            readTimeMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - readStart).count();
            uint64_t hash = 14695981039346656037ull;
            for (uint8_t component : pixels) hash = (hash ^ component) * 1099511628211ull;
            changed += hash != previousHash;
            previousHash = hash;
            samples++;
            if (!reported || samples >= 60) {
                size_t colored = 0;
                for (size_t i = 0; i < pixels.size(); i += 4) {
                    if (pixels[i] || pixels[i + 1] || pixels[i + 2]) colored++;
                }
                fprintf(stderr, "Starship: HUD readbacks=%u changed=%u non-black=%zu mean=%.2fms\n",
                        samples, changed, colored, readTimeMs / samples);
                reported = true;
                samples = changed = 0;
                readTimeMs = 0;
            }
        }
        bottom->Present(pixels.data(), HudPixelWidth, HudPixelHeight);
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
