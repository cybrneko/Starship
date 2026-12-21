#include "BottomDisplay.h"

#ifdef __linux__
#include <SDL2/SDL.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>

namespace {
// SDL renderers may use their own OpenGL context. Restore the game's
// context after creating, updating, or destroying the secondary renderer.
class RestoreGameContext {
  public:
    explicit RestoreGameContext(bool& failed) : failed(failed) {}
    ~RestoreGameContext() {
        if (context && (SDL_GL_GetCurrentWindow() != window || SDL_GL_GetCurrentContext() != context) &&
            SDL_GL_MakeCurrent(window, context) != 0) {
            fprintf(stderr, "Starship: could not restore the primary graphics context: %s\n", SDL_GetError());
            failed = true;
        }
    }

  private:
    bool& failed;
    SDL_Window* window = SDL_GL_GetCurrentWindow();
    SDL_GLContext context = SDL_GL_GetCurrentContext();
};

class DesktopDisplay final : public BottomDisplay {
  public:
    DesktopDisplay(int width, int height) : textureWidth(width), textureHeight(height) {
        RestoreGameContext restore(failed);
        SDL_Window* primary = SDL_GL_GetCurrentWindow();
        const int displays = SDL_GetNumVideoDisplays();
        const int primaryDisplay = primary ? SDL_GetWindowDisplayIndex(primary) : 0;
        if (displays <= 0 || (displays == 1 && primary && (SDL_GetWindowFlags(primary) & SDL_WINDOW_FULLSCREEN))) {
            fprintf(stderr, "Starship: a second monitor or a windowed primary display is needed for desktop HUD mode\n");
            failed = true;
            return;
        }

        int display = primaryDisplay == 0 && displays > 1 ? 1 : 0;
        if (const char* selection = std::getenv("STARSHIP_DUAL_MONITOR")) {
            char* end = nullptr;
            const long index = std::strtol(selection, &end, 10);
            if (end != selection && *end == '\0' && index >= 0 && index < displays) {
                display = static_cast<int>(index);
            } else {
                fprintf(stderr, "Starship: invalid secondary monitor index, using automatic selection\n");
            }
        }

        int windowWidth = width * 2, windowHeight = height * 2;
        SDL_Rect bounds{};
        if (SDL_GetDisplayUsableBounds(display, &bounds) == 0) {
            const double scale = std::min({ 1.0, bounds.w * 0.9 / windowWidth, bounds.h * 0.9 / windowHeight });
            windowWidth = std::max(1, static_cast<int>(windowWidth * scale));
            windowHeight = std::max(1, static_cast<int>(windowHeight * scale));
        }
        window = SDL_CreateWindow("Starship instruments", SDL_WINDOWPOS_CENTERED_DISPLAY(display),
                                  SDL_WINDOWPOS_CENTERED_DISPLAY(display), windowWidth, windowHeight,
                                  SDL_WINDOW_HIDDEN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
        if (!window) {
            Fail("create secondary window");
            return;
        }
        windowId = SDL_GetWindowID(window);
        SDL_SetWindowData(window, "libultraship.presentation_only", this);
        SDL_AddEventWatch(WatchEvents, this);
        renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED);
        if (!renderer) renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
        if (!renderer) {
            Fail("create secondary renderer");
            return;
        }
#if SDL_VERSION_ATLEAST(2, 0, 18)
        SDL_RenderSetVSync(renderer, 0);
#endif
        if (!ConfigureTexture(width, height)) return;
        SDL_ShowWindow(window);
        if (primary) SDL_RaiseWindow(primary);
        fprintf(stderr, "Starship: desktop HUD window ready (monitor %d, %dx%d)\n", display, windowWidth, windowHeight);
    }

    ~DesktopDisplay() override {
        RestoreGameContext restore(failed);
        if (window) SDL_DelEventWatch(WatchEvents, this);
        if (texture) SDL_DestroyTexture(texture);
        if (renderer) SDL_DestroyRenderer(renderer);
        if (window) SDL_DestroyWindow(window);
    }

    void Poll() override {
        if (!Ready()) return;
        const bool changeFullscreen = fullscreenRequested.exchange(false);
        const bool redraw = redrawRequested.exchange(false);
        if (!changeFullscreen && !redraw) return;
        RestoreGameContext restore(failed);
        if (changeFullscreen) {
            const bool fullscreen = SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN;
            if (SDL_SetWindowFullscreen(window, fullscreen ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP) != 0) {
                fprintf(stderr, "Starship: could not change secondary window fullscreen mode: %s\n", SDL_GetError());
            }
        }
        Draw();
    }

    bool Ready() const override {
        return IsCreated() && !closed.load() &&
               !(SDL_GetWindowFlags(window) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN));
    }

    bool IsCreated() const { return texture && !failed; }
    bool CanPresent() const override { return Ready(); }
    std::pair<int, int> Size() const override {
        int width = 0, height = 0;
        if (window) SDL_GetWindowSize(window, &width, &height);
        return { width, height };
    }
    bool ClosedByUser() const override { return closed.load(); }

    void Present(const uint8_t* pixels, int width, int height) override {
        if (!Ready()) return;
        RestoreGameContext restore(failed);
        if (pixels && (width != textureWidth || height != textureHeight) && !ConfigureTexture(width, height)) return;
        if (pixels && SDL_UpdateTexture(texture, nullptr, pixels, width * 4) != 0) {
            Fail("upload secondary framebuffer");
            return;
        }
        hasImage = pixels != nullptr;
        redrawRequested = false;
        Draw();
    }

  private:
    static int SDLCALL WatchEvents(void* data, SDL_Event* event) {
        auto& self = *static_cast<DesktopDisplay*>(data);
        if (event->type == SDL_WINDOWEVENT && event->window.windowID == self.windowId) {
            switch (event->window.event) {
                case SDL_WINDOWEVENT_CLOSE:
                    self.closed = true;
                    break;
                case SDL_WINDOWEVENT_EXPOSED:
                case SDL_WINDOWEVENT_SIZE_CHANGED:
                case SDL_WINDOWEVENT_RESTORED:
                    self.redrawRequested = true;
                    break;
            }
        } else if (event->type == SDL_KEYDOWN && event->key.windowID == self.windowId && !event->key.repeat &&
                   event->key.keysym.sym == SDLK_F11) {
            self.fullscreenRequested = true;
        }
        return 1;
    }

    void Fail(const char* operation) {
        fprintf(stderr, "Starship: could not %s: %s. Using the primary HUD.\n", operation, SDL_GetError());
        failed = true;
    }

    bool ConfigureTexture(int width, int height) {
        SDL_Texture* replacement = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING,
                                                     width, height);
        if (!replacement || SDL_RenderSetLogicalSize(renderer, width, height) != 0) {
            if (replacement) SDL_DestroyTexture(replacement);
            Fail("configure secondary renderer");
            return false;
        }
#if SDL_VERSION_ATLEAST(2, 0, 12)
        SDL_SetTextureScaleMode(replacement, SDL_ScaleModeNearest);
#endif
        if (texture) SDL_DestroyTexture(texture);
        texture = replacement;
        textureWidth = width;
        textureHeight = height;
        hasImage = false;
        return true;
    }

    void Draw() {
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        if (SDL_RenderClear(renderer) != 0 || (hasImage && SDL_RenderCopy(renderer, texture, nullptr, nullptr) != 0)) {
            Fail("draw secondary framebuffer");
            return;
        }
        SDL_RenderPresent(renderer);
    }

    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    SDL_Texture* texture = nullptr;
    uint32_t windowId = 0;
    int textureWidth, textureHeight;
    bool failed = false, hasImage = false;
    std::atomic<bool> closed{false}, redrawRequested{false}, fullscreenRequested{false};
};
} // namespace

std::unique_ptr<BottomDisplay> BottomDisplay::CreateDesktop(int width, int height) {
    auto display = std::make_unique<DesktopDisplay>(width, height);
    if (!display->IsCreated()) return nullptr;
    return display;
}
#else
std::unique_ptr<BottomDisplay> BottomDisplay::CreateDesktop(int, int) { return nullptr; }
#endif
