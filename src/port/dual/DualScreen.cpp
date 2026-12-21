#include <libultraship.h>
#include <Fast3D/interpreter.h>
#include <Fast3D/backends/gfx_rendering_api.h>
#include <window/Window.h>
#include <window/gui/Gui.h>
#include "port/Engine.h"
#include "DualScreen.h"
#include "BottomDisplay.h"

#include <array>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <chrono>
#include <ctime>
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
bool enabledForFrame = false;
bool armadaPresentation = false;
bool wasAvailable = false;
bool deviceStatusEnabled = true;
bool drawingHud = false;
bool hudUsed = false;
bool lastFrameHadHud = false;
bool idleRequested = false;
DualScreenIdleMode idleUsed = DUAL_IDLE_NONE;
DualScreenIdleMode idlePresented = DUAL_IDLE_NONE;
bool hudPaused = false;
float savedAspect = HudAspect;
std::array<uint8_t, HudPixelWidth * HudPixelHeight * 4> pixels;
std::array<uint8_t, HudPixelWidth * HudPixelHeight * 4> readbackPixels;
struct PendingHudCapture {
    bool active = false;
    bool paused = false;
    bool statusOnly = false;
    DualScreenIdleMode idle = DUAL_IDLE_NONE;
    uint64_t statusRevision = 0;
};
PendingHudCapture pendingCapture;
std::chrono::steady_clock::time_point nextPresentation;
std::chrono::steady_clock::time_point nextDevicePoll;
DualScreenDeviceStatus deviceStatus = { "--:--", -1, DUAL_BATTERY_NORMAL };
uint64_t deviceStatusRevision = 0;
uint64_t presentedDeviceStatusRevision = 0;
// Texture rectangles use the entire framebuffer directly. The radar models
// use a bottom-aligned 320x240 viewport so their marks can reach the lower edge.
Vp perspectiveViewport = { { { 640, 480, G_MAXZ / 2, 0 }, { 640, (HudHeight - 120) * 4, G_MAXZ / 2, 0 } } };
Vp radarViewport = { { { 640, 480, G_MAXZ / 2, 0 }, { 640, (HudHeight - 120 - DUAL_RADAR_VIEWPORT_OFFSET) * 4, G_MAXZ / 2, 0 } } };
Vp orthoViewport = { { { 640, HudHeight * 2, G_MAXZ / 2, 0 }, { 640, HudHeight * 2, G_MAXZ / 2, 0 } } };
// Keep the original map projection while translating its 3D icons by the
// same amount as their surrounding texture rectangles and labels.
Vp mapViewport = { { { 640, 480, G_MAXZ / 2, 0 },
                    { (160 + DUAL_MAP_X_OFFSET) * 4, (HudHeight - 120) * 4, G_MAXZ / 2, 0 } } };
Vp mapRouteViewport = { { { 640, 480, G_MAXZ / 2, 0 },
                         { (160 + DUAL_MAP_X_OFFSET) * 4, (HudHeight - 120 - DUAL_MAP_ROUTE_Y_OFFSET) * 4, G_MAXZ / 2, 0 } } };
// The original prologue Arwing sits below the screen center, behind the
// narration. Move its viewport upward while retaining its original projection.
Vp prologueViewport = { { { 640, 480, G_MAXZ / 2, 0 },
                         { (160 + DUAL_MAP_X_OFFSET) * 4, (HudHeight - 120 + 5) * 4, G_MAXZ / 2, 0 } } };
}

bool DualScreen_LaunchAllows() {
#ifdef __linux__
    static const bool allowed = [] {
        const char* setting = std::getenv("STARSHIP_DUAL");
        return !setting || std::strcmp(setting, "1") == 0;
    }();
    return allowed;
#else
    return false;
#endif
}

extern "C" void DualScreen_NewFrame() {
    // Apply configuration changes only before building a new display list.
    // The current list may still be replayed for interpolated frames.
    enabledForFrame = DualScreen_LaunchAllows() && CVarGetInteger(CVAR_DUAL_SCREEN_ENABLED, 0);
    const bool showStatus = CVarGetInteger(CVAR_DUAL_SCREEN_DEVICE_STATUS, 1) != 0;
    if (deviceStatusEnabled != showStatus) {
        deviceStatusEnabled = showStatus;
        deviceStatusRevision++;
        nextDevicePoll = {};
    }
    hudUsed = false;
    idleRequested = false;
    idleUsed = DUAL_IDLE_NONE;
    hudPaused = false;
    if (enabledForFrame && bottom) {
        bottom->Poll();
        if (bottom->ClosedByUser()) {
            CVarSetInteger(CVAR_DUAL_SCREEN_ENABLED, 0);
            Ship::Context::GetInstance()->GetWindow()->GetGui()->SaveConsoleVariablesNextFrame();
            enabledForFrame = false;
        }
    }
    const bool available = DualScreen_IsAvailable();
    if (wasAvailable && !available) {
        lastFrameHadHud = false;
        idlePresented = DUAL_IDLE_NONE;
        nextPresentation = {};
    }
    wasAvailable = available;
}

extern "C" void DualScreen_SetPaused(int paused) {
    hudPaused = paused;
}

extern "C" int DualScreen_IsAvailable() {
    return enabledForFrame && framebuffer >= 0 && bottom && bottom->Ready();
}

extern "C" int DualScreen_IsDrawingHud() {
    return drawingHud;
}

extern "C" int DualScreen_IsDeviceStatusEnabled() {
    return drawingHud && deviceStatusEnabled;
}

extern "C" float DualScreen_UIScale() {
    return drawingHud ? 1.5f : 1.0f;
}

extern "C" const DualScreenDeviceStatus* DualScreen_GetDeviceStatus() {
    const auto now = std::chrono::steady_clock::now();
    if (now < nextDevicePoll) return &deviceStatus;
    nextDevicePoll = now + std::chrono::seconds(2);

    DualScreenDeviceStatus updated = { "--:--", -1, DUAL_BATTERY_NORMAL };
    const std::time_t wallClock = std::time(nullptr);
#ifdef __linux__
    std::tm localTime{};
    if (localtime_r(&wallClock, &localTime)) {
        std::strftime(updated.clockText, sizeof(updated.clockText), "%H:%M", &localTime);
    }
#else
    if (const auto* localTime = std::localtime(&wallClock)) {
        std::strftime(updated.clockText, sizeof(updated.clockText), "%H:%M", localTime);
    }
#endif

    int percent = -1;
    const SDL_PowerState state = SDL_GetPowerInfo(nullptr, &percent);
    if (state != SDL_POWERSTATE_NO_BATTERY && percent >= 0 && percent <= 100) {
        updated.batteryPercent = percent;
        if (state == SDL_POWERSTATE_CHARGING) updated.batteryState = DUAL_BATTERY_CHARGING;
        if (state == SDL_POWERSTATE_CHARGED) updated.batteryState = DUAL_BATTERY_FULL;
    }
    if (std::strcmp(updated.clockText, deviceStatus.clockText) != 0 ||
        updated.batteryPercent != deviceStatus.batteryPercent || updated.batteryState != deviceStatus.batteryState) {
        deviceStatus = updated;
        deviceStatusRevision++;
    }
    return &deviceStatus;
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

extern "C" void DualScreen_SetMapViewport(Gfx** displayList, int route) {
    if (drawingHud) {
        gSPViewport((*displayList)++, route ? &mapRouteViewport : &mapViewport);
    }
}

extern "C" void DualScreen_SetPrologueViewport(Gfx** displayList) {
    if (drawingHud) {
        gSPViewport((*displayList)++, &prologueViewport);
    }
}

extern "C" int DualScreen_Begin(Gfx** displayList) {
    if (drawingHud || !DualScreen_IsAvailable()) return false;
    static bool reported = false;
    if (!reported) {
        fprintf(stderr, "Starship: HUD pass requested, framebuffer=%d ready=%d\n", framebuffer, bottom && bottom->Ready());
        reported = true;
    }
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

extern "C" int DualScreen_BeginIdle(Gfx** displayList, DualScreenIdleMode mode) {
    if (hudUsed || idleRequested) return false;
    idleRequested = true;
    if ((mode != DUAL_IDLE_TITLE && idlePresented == mode) || !DualScreen_IsAvailable() ||
        !DualScreen_Begin(displayList)) return false;
    idleUsed = mode;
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

double perfHudReadMs = 0.0;
double perfHudSubmitMs = 0.0;

void DualScreen_Present() {
    perfHudReadMs = 0.0;
    perfHudSubmitMs = 0.0;
#ifdef __linux__
    if (!enabledForFrame) {
        if (initialized) DualScreen_Shutdown();
        return;
    }
    auto* interpreter = GameEngine_GetInterpreter();
    auto* api = interpreter->GetCurrentRenderingAPI();
    if (!initialized) {
        initialized = true;
        if (std::strcmp(api->GetName(), "OpenGL") != 0) return;
        const char* runtime = std::getenv("XDG_RUNTIME_DIR");
        std::error_code error;
        armadaPresentation = runtime && std::filesystem::exists(std::filesystem::path(runtime) / "gamescope-secondary", error);
        if (const char* backend = std::getenv("STARSHIP_DUAL_BACKEND")) {
            if (std::strcmp(backend, "armada") == 0) armadaPresentation = true;
            else if (std::strcmp(backend, "desktop") == 0) armadaPresentation = false;
            else if (std::strcmp(backend, "auto") != 0) {
                fprintf(stderr, "Starship: invalid secondary display backend, using automatic selection\n");
            }
        }
        if (armadaPresentation) {
            bottom = BottomDisplay::CreateArmada();
        } else {
            bottom = BottomDisplay::CreateDesktop(HudPixelWidth, HudPixelHeight);
        }
        if (!bottom) {
            fprintf(stderr, "Starship: secondary display unavailable, using the primary HUD\n");
        }
    }
    if (!bottom) return;
    bottom->Poll();
    if (!bottom->Ready()) {
        if (pendingCapture.active) {
            api->CancelFramebufferReadbackRGBA8();
            pendingCapture.active = false;
        }
        return;
    }
    if (framebuffer < 0) {
        framebuffer = interpreter->CreateFixedFrameBuffer(HudWidth, HudHeight, HudPixelWidth, HudPixelHeight);
        fprintf(stderr, "Starship: HUD framebuffer created (%d, %dx%d)\n", framebuffer, HudPixelWidth, HudPixelHeight);
        const char* fullscreen = std::getenv("STARSHIP_DUAL_FULLSCREEN");
        auto window = Ship::Context::GetInstance()->GetWindow();
        if (armadaPresentation && (!fullscreen || std::strcmp(fullscreen, "0") != 0) && !window->IsFullscreen()) {
            window->SetFullscreen(true);
        }
        return;
    }
    auto now = std::chrono::steady_clock::now();
    if (pendingCapture.active) {
        // Never wait for the GPU. The last completed panel remains visible
        // until the next capture is ready.
        const auto result = api->PollFramebufferReadbackRGBA8(readbackPixels.data(), readbackPixels.size());
        perfHudReadMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - now).count();
        if (result == Fast::FramebufferReadbackResult::Pending && now < nextPresentation + std::chrono::seconds(3)) {
            return;
        }
        pendingCapture.active = false;
        if (result != Fast::FramebufferReadbackResult::Ready) {
            fprintf(stderr, "Starship: HUD readback failed, using the primary HUD\n");
            api->CancelFramebufferReadbackRGBA8();
            bottom.reset();
            return;
        }

        // A capture from a previous display mode or before a pause is stale.
        // Drop it when the presenter or the display-list state has changed.
        const bool matchingPause = pendingCapture.paused == hudPaused || (!lastFrameHadHud && hudPaused);
        if (hudUsed && idleUsed == pendingCapture.idle && matchingPause &&
            pendingCapture.statusRevision == deviceStatusRevision && bottom->CanPresent()) {
            if (pendingCapture.statusOnly) {
                constexpr int left = DUAL_STATUS_LEFT * 2;
                constexpr int top = DUAL_STATUS_TOP * 2;
                for (int y = top; y < HudPixelHeight; y++) {
                    const size_t offset = (size_t(y) * HudPixelWidth + left) * 4;
                    std::memcpy(pixels.data() + offset, readbackPixels.data() + offset, (HudPixelWidth - left) * 4);
                }
            } else {
                std::memcpy(pixels.data(), readbackPixels.data(), pixels.size());
            }
            static bool reported = false;
            static const bool diagnostics = std::getenv("STARSHIP_DUAL_DIAGNOSTICS") != nullptr;
            static unsigned samples = 0, changed = 0;
            static uint64_t previousHash = 0;
            static double readTimeMs = 0;
            if (!reported || diagnostics) {
                readTimeMs += perfHudReadMs;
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
                    fprintf(stderr, "Starship: HUD readbacks=%u changed=%u non-black=%zu mean poll=%.2fms\n",
                            samples, changed, colored, readTimeMs / samples);
                    reported = true;
                    samples = changed = 0;
                    readTimeMs = 0;
                }
            }
            const auto submitStart = std::chrono::steady_clock::now();
            bottom->Present(pixels.data(), HudPixelWidth, HudPixelHeight);
            perfHudSubmitMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - submitStart).count();
            lastFrameHadHud = pendingCapture.idle == DUAL_IDLE_NONE;
            idlePresented = pendingCapture.idle;
            presentedDeviceStatusRevision = pendingCapture.statusRevision;
            bottom->Poll();
        }
    }
    if (!bottom->CanPresent()) return;
    if (idleUsed != DUAL_IDLE_NONE && idleUsed != DUAL_IDLE_TITLE && idleUsed == idlePresented) return;
    // Preserve the active instruments during pause and refresh only device status.
    const bool refreshPausedStatus = hudUsed && hudPaused && lastFrameHadHud;
    if (refreshPausedStatus && presentedDeviceStatusRevision == deviceStatusRevision) return;
    if (hudUsed && now >= nextPresentation) {
        // Offscreen OpenGL targets are inverted by Fast3D, so the first readback row is the top.
        const auto readStart = std::chrono::steady_clock::now();
        if (!api->BeginFramebufferReadbackRGBA8(framebuffer, HudPixelWidth, HudPixelHeight)) {
            fprintf(stderr, "Starship: HUD readback could not start, using the primary HUD\n");
            api->CancelFramebufferReadbackRGBA8();
            bottom.reset();
            return;
        }
        perfHudReadMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - readStart).count();
        pendingCapture = { true, hudPaused, refreshPausedStatus, idleUsed, deviceStatusRevision };
        nextPresentation = now + std::chrono::milliseconds(33);
    } else if (!hudUsed && lastFrameHadHud) {
        bottom->Present(nullptr, 0, 0);
        lastFrameHadHud = false;
    }
    bottom->Poll();
#endif
}

void DualScreen_Shutdown() {
    if (initialized && framebuffer >= 0) {
        GameEngine_GetInterpreter()->GetCurrentRenderingAPI()->CancelFramebufferReadbackRGBA8();
    }
    bottom.reset();
    initialized = false;
    wasAvailable = false;
    pendingCapture = {};
    lastFrameHadHud = false;
    idlePresented = DUAL_IDLE_NONE;
    nextPresentation = {};
}
