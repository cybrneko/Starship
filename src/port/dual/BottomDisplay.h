#pragma once

#include <cstdint>
#include <memory>
#include <utility>

// Presents the original HUD framebuffer in top-to-bottom RGBA8 order.
class BottomDisplay {
  public:
    virtual ~BottomDisplay() = default;
    BottomDisplay(const BottomDisplay&) = delete;
    BottomDisplay& operator=(const BottomDisplay&) = delete;

    static std::unique_ptr<BottomDisplay> CreateArmada();
    static std::unique_ptr<BottomDisplay> CreateDesktop(int width, int height);
    virtual void Poll() = 0;
    virtual bool Ready() const = 0;
    virtual bool CanPresent() const = 0;
    virtual std::pair<int, int> Size() const = 0;
    virtual void Present(const uint8_t* pixels, int width, int height) = 0;
    // The presenter can consume the source in the current GL context.
    // A nonzero left/top requests a paused status update. False selects readback.
    virtual bool PresentTexture(uintptr_t texture, int width, int height, int left, int top) { return false; }
    virtual bool ClosedByUser() const { return false; }

  protected:
    BottomDisplay() = default;
};
