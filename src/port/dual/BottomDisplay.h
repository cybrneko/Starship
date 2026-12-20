#pragma once

#include <cstdint>
#include <memory>

// Owns a private Wayland connection to Armada's existing secondary Gamescope.
// The renderer supplies pixels in top-to-bottom RGBA8 order.
class BottomDisplay {
  public:
    BottomDisplay();
    ~BottomDisplay();
    BottomDisplay(const BottomDisplay&) = delete;
    BottomDisplay& operator=(const BottomDisplay&) = delete;

    void Poll();
    bool Ready() const;
    bool CanPresent() const;
    void Present(const uint8_t* pixels, int width, int height);

  private:
    struct Connection;
    std::unique_ptr<Connection> connection;
};
