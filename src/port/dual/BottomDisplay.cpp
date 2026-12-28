#include "BottomDisplay.h"

#ifdef STARSHIP_BOTTOM_WAYLAND
#include <wayland-client.h>
#include "xdg-shell-client.h"
#include <sys/mman.h>
#include <unistd.h>
#include <poll.h>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <algorithm>
#include <array>
#include <vector>

#ifdef STARSHIP_DMABUF
#include "DmabufHud.h"
#endif

using Clock = std::chrono::steady_clock;

// Owns a private Wayland connection to Armada's existing secondary Gamescope.
class ArmadaBottomDisplay final : public BottomDisplay {
  public:
    ArmadaBottomDisplay();
    ~ArmadaBottomDisplay() override;
    void Poll() override;
    bool Ready() const override;
    bool CanPresent() const override;
    std::pair<int, int> Size() const override;
    void Present(const uint8_t* pixels, int width, int height) override;
    bool PresentTexture(uintptr_t texture, int w, int h, int left, int top) override;

  private:
    struct Connection;
    std::unique_ptr<Connection> connection;
};

struct ArmadaBottomDisplay::Connection {
    struct Buffer {
        wl_buffer* handle = nullptr;
        uint32_t* pixels = nullptr;
    };

#ifdef STARSHIP_DMABUF
    DmabufHud gpu;
#endif
    wl_display* display = nullptr;
    wl_registry* registry = nullptr;
    wl_compositor* compositor = nullptr;
    wl_shm* shm = nullptr;
    wl_output* output = nullptr;
    uint32_t outputId = 0;
    xdg_wm_base* shell = nullptr;
    wl_surface* surface = nullptr;
    xdg_surface* window = nullptr;
    xdg_toplevel* toplevel = nullptr;
    wl_shm_pool* pool = nullptr;
    wl_callback* callback = nullptr;
    uint32_t* mapping = nullptr;
    std::array<Buffer, 3> buffers{};
    int width = 0, height = 0;
    int pendingWidth = 0, pendingHeight = 0;
    bool configured = false, presented = false, failed = false;
    Clock::time_point deadline = Clock::now() + std::chrono::seconds(3);
    Clock::time_point lastRelease = Clock::now();
    uint64_t submitted = 0, completed = 0, released = 0;

    static void Global(void* data, wl_registry* registry, uint32_t id, const char* interface, uint32_t version) {
        auto& c = *static_cast<Connection*>(data);
#ifdef STARSHIP_DMABUF
        if (!strcmp(interface, zwp_linux_dmabuf_v1_interface.name)) {
            c.gpu.Bind(registry, id, version);
        }
#endif
        if (!strcmp(interface, wl_compositor_interface.name)) {
            c.compositor = static_cast<wl_compositor*>(wl_registry_bind(registry, id, &wl_compositor_interface, 1));
        } else if (!strcmp(interface, wl_shm_interface.name)) {
            c.shm = static_cast<wl_shm*>(wl_registry_bind(registry, id, &wl_shm_interface, 1));
        } else if (!strcmp(interface, wl_output_interface.name) && !c.output) {
            c.outputId = id;
            c.output = static_cast<wl_output*>(wl_registry_bind(registry, id, &wl_output_interface, 1));
            static const wl_output_listener listener = {
                [](void*, wl_output*, int32_t, int32_t, int32_t, int32_t, int32_t, const char*, const char*, int32_t) {},
                [](void* data, wl_output*, uint32_t flags, int32_t width, int32_t height, int32_t) {
                    auto& c = *static_cast<Connection*>(data);
                    if (flags & WL_OUTPUT_MODE_CURRENT) {
                        c.pendingWidth = width;
                        c.pendingHeight = height;
                        if (c.pool && (width != c.width || height != c.height)) c.failed = true;
                    }
                },
            };
            wl_output_add_listener(c.output, &listener, &c);
        } else if (!strcmp(interface, xdg_wm_base_interface.name)) {
            c.shell = static_cast<xdg_wm_base*>(wl_registry_bind(registry, id, &xdg_wm_base_interface, 1));
            static const xdg_wm_base_listener listener = { [](void*, xdg_wm_base* base, uint32_t serial) {
                xdg_wm_base_pong(base, serial);
            } };
            xdg_wm_base_add_listener(c.shell, &listener, nullptr);
        }
    }

    Connection() {
        const char* runtime = std::getenv("XDG_RUNTIME_DIR");
        if (!runtime || runtime[0] != '/' || std::getenv("WAYLAND_SOCKET")) {
            failed = true;
            return;
        }
        display = wl_display_connect("gamescope-secondary");
        if (!display) {
            failed = true;
            return;
        }
        registry = wl_display_get_registry(display);
        static const wl_registry_listener listener = { Global, [](void* data, wl_registry*, uint32_t id) {
            auto& c = *static_cast<Connection*>(data);
            if (id == c.outputId) c.failed = true;
        } };
        wl_registry_add_listener(registry, &listener, this);
    }

    ~Connection() {
#ifdef STARSHIP_DMABUF
        gpu.Close();
#endif
        if (!display) return;
        if (callback) wl_callback_destroy(callback);
        if (toplevel) xdg_toplevel_destroy(toplevel);
        if (window) xdg_surface_destroy(window);
        if (surface) wl_surface_destroy(surface);
        for (auto& buffer : buffers) {
            if (buffer.handle) wl_buffer_destroy(buffer.handle);
        }
        if (pool) wl_shm_pool_destroy(pool);
        if (mapping) munmap(mapping, size_t(width) * height * 4 * buffers.size());
        if (shell) xdg_wm_base_destroy(shell);
        if (output) wl_output_destroy(output);
        if (shm) wl_shm_destroy(shm);
        if (compositor) wl_compositor_destroy(compositor);
        if (registry) wl_registry_destroy(registry);
        wl_display_flush(display);
        wl_display_disconnect(display);
    }

    void OpenWindow() {
        surface = wl_compositor_create_surface(compositor);
        window = xdg_wm_base_get_xdg_surface(shell, surface);
        static const xdg_surface_listener surfaceListener = { [](void* data, xdg_surface* surface, uint32_t serial) {
            auto& c = *static_cast<Connection*>(data);
            xdg_surface_ack_configure(surface, serial);
            c.configured = true;
        } };
        xdg_surface_add_listener(window, &surfaceListener, this);
        toplevel = xdg_surface_get_toplevel(window);
        static const xdg_toplevel_listener topListener = {
            [](void* data, xdg_toplevel*, int32_t w, int32_t h, wl_array*) {
                auto& c = *static_cast<Connection*>(data);
                if (w > 0 && h > 0) {
                    c.pendingWidth = w;
                    c.pendingHeight = h;
                    if (c.pool && (w != c.width || h != c.height)) c.failed = true;
                }
            },
            [](void* data, xdg_toplevel*) { static_cast<Connection*>(data)->failed = true; },
        };
        xdg_toplevel_add_listener(toplevel, &topListener, this);
        xdg_toplevel_set_app_id(toplevel, "org.starship.dual");
        xdg_toplevel_set_title(toplevel, "Starship instruments");
        xdg_toplevel_set_fullscreen(toplevel, output);
        wl_surface_commit(surface);
    }

    bool Allocate() {
        width = pendingWidth;
        height = pendingHeight;
        if (width < 320 || height < 240 || width > 4096 || height > 4096) return false;
        const int frameSize = width * height * 4;
        const int size = frameSize * buffers.size();
        int fd = memfd_create("starship-hud", MFD_CLOEXEC);
        if (fd < 0) return false;
        if (ftruncate(fd, size) != 0) {
            close(fd);
            return false;
        }
        void* memory = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (memory == MAP_FAILED) {
            close(fd);
            return false;
        }
        mapping = static_cast<uint32_t*>(memory);
        pool = wl_shm_create_pool(shm, fd, size);
        close(fd);
        for (size_t i = 0; i < buffers.size(); i++) buffers[i].pixels = mapping + i * width * height;
        return pool != nullptr;
    }

    Buffer* Available() {
        if (!pool || callback || failed) return nullptr;
        for (auto& buffer : buffers) if (!buffer.handle) return &buffer;
        return nullptr;
    }

    void Present(const uint8_t* pixels, int srcWidth, int srcHeight) {
        auto* buffer = Available();
        if (!buffer) return;
        if (pixels && width == srcWidth * 2 && height == srcHeight * 2) {
            // Convert each source texel once for the Thor's exact 2x scaling.
            for (int y = 0; y < srcHeight; y++) {
                const auto* src = pixels + y * srcWidth * 4;
                auto* row = buffer->pixels + y * 2 * width;
                for (int x = 0; x < srcWidth; x++) {
                    const uint8_t* p = src + x * 4;
                    const uint32_t color = 0xff000000u | (uint32_t(p[0]) << 16) | (uint32_t(p[1]) << 8) | p[2];
                    row[x * 2] = row[x * 2 + 1] = color;
                }
                std::memcpy(row + width, row, width * sizeof(*row));
            }
        } else if (pixels) {
            const int w = std::min(width, height * srcWidth / srcHeight);
            const int h = std::min(height, width * srcHeight / srcWidth);
            const int left = (width - w) / 2, top = (height - h) / 2;
            std::vector<int> columns(w);
            for (int x = 0; x < w; x++) columns[x] = x * srcWidth / w * 4;
            std::fill_n(buffer->pixels, top * width, 0xff000000u);
            int previousY = -1;
            const uint32_t* previousRow = nullptr;
            for (int y = 0; y < h; y++) {
                const int sourceY = y * srcHeight / h;
                auto* row = buffer->pixels + (top + y) * width;
                auto* dst = row + left;
                std::fill_n(row, left, 0xff000000u);
                std::fill_n(dst + w, width - left - w, 0xff000000u);
                if (previousY == sourceY) {
                    std::memcpy(dst, previousRow, w * sizeof(*dst));
                } else {
                    const auto* src = pixels + sourceY * srcWidth * 4;
                    for (int x = 0; x < w; x++) {
                        const uint8_t* p = src + columns[x];
                        dst[x] = 0xff000000u | (uint32_t(p[0]) << 16) | (uint32_t(p[1]) << 8) | p[2];
                    }
                }
                previousY = sourceY;
                previousRow = dst;
            }
            std::fill_n(buffer->pixels + (top + h) * width, (height - top - h) * width, 0xff000000u);
        } else {
            std::fill_n(buffer->pixels, width * height, 0xff000000u);
        }
        // A new buffer identity is required for Gamescope's shm texture cache.
        // Reuse only the storage once the compositor releases it.
        buffer->handle = wl_shm_pool_create_buffer(pool, (buffer - buffers.data()) * width * height * 4,
                                                  width, height, width * 4, WL_SHM_FORMAT_XRGB8888);
        static const wl_buffer_listener bufferListener = { [](void* data, wl_buffer* handle) {
            wl_buffer_destroy(handle);
            auto& c = *static_cast<Connection*>(data);
            for (auto& slot : c.buffers) {
                if (slot.handle == handle) {
                    slot.handle = nullptr;
                    c.lastRelease = Clock::now();
                    c.released++;
                    break;
                }
            }
        } };
        wl_buffer_add_listener(buffer->handle, &bufferListener, this);
        Commit(buffer->handle);
    }

    void Commit(wl_buffer* handle) {
        callback = wl_surface_frame(surface);
        static const wl_callback_listener frameListener = { [](void* data, wl_callback* callback, uint32_t) {
            auto& c = *static_cast<Connection*>(data);
            wl_callback_destroy(callback);
            c.callback = nullptr;
            c.completed++;
            if (!c.presented) fprintf(stderr, "Starship: secondary screen ready (%dx%d)\n", c.width, c.height);
            c.presented = true;
        } };
        wl_callback_add_listener(callback, &frameListener, this);
        deadline = Clock::now() + std::chrono::seconds(3);
        wl_surface_attach(surface, handle, 0, 0);
        wl_surface_damage(surface, 0, 0, width, height);
        wl_surface_commit(surface);
        submitted++;
    }

    void Poll() {
        if (failed) return;
        // One reader owns the private connection. Never wait for input or a released buffer.
        if (wl_display_dispatch_pending(display) < 0) { failed = true; return; }
        pollfd pfd = { wl_display_get_fd(display), POLLIN, 0 };
        if (poll(&pfd, 1, 0) > 0) {
            if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) { failed = true; return; }
            if ((pfd.revents & POLLIN) && wl_display_dispatch(display) < 0) { failed = true; return; }
        }
        if (!surface && compositor && shm && shell && pendingWidth && pendingHeight) OpenWindow();
        if (configured && !pool && pendingWidth && pendingHeight) {
            if (!Allocate()) { failed = true; return; }
#ifdef STARSHIP_DMABUF
            gpu.Prepare(width, height);
#endif
            Present(nullptr, 0, 0);
        }
#ifdef STARSHIP_DMABUF
        // Treat prolonged import or release stalls like a lost frame callback.
        if (presented && !callback && !gpu.CanSubmit() && Clock::now() >= deadline) {
            failed = true;
        }
#endif
        if ((!presented || callback) && Clock::now() >= deadline) failed = true;
        if (presented && !callback && !Available() && Clock::now() - lastRelease > std::chrono::seconds(3)) {
            fprintf(stderr, "Starship: secondary buffers stalled (%llu submitted, %llu callbacks, %llu releases)\n",
                    (unsigned long long)submitted, (unsigned long long)completed, (unsigned long long)released);
            failed = true;
        }
        if (wl_display_flush(display) < 0 && errno != EAGAIN) failed = true;
    }
};

ArmadaBottomDisplay::ArmadaBottomDisplay() : connection(std::make_unique<Connection>()) {
    Poll();
}
ArmadaBottomDisplay::~ArmadaBottomDisplay() = default;
void ArmadaBottomDisplay::Poll() {
    if (connection) {
        connection->Poll();
        if (connection->failed) {
            fprintf(stderr, "Starship: secondary screen unavailable, using the primary HUD\n");
            connection.reset();
        }
    }
}
bool ArmadaBottomDisplay::Ready() const { return connection && connection->presented; }
bool ArmadaBottomDisplay::CanPresent() const {
    if (!Ready() || !connection->Available()) return false;
#ifdef STARSHIP_DMABUF
    return connection->gpu.CanSubmit();
#else
    return true;
#endif
}
std::pair<int, int> ArmadaBottomDisplay::Size() const {
    return connection ? std::pair{connection->width, connection->height} : std::pair{0, 0};
}
bool ArmadaBottomDisplay::PresentTexture(uintptr_t texture, int w, int h, int left, int top) {
#ifdef STARSHIP_DMABUF
    if (CanPresent()) {
        auto& c = *connection;
        if (auto* handle = c.gpu.Blit(texture, w, h, left, top, c.width, c.height)) {
            c.Commit(handle);
            return true;
        }
    }
#endif
    return false;
}

void ArmadaBottomDisplay::Present(const uint8_t* pixels, int width, int height) {
    if (connection) connection->Present(pixels, width, height);
}

std::unique_ptr<BottomDisplay> BottomDisplay::CreateArmada() {
    return std::make_unique<ArmadaBottomDisplay>();
}
#else
std::unique_ptr<BottomDisplay> BottomDisplay::CreateArmada() { return nullptr; }
#endif
