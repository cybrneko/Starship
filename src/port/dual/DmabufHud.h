#pragma once

#include "linux-dmabuf-client.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#define GL_GLEXT_PROTOTYPES
#include <GL/glcorearb.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>
#include <utility>
#include <vector>

// Called only on the game's GL thread, including private Wayland dispatch.
class DmabufHud {
    struct Slot {
        GLuint texture = 0;
        GLuint fbo = 0;
        zwp_linux_buffer_params_v1* params = nullptr;
        wl_buffer* buffer = nullptr;
        bool busy = false;
    };

    zwp_linux_dmabuf_v1* dmabuf = nullptr;
    std::array<Slot, 3> slots{};
    std::vector<std::pair<uint32_t, uint64_t>> formats;
    GLuint source = 0;
    GLuint history = 0;
    bool disabled = false;
    bool active = false;

    bool Allocate(Slot& slot, int width, int height) {
        const auto query = reinterpret_cast<PFNEGLEXPORTDMABUFIMAGEQUERYMESAPROC>(
            eglGetProcAddress("eglExportDMABUFImageQueryMESA"));
        const auto exportImage = reinterpret_cast<PFNEGLEXPORTDMABUFIMAGEMESAPROC>(
            eglGetProcAddress("eglExportDMABUFImageMESA"));
        EGLDisplay display = eglGetCurrentDisplay();
        EGLContext context = eglGetCurrentContext();
        if (!display || !context || !query || !exportImage) return false;
        // Use the core EGL 1.5 image entry points below.
        const char* version = eglQueryString(display, EGL_VERSION);
        int major, minor;
        if (!version || sscanf(version, "%d.%d", &major, &minor) != 2 || major < 1 || (major == 1 && minor < 5)) {
            return false;
        }
        const char* extensions = eglQueryString(display, EGL_EXTENSIONS);
        if (!extensions || !strstr(extensions, "EGL_MESA_image_dma_buf_export") ||
            !strstr(extensions, "EGL_KHR_gl_texture_2D_image")) return false;

        GLint binding;
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &binding);
        glGenTextures(1, &slot.texture);
        glBindTexture(GL_TEXTURE_2D, slot.texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        // Ask Mesa for an opaque target. The actual fourcc, stride and
        // modifier come from the export query, including any row padding.
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, width, height, 0, GL_RGB, GL_UNSIGNED_BYTE, nullptr);
        glBindTexture(GL_TEXTURE_2D, binding);
        glGenFramebuffers(1, &slot.fbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, slot.fbo);
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, slot.texture, 0);
        if (glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) return false;

        const EGLAttrib attributes[] = { EGL_IMAGE_PRESERVED, EGL_TRUE, EGL_NONE };
        EGLImage image = eglCreateImage(display, context, EGL_GL_TEXTURE_2D,
                                        reinterpret_cast<EGLClientBuffer>(uintptr_t(slot.texture)), attributes);
        if (!image) return false;
        int format, planes, stride, offset, fd = -1;
        EGLuint64KHR modifier;
        bool ok = query(display, image, &format, &planes, &modifier) && planes == 1 &&
                  std::find(formats.begin(), formats.end(), std::make_pair(uint32_t(format), uint64_t(modifier))) != formats.end() &&
                  exportImage(display, image, &fd, &stride, &offset);
        eglDestroyImage(display, image);
        if (!ok || fd < 0 || stride < width * 4 || offset < 0) {
            if (fd >= 0) close(fd);
            return false;
        }
        slot.params = zwp_linux_dmabuf_v1_create_params(dmabuf);
        zwp_linux_buffer_params_v1_add(slot.params, fd, 0, offset, stride, modifier >> 32, uint32_t(modifier));
        close(fd);
        // Async import lets Gamescope reject a layout without killing the connection.
        static const zwp_linux_buffer_params_v1_listener listener = {
            [](void* data, zwp_linux_buffer_params_v1* params, wl_buffer* buffer) {
                auto& slot = *static_cast<Slot*>(data);
                zwp_linux_buffer_params_v1_destroy(params);
                slot.params = nullptr;
                slot.buffer = buffer;
                static const wl_buffer_listener release = { [](void* data, wl_buffer*) {
                    static_cast<Slot*>(data)->busy = false;
                } };
                wl_buffer_add_listener(buffer, &release, data);
            },
            [](void* data, zwp_linux_buffer_params_v1* params) {
                zwp_linux_buffer_params_v1_destroy(params);
                static_cast<Slot*>(data)->params = nullptr;
            }
        };
        zwp_linux_buffer_params_v1_add_listener(slot.params, &listener, &slot);
        zwp_linux_buffer_params_v1_create(slot.params, width, height, format, 0);
        return true;
    }

    void Disable() {
        disabled = true;
        fprintf(stderr, "Starship: DMA-BUF unavailable, using shared memory\n");
    }

  public:
    void Bind(wl_registry* registry, uint32_t id, uint32_t version) {
        const char* mode = getenv("STARSHIP_HUD_TRANSFER");
        if (version < 3 || dmabuf || (mode && !strcmp(mode, "shm"))) return;
        dmabuf = static_cast<zwp_linux_dmabuf_v1*>(wl_registry_bind(registry, id, &zwp_linux_dmabuf_v1_interface, 3));
        static const zwp_linux_dmabuf_v1_listener listener = {
            [](void*, zwp_linux_dmabuf_v1*, uint32_t) {},
            [](void* data, zwp_linux_dmabuf_v1*, uint32_t format, uint32_t hi, uint32_t lo) {
                static_cast<DmabufHud*>(data)->formats.emplace_back(format, (uint64_t(hi) << 32) | lo);
            }
        };
        zwp_linux_dmabuf_v1_add_listener(dmabuf, &listener, this);
    }

    void Close() {
        for (auto& slot : slots) {
            if (slot.params) zwp_linux_buffer_params_v1_destroy(slot.params);
            if (slot.buffer) wl_buffer_destroy(slot.buffer);
            if (slot.fbo) glDeleteFramebuffers(1, &slot.fbo);
            if (slot.texture) glDeleteTextures(1, &slot.texture);
        }
        if (source) glDeleteFramebuffers(1, &source);
        if (dmabuf) zwp_linux_dmabuf_v1_destroy(dmabuf);
    }

    // The most recently submitted frame is the source for paused status
    // updates. Keep it out of the write set even after an early release.
  private:
    auto Writable() {
        return std::find_if(slots.begin(), slots.end(), [this](const Slot& slot) {
            return slot.buffer && !slot.busy && slot.fbo != history;
        });
    }

  public:
    void Prepare(int width, int height) {
        if (!dmabuf || disabled || source) return;
        GLint draw;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
        for (auto& slot : slots) {
            if (!Allocate(slot, width, height)) {
                Disable();
                break;
            }
        }
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw);
        if (!disabled) glGenFramebuffers(1, &source);
    }

    bool CanSubmit() {
        if (!source || disabled) return true;
        for (const auto& slot : slots) {
            if (slot.params) return false;
            if (!slot.buffer) {
                Disable();
                return true;
            }
        }
        return Writable() != slots.end();
    }

    wl_buffer* Blit(GLuint texture, int w, int h, int left, int top, int width, int height) {
        if (!source || disabled || !texture) return nullptr;
        GLint read, draw;
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
        auto it = Writable();
        if (it == slots.end()) return nullptr;
        const int dw = std::min(width, height * w / h);
        const int dh = std::min(height, width * h / w);
        const int x = (width - dw) / 2, y = (height - dh) / 2;
        const bool scissor = glIsEnabled(GL_SCISSOR_TEST);
        glDisable(GL_SCISSOR_TEST);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, it->fbo);
        if (left && history) {
            glBindFramebuffer(GL_READ_FRAMEBUFFER, history);
            glBlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        } else if (dw != width || dh != height) {
            const GLfloat black[] = { 0, 0, 0, 1 };
            glClearBufferfv(GL_COLOR, 0, black);
        }
        glBindFramebuffer(GL_READ_FRAMEBUFFER, source);
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
        // Clip the full blit so the sampling grid stays fixed on letterboxed displays.
        GLint box[4];
        if (left && history) {
            glGetIntegerv(GL_SCISSOR_BOX, box);
            const int dx = (left * dw + w - 1) / w;
            const int dy = (top * dh + h - 1) / h;
            glEnable(GL_SCISSOR_TEST);
            glScissor(x + dx, y + dy, dw - dx, dh - dy);
        }
        glBlitFramebuffer(0, 0, w, h, x, y, x + dw, y + dh,
                          GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, read);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw);
        if (left && history) glScissor(box[0], box[1], box[2], box[3]);
        if (scissor) glEnable(GL_SCISSOR_TEST);
        else glDisable(GL_SCISSOR_TEST);
        // Submit the write fence to Mesa before handing the implicit-sync buffer to Wayland.
        glFlush();
        history = it->fbo;
        it->busy = true;
        if (!active) fprintf(stderr, "Starship: DMA-BUF HUD active\n");
        active = true;
        return it->buffer;
    }
};
