#include <libultraship.h>
#include <Fast3D/interpreter.h>
#include <Fast3D/backends/gfx_rendering_api.h>
#include <window/Window.h>
#include <window/gui/Gui.h>
#include "port/Engine.h"
#include "DualScreen.h"
#include "BottomDisplay.h"

#include <algorithm>
#include <cmath>
#include <vector>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <cstdio>

extern "C" void Game_InitViewport(Gfx** displayList, uint8_t cameraCount, uint8_t cameraIndex);

namespace {
struct HudSize {
    int width;
    int height;
    bool operator==(const HudSize&) const = default;
};
constexpr HudSize baseSize{DUAL_HUD_WIDTH, DUAL_HUD_HEIGHT};
HudSize hudSize = baseSize;
HudSize requestedSize = baseSize;
std::chrono::steady_clock::time_point resizeSince;
// Render at twice the logical resolution. The 1.5x HUD assets get three
// render pixels per texel, and the Thor panel has a further exact 2x scale.
int hudPixelWidth = DUAL_HUD_WIDTH * 2;
int hudPixelHeight = DUAL_HUD_HEIGHT * 2;
// Game-side anchor helpers retain the original 320x240 coordinate system.
constexpr float HudAspect = 4.0f / 3.0f;
std::unique_ptr<BottomDisplay> bottom;
int framebuffer = -1;
bool initialized = false;
bool enabledForFrame = false;
bool armadaPresentation = false;
bool wasAvailable = false;
bool layoutChanged = false;
bool deviceStatusEnabled = true;
bool drawingHud = false;
bool hudUsed = false;
bool lastFrameHadHud = false;
bool idleRequested = false;
DualScreenIdleMode idleUsed = DUAL_IDLE_NONE;
DualScreenIdleMode idlePresented = DUAL_IDLE_NONE;
bool hudPaused = false;
float savedAspect = HudAspect;
std::vector<uint8_t> pixels(size_t(hudPixelWidth) * hudPixelHeight * 4);
std::vector<uint8_t> readbackPixels(pixels.size());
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
// Texture rectangles cover the whole canvas. Models retain their original
// projection; their viewports translate with the surrounding 2D instruments.
Vp perspectiveViewport = { { { 640, 480, G_MAXZ / 2, 0 }, { 640, 0, G_MAXZ / 2, 0 } } };
Vp radarViewport = perspectiveViewport;
Vp orthoViewport = perspectiveViewport;
Vp mapViewport = perspectiveViewport;
Vp mapRouteViewport = perspectiveViewport;
Vp prologueViewport = perspectiveViewport;

void UpdateViewports() {
    const int perspectiveY = (hudSize.height - 120) * 4;
    perspectiveViewport.vp.vtrans[1] = perspectiveY;
    radarViewport.vp.vtrans[0] = (160 + DualScreen_CenterOffsetX()) * 4;
    radarViewport.vp.vtrans[1] = perspectiveY - (DUAL_RADAR_VIEWPORT_OFFSET + DualScreen_RadarOffsetY()) * 4;
    orthoViewport.vp.vscale[0] = orthoViewport.vp.vtrans[0] = (320 + DualScreen_ExtraWidth()) * 2;
    orthoViewport.vp.vscale[1] = orthoViewport.vp.vtrans[1] = hudSize.height * 2;
    mapViewport.vp.vtrans[0] = mapRouteViewport.vp.vtrans[0] = prologueViewport.vp.vtrans[0] =
        (160 + DualScreen_MapOffsetX()) * 4;
    mapViewport.vp.vtrans[1] = perspectiveY;
    mapRouteViewport.vp.vtrans[1] = perspectiveY - DualScreen_MapRouteOffsetY() * 4;
    prologueViewport.vp.vtrans[1] = perspectiveY + (5 - DualScreen_ExtraHeight() / 2) * 4;
}

HudSize DesiredLayout(bool dynamic) {
    if (!dynamic) return baseSize;
    const auto [width, height] = bottom->Size();
    if (width <= 0 || height <= 0) return hudSize;

    // Expand one axis instead of stretching assets. Even logical dimensions
    // keep the Fast3D coordinate conversion at exactly two pixels per unit.
    // Cap extreme ratios to respect the display-list coordinate range and
    // bound readback cost; the presenter aspect-fits any remaining space.
    constexpr int maxDimension = 960;
    const double aspect = double(width) / height;
    if (aspect >= double(baseSize.width) / baseSize.height) {
        const int expanded = int(std::lround(std::min(baseSize.height * aspect, double(maxDimension)) / 2)) * 2;
        return { std::max(baseSize.width, expanded), baseSize.height };
    }
    const int expanded = int(std::lround(std::min(baseSize.width / aspect, double(maxDimension)) / 2)) * 2;
    return { baseSize.width, std::max(baseSize.height, expanded) };
}

void UpdateLayout() {
    // While the pause menu is open, the original radar is not drawn. Keep
    // the last complete frame and apply the new layout after unpausing.
    if (hudPaused && lastFrameHadHud) return;
    const bool dynamic = CVarGetInteger(CVAR_DUAL_SCREEN_DYNAMIC_LAYOUT, 0) != 0;
    const HudSize desired = DesiredLayout(dynamic);
    const auto now = std::chrono::steady_clock::now();
    if (requestedSize != desired) {
        requestedSize = desired;
        resizeSince = now;
    }
    if (hudSize == desired || (dynamic && now < resizeSince + std::chrono::milliseconds(150))) return;

    const int pixelWidth = desired.width * 2;
    const int pixelHeight = desired.height * 2;
    if (framebuffer >= 0) {
        auto* interpreter = GameEngine_GetInterpreter();
        interpreter->GetCurrentRenderingAPI()->CancelFramebufferReadbackRGBA8();
        pendingCapture = {};
        if (!interpreter->ResizeFixedFrameBuffer(framebuffer, desired.width, desired.height, pixelWidth, pixelHeight)) {
            fprintf(stderr, "Starship: could not resize secondary framebuffer, using the primary HUD\n");
            bottom.reset();
            return;
        }
    }
    hudSize = desired;
    hudPixelWidth = pixelWidth;
    hudPixelHeight = pixelHeight;
    pixels.resize(size_t(pixelWidth) * pixelHeight * 4);
    readbackPixels.resize(pixels.size());
    UpdateViewports();
    lastFrameHadHud = false;
    idlePresented = DUAL_IDLE_NONE;
    nextPresentation = {};
    layoutChanged = true;
    fprintf(stderr, "Starship: HUD layout %dx%d (%dx%d framebuffer)\n",
            hudSize.width, hudSize.height, hudPixelWidth, hudPixelHeight);
}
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
    layoutChanged = false;
    const bool showStatus = CVarGetInteger(CVAR_DUAL_SCREEN_DEVICE_STATUS, 1) != 0;
    if (deviceStatusEnabled != showStatus) {
        deviceStatusEnabled = showStatus;
        deviceStatusRevision++;
        nextDevicePoll = {};
    }
    hudUsed = false;
    idleRequested = false;
    idleUsed = DUAL_IDLE_NONE;
    if (enabledForFrame && bottom) {
        bottom->Poll();
        if (bottom->ClosedByUser()) {
            CVarSetInteger(CVAR_DUAL_SCREEN_ENABLED, 0);
            Ship::Context::GetInstance()->GetWindow()->GetGui()->SaveConsoleVariablesNextFrame();
            enabledForFrame = false;
        } else if (bottom->Ready()) {
            UpdateLayout();
        }
    }
    hudPaused = false;
    const bool available = DualScreen_IsAvailable();
    layoutChanged |= wasAvailable != available;
    if (wasAvailable && !available) {
        lastFrameHadHud = false;
        idlePresented = DUAL_IDLE_NONE;
        nextPresentation = {};
    }
    wasAvailable = available;
}

bool DualScreen_LayoutChanged() {
    return layoutChanged;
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

extern "C" int DualScreen_HudWidth() { return hudSize.width; }
extern "C" int DualScreen_HudHeight() { return hudSize.height; }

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
    gDPSetScissor((*displayList)++, G_SC_NON_INTERLACE, 0, 0, hudSize.width, hudSize.height);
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

double perfHudCaptureMs = 0.0;
double perfHudReadMs = 0.0;
double perfHudSubmitMs = 0.0;

void DualScreen_Present() {
    perfHudCaptureMs = 0.0;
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
            bottom = BottomDisplay::CreateDesktop(baseSize.width * 2, baseSize.height * 2);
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
        UpdateViewports();
        framebuffer = interpreter->CreateFixedFrameBuffer(hudSize.width, hudSize.height, hudPixelWidth, hudPixelHeight);
        fprintf(stderr, "Starship: HUD framebuffer created (%d, %dx%d)\n", framebuffer, hudPixelWidth, hudPixelHeight);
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
                const int left = (DUAL_STATUS_LEFT + DualScreen_ExtraWidth()) * 2;
                const int top = (DUAL_STATUS_TOP + DualScreen_ExtraHeight()) * 2;
                for (int y = top; y < hudPixelHeight; y++) {
                    const size_t offset = (size_t(y) * hudPixelWidth + left) * 4;
                    std::memcpy(pixels.data() + offset, readbackPixels.data() + offset, (hudPixelWidth - left) * 4);
                }
            } else {
                pixels.swap(readbackPixels);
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
            bottom->Present(pixels.data(), hudPixelWidth, hudPixelHeight);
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
        const int left = refreshPausedStatus ? (DUAL_STATUS_LEFT + DualScreen_ExtraWidth()) * 2 : 0;
        const int top = refreshPausedStatus ? (DUAL_STATUS_TOP + DualScreen_ExtraHeight()) * 2 : 0;
        if (armadaPresentation && bottom->PresentTexture(reinterpret_cast<uintptr_t>(api->GetFramebufferTextureId(framebuffer)),
                                                        hudPixelWidth, hudPixelHeight, left, top)) {
            perfHudSubmitMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - readStart).count();
            nextPresentation = now + std::chrono::milliseconds(33);
            lastFrameHadHud = idleUsed == DUAL_IDLE_NONE;
            idlePresented = idleUsed;
            presentedDeviceStatusRevision = deviceStatusRevision;
            bottom->Poll();
            return;
        }
        if (!api->BeginFramebufferReadbackRGBA8(framebuffer, hudPixelWidth, hudPixelHeight)) {
            fprintf(stderr, "Starship: HUD readback could not start, using the primary HUD\n");
            api->CancelFramebufferReadbackRGBA8();
            bottom.reset();
            return;
        }
        perfHudCaptureMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - readStart).count();
        perfHudReadMs += perfHudCaptureMs;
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
