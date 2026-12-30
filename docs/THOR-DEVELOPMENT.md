# Starship Dual-Screen Edition development notes

Target hardware is Ariadne, an AYN Thor Max with Snapdragon 8 Gen 2,
Adreno 740 and 16 GB RAM. The initial builds and asset extraction ran
natively on its AArch64 Linux CPU. Armada was `20261218.f5af3ab`
(Fedora 44), kernel `7.2.6`. Desktop support was subsequently built
natively on Artemis, an x86_64 NixOS workstation.

## Source baseline

| Source | Revision |
| --- | --- |
| [HarbourMasters/Starship v2.0.0](https://github.com/HarbourMasters/Starship/tree/cb19785b51698185a688e17ba1a34c7889195bdb) | `cb19785b51698185a688e17ba1a34c7889195bdb` |
| [Pinned libultraship](https://github.com/Kenix3/libultraship/tree/45c4f8d6c19c6176f5e0918917c655ea09ecc212) | `45c4f8d6c19c6176f5e0918917c655ea09ecc212` |
| [Pinned Torch](https://github.com/HarbourMasters/Torch/tree/f75facb20883570ed091e8ae733ec0539f606e57) | `f75facb20883570ed091e8ae733ec0539f606e57` |
| Fork libultraship revision | `1f9f06a243b2f01c7f09798832109bad4aaf77cd` (README update; renderer code matches `10919ea54f03f21991fc1199c3d9d5b6c08a9a24`, with fixed-framebuffer resizing and auxiliary SDL window input isolation) |
| [Shipwright Android Dual Screen](https://github.com/chilhaps/Shipwright-Android-Dual-Screen/tree/33185ad59e011959aa6a6fbcf4a854f123b7e4a3) | `33185ad59e011959aa6a6fbcf4a854f123b7e4a3` |
| [Shipwright Android Dual Screen Bleeding Edge](https://github.com/Dizax-git/Shipwright-Android-Dual-Screen-Bleeding-Edge/tree/d76f5aad2b746fe2c633bfbd8180290dafa6e612) | `d76f5aad2b746fe2c633bfbd8180290dafa6e612` |
| [Armada](https://github.com/armada-os/armada/tree/f5af3abd9e3bbc595cce8db777bbd0d9958ab895) | `f5af3abd9e3bbc595cce8db777bbd0d9958ab895` |

The `thor-dual` branch preserves the upstream Starship history and pins
the patched renderer from the [companion libultraship fork](https://github.com/cybrneko/libultraship/tree/starship-thor).
To build from a fresh checkout, initialize the pinned submodules:

```sh
git clone --recurse-submodules --branch thor-dual https://github.com/cybrneko/Starship.git
```

The historical renderer patch is also retained for applying the focused
changes to the original pinned upstream revision:

```sh
git submodule update --init tools/Torch
git clone https://github.com/Kenix3/libultraship.git libultraship
git -C libultraship checkout 45c4f8d6c19c6176f5e0918917c655ea09ecc212
git -C libultraship apply --unidiff-zero ../patches/libultraship-clear-framebuffer.patch
```

The local submodule includes a framebuffer selection flag which clears
color through the active graphics API, asynchronous RGBA8 readback in
the OpenGL backend, and a fixed-resolution framebuffer with separate
logical and pixel dimensions. The SDL pacing adjustment preserves frame
deadlines across brief overruns. Presentation-only SDL windows receive
their own window events while gameplay input and the primary menu remain
associated with the game window. The patch contains all these changes.

Other fetched revisions observed in the successful native build:

| Dependency | Revision |
| --- | --- |
| dr_libs | `da35f9d6c7374a95353fd1df1d394d44ab66cf01` |
| ImGui | `4806a1924ff6181180bf5e4b8b79ab4394118875` (upstream CMake applies its patch) |
| prism | `7ae724a6fb7df8cbf547445214a1a848aefef747` |
| StormLib | `28c9b4be3f23c6b3a5ff55cacac7dbe5b9cdc4fc` |
| thread-pool | `097aa718f25d44315cadb80b407144ad455ee4f9` |
| yaml-cpp | `28f93bdec6387d42332220afa9558060c8016795` |
| tinyxml2 | `321ea883b7190d4e85cae5512a12e5eaa8f8731f` |
| stb_image | `0bc88af4de5fb022db643c2d8e549a0927749354` |
| sse2neon | `2272251cc3ad9cba8b8c47c4065811cfb396b802`, verified SHA-256 `932e41317cc325846256695d2aa83812ff6b6d065c8994b73a461efaf1f10bc3` |

## Native build and launch

Ariadne's host had no development compiler or CMake. The existing rootless
Fedora 44 Podman image supplied an isolated build environment. The game
runs directly against Armada's native SDL2 compatibility, Mesa and system
libraries outside the container. No system package installation is needed.
The tested container compiler is GCC 16.2.1 and CMake 4.3.0. The initial
unmodified upstream CMake configuration compiled its dependencies, then
failed with `cc: error: unrecognized command-line option '-mfpu=neon'`.
AArch64 includes Advanced SIMD by default. Removing the 32-bit ARM-only
flag fixed the baseline. The first configure also spent time cloning
miniaudio test dependencies of dr_libs. Those test submodules are now
skipped.

Inside a native Fedora 44 development container (or equivalent mutable
AArch64 Linux environment), install the following build dependencies:

```sh
dnf install -y gcc gcc-c++ git cmake ninja-build make \
  SDL2-devel libpng-devel libzip-devel libzip-tools \
  nlohmann-json-devel tinyxml2-devel spdlog-devel boost-devel \
  libogg-devel libvorbis-devel libglvnd-devel glew-devel \
  wayland-devel wayland-protocols-devel pkgconf-pkg-config \
  zlib-devel bzip2-devel openssl-devel curl unzip which findutils python3 ccache
```

The dedicated development container on Ariadne uses a bind mount of
`~/dev/starship-dual` at `/work` and is named `starship-dual-build`.
From a native shell with those dependencies, build the project and its
small local asset tool with:

```sh
cd Starship
cmake -S . -B build-native -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
  -DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache
cmake --build build-native --target Starship starship-assets -j 5
```

An ordinary native Linux build generates `starship.o2r` from the tracked
port resources and copies the vendored SDL controller database into the
build directory. The port archive contains the port's additional gauge
textures and shaders and requires no player ROM. For a new build, run
the asset utility from the build directory with a supported ROM supplied
by the player. It uses the pinned Torch library and preserves existing
archives. Keep the player's ROM and `sf64.o2r` private.

```sh
cd build-native
./starship-assets '/absolute/path/to/your/Star Fox 64.z64'
./Starship
```

The build preserves an existing custom controller database. The initial
PortMaster installation on Ariadne supplied a working
`gamecontrollerdb.txt` (740 mappings). The [PortMaster listing](https://portmaster.games/port/?name=starship)
was investigated. Its pre-existing binary was verified as AArch64 but
was not a working installation and did not contain the player archive.
The local native build does not require that binary.

In Steam, add the native `Starship` binary from `build-native` as a
non-Steam game with Start In set to the same directory. Disable forced
compatibility tools. On Ariadne the created shortcut points to
`/home/armada/dev/starship-dual/Starship/build-native/Starship`.
The optional `launch-thor.sh` script is copied beside the built executable.
Use `STARSHIP_DUAL=0 %command%` in Steam's launch options to force
single-screen operation. `STARSHIP_DUAL=1` permits the saved preference
to take effect, and is unnecessary in ordinary use. When enabled, the
game looks for Armada's stable secondary socket and otherwise opens a
regular SDL desktop window. `STARSHIP_DUAL_FULLSCREEN=0` keeps the
existing primary window mode when using the Armada backend. The CMake
option `-DSTARSHIP_BOTTOM_WAYLAND=OFF` omits the private Armada Wayland
connection while retaining the SDL desktop presenter on Linux.

In the F1 **Graphics** menu, **Dual Screen Enabled** defaults to disabled
on a fresh configuration and is saved in `starship.cfg.json`. Turning it off restores the original
gameplay HUD, map layout and camera, prologue, and single-screen menus,
and closes Starship's private secondary Wayland surface so Armada's
existing lower-screen client can become visible again. Campaign
checkpoints remain available in either mode when enabled under
**Settings → Campaign Checkpoints Enabled**. Turn the option back on to
reopen the secondary surface during the same game session. A launch with
`STARSHIP_DUAL=0` forces the feature off. The optional **Clock and Battery**
checkbox controls the device readout on the gameplay and map panels,
including during pause. Its saved preference is retained while dual-screen
mode is disabled. **Dynamic Bottom Screen Layout** is an independent
opt-in graphics checkbox, disabled by default, which adapts the lower
panel to its surface's aspect ratio. It uses the same 310x270 logical
canvas as static mode on the Thor's 1240x1080 screen.

### Desktop Linux x86_64

The same source tree builds natively on x86_64 Linux. Install the Linux
dependencies above (or the packages listed in `docs/BUILDING.md`),
adding X11 headers where SDL's system-window headers require them.
Wayland client development headers, wayland-protocols and wayland-scanner
are optional for the Armada backend. On Artemis, a temporary Nixpkgs
26.05 build shell supplied the following dependencies. The tested
Nixpkgs source path was `/nix/store/bbcd1p6sa1y7s2h7812hxqv89spxfyq3-source`;
on a flake-only NixOS installation, pass `-I nixpkgs=<nixpkgs source>`
to `nix-shell` if the default Nix search path has no Nixpkgs entry.

```sh
nix-shell -p cmake ninja pkg-config SDL2 libGL libzip libpng zlib bzip2 \
  nlohmann_json tinyxml-2 spdlog libogg libvorbis boost wayland \
  wayland-protocols wayland-scanner libffi libx11 libxext libxrandr libxi \
  libxcursor libxinerama libxkbcommon ccache
```

From the Starship checkout on the x86_64 machine, build with:

```sh
cmake -S . -B build-x86 -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_POLICY_VERSION_MINIMUM=3.5
cmake --build build-x86 --target Starship starship-assets -j 3
```

Generate the game archive privately with `starship-assets` as described
above, or copy the player's already-generated `sf64.o2r` into `build-x86`.
For normal use, run `cd build-x86 && ./Starship`. The executable built on
Artemis is linked against its native NixOS libraries. Other Linux
distributions can build against their own native dependencies using the
same CMake commands. Keep the player's ROM, extracted archive, settings
and saves out of Git and distributable packages.

Enable **Dual Screen Enabled** under F1 → Graphics. On a regular Linux
desktop the game opens a separate, resizable **Starship instruments**
window, selecting a display other than the primary game's display when
possible. The desktop compositor retains control of placement. Move or
maximize the instruments window using the window manager, or press F11
with that window focused to toggle its fullscreen mode. Static mode
renders the original 310x270 logical instrument panel at 620x540 and
scales it proportionally into the available window, centered with black
margins as needed. The Thor continues using its exact 2x scale
to 1240x1080.

Enable **Dynamic Bottom Screen Layout** in F1 → Graphics to expand the
logical canvas horizontally or vertically according to the secondary
surface's aspect ratio, keeping the same instrument and font sizes in
logical coordinates. For example a 16:9 surface renders a 480x270
logical panel at 960x540. The gauges and counters are anchored to the
left, center and right of the top panel, the radio and radar remain
centered, and contextual indicators and device status adjust to the
available space. The map's top statistics keep their respective
alignment, the campaign strip stays centered in both axes, and the
clock and battery stay in the bottom corners. The starfield and idle
emblem use the same expanded canvas. The maximum logical dimension is
960, with aspect-fit margins for more extreme aspect ratios.

Resizes are debounced for 150 ms. The renderer cancels an outstanding
asynchronous readback before resizing the existing framebuffer and
its viewports at an original game-update boundary. On that update it
replays the current matrices for interpolated frames to avoid
interpolating across incompatible layouts. The rendering cadence
and original simulation rate are preserved. When paused, the last
complete gameplay panel is scaled to fit a resized window until play
resumes, so the original radar and dialogue remain visible. The clock
and battery continue updating during pause.

On a single-monitor desktop the primary game must be
windowed to open the separate HUD safely. Closing the instruments
window disables dual-screen mode and restores the original HUD; the
game and campaign remain active.

Optional launch environment overrides are `STARSHIP_DUAL_BACKEND=auto`
(the default), `armada`, or `desktop`. Set
`STARSHIP_DUAL_MONITOR=<SDL display index>` to select an explicit
desktop monitor using its zero-based SDL index. A Wayland compositor
may choose a different initial window position. The device readout uses
local time and SDL's power information, so a machine with no reported
battery shows just the clock.

On Ariadne, the top Gamescope session reports a 120 Hz display mode,
but the game-side SDL swap interval can limit Starship to 60 rendered
frames per second when Enable Vsync is checked. With interpolation set
to 120 FPS this makes the original simulation run at approximately
half speed. Disable Enable Vsync in the game's F1 graphics menu for
120 FPS interpolation on this device. The built-in frame limiter
continues pacing the game. Keep Gamescope's external frame limiter
disabled or high enough for the selected interpolation setting.

To investigate frame pacing, use `STARSHIP_PERF_TRACE=1 %command%` in
Steam's launch options (or set the environment variable before launching
from a shell). The game writes `starship-frame-trace.csv` in its working
directory, reporting rendered-frame intervals, draw and simulation gaps,
secondary-display timing and the last observed audio queue depth. A new
diagnostic launch replaces the previous trace. Regular launches do not
write this file. The appended `capture_ms` column measures PBO command
submission. It is included in `readback_ms`, which also covers zero-timeout
polling, mapping, copying and unmapping. A poll can finish in a different
row. On DMA-BUF, `submit_ms` measures GL submission and surface commit.
These are host elapsed times. The frame callback and release arrive later.
`hud_ms` includes the entire secondary service call, including event dispatch.
The HUD display lists themselves execute inside `draw_ms`.

## Rendering and presentation

The pinned Shipwright Android sources were inspected directly. Both use
an offscreen framebuffer and emit `gsSPSetFB` and `gsSPResetFB` around
original display-list generation. Their Android presentation uses a
second EGL window surface and context sharing the primary context's HUD
texture. In the Bleeding Edge fork the implementation resides under
`soh/soh/Enhancements/DualScreenHUD/`; it also scopes the game-side
aspect ratio. These Android presentation bindings do not apply directly
to the Linux compositor.

Starship's existing Fast3D interpreter accepts the custom framebuffer
opcodes `G_SETFB` (0x21) and `G_RESETFB` (0x22). The interpreter flushes
pending triangles when switching targets. The focused renderer patch
uses one previously unused bit in `G_SETFB` to clear the target's color
attachment on the first HUD pass, independent of N64 pipeline state.
This fixed the original shield proof where old bar pixels remained
visible after damage. The reset opcode restores the actual scene target,
including the primary renderer's offscreen/MSAA target. The HUD always
uses its own single-sample color/depth target.

`src/engine/fox_game.c` scopes the original `Radio_Draw`, `HUD_Draw`,
`HUD_DrawBossHealth`, and `AllRange_DrawCountdown` calls for one-camera
single-player gameplay. `HUD_EdgeArrows_Update`, reticles, lock-on marks,
help alerts and glare/fades stay associated with the gameplay scene.
The original full-screen mission-result, briefing, title, training
menu and ending screens use the upper target. Versus stays on the upper
screen. The pause menu stays on the upper screen while the lower display
holds the last complete gameplay HUD. This preserves the original radio
state and draw frequency, including portrait damage effects, and avoids
moving HUD elements back up when paused.

The initial framebuffer was 320x240. The panel now uses 310x270 logical
coordinates, rendered at 620x540 pixels and scaled exactly 2x to the
Thor's 1240x1080 screen. Original 1.5x HUD assets use three render
pixels per texel. Original 2D coordinates use logical space while the
renderer scopes perspective HUD models to an aligned 320x240 viewport.
The bottom-centered radar uses a separate bottom-aligned 320x240
viewport for its projected markers, allowing them to reach the bottom
of the HUD framebuffer while retaining the original camera projection.
The orthographic HUD projection covers the full height. The gameplay
aspect ratio is restored after each display-list scope. Original textures,
fonts, models, bars, digits and animation functions render the instrument
panel. Radio portraits, dialogue, teammate shield gauges, wrench and
static effects share the same bottom group. The radar uses its original
frame and marks with a shared larger layout transform. The instrument
section uses Starship's original message-window texture and font.
Its three columns group shield/boost, hits/rings and lives/bombs. The
radio retains its existing scale immediately below that strip. The
radar is horizontally centered underneath, and the boss gauge and
countdown have their own spaces beside it. A small lower-right
device-status readout uses the original small text font and boost gauge
textures to show local 24-hour time, battery percentage (PCT), and a
green CHG or FULL indication. SDL's native power API supplies the
battery data, sampled every two seconds. The readout remains separate
from the gameplay boost-meter state. When paused, only the rendered
status area is refreshed on a changed value, retaining the last
complete gameplay HUD elsewhere.
The background uses the original 32x32 RGBA16 Arwing console material,
`ast_arwing/D_arwing_30129F0`. The first redirected HUD pass draws a
single enlarged clamped texture with a dark tint so the gauges and
messages remain legible. The asset is defined for both supported US ROM
revisions. No new texture files are included in the fork.
The player shield and radio teammate health bar account for the
transparent margins of the original shield cap. Each of the three
instrument columns shares a visible left alignment, and the radio typewriter
maintains fractional glyph positions through display-list generation.

The interactive campaign map also uses the independent HUD framebuffer.
`Map_Draw` redirects the original `Map_801A9DE8` campaign status and
`Map_RestartLevelLifeDown_Draw` sequence when the original status is
visible. The hit totals and remaining Arwings sit along the top. The
original seven-slot route strip is centered across the middle, including
the 3D planet models, flashing selection, colored links, medals, mission
hit counts, and teammate indicators. A translated perspective viewport
aligns the models with their original 2D frames. The lower map now draws
the original starfield behind its status elements. The existing
`Background_DrawStarfield` renderer selects the region immediately below
the upper view in the same generated field, using the same camera
offsets, colors and rotation. Its lower-view projection preserves the
apparent size of the original stars on the two equally tall Thor panels.
Each view keeps its own star interpolation history. A yellow map-font
clock sits at the bottom left and
battery percentage, boost gauge assets, and charging indicator at the
bottom right. The original map and route-choice controls use the upper
screen. Dual-screen map overview cameras orbit the system's central
point at the original distance of 3375 game units, with the original orientation
and camera controls. The mission travel animation returns to that
overview. Single-screen map entry uses the original camera parameters.

When no gameplay or map status is being drawn, `Game_DrawIdlePanel`
draws a very dim red emblem on the cleared black lower framebuffer.
The original 64x32 red fox texture (`D_GREAT_FOX_E009CB0`) comes from the
player's archive, and its red chroma supplies the emblem's alpha mask.
The title and menu screens are exceptions to the black backdrop when
their original starfield is visible. `Game_Draw` reuses the same
`Background_DrawStarfield` lower projection used by the map, after the
original upper title or menu draw. The title sequence animates using the
original camera and star offsets, while the menu backdrop is submitted
once and stays static. Black idle images are also submitted once per
transition. Normal HUD and map passes replace them using
the existing framebuffer and presenter, and no extracted texture is
stored in the repository.

During the new-campaign narration, `Map_Prologue_Draw` opens a lower-target
pass for the original starfield and `Map_PrologueArwing_Draw`. The upper
starfield, scrolling narration, original fading text margins, and
illustration crossfades still render in their original positions. The
lower pass uses a translated perspective viewport to place the original
rotating Arwing near the center of the panel, retaining its original
model, lighting, animation and fade. This pass occupies the lower
display for the prologue, including the original opening screen fade.
The subsequent Lylat System title card uses the same lower starfield
pass until the interactive map status appears, preserving the continuous
background across that transition.

`GameEngine::RunCommands` replays original display lists for interpolated
frames. `DualScreen_Present` runs after a successful interpreted frame,
with a 33 ms presentation interval. At 120 rendered FPS the HUD normally
submits every fourth frame. Rendering, interpolation, radio logic and
simulation still use the original display lists and cadence.

### Armada GPU presentation

The game owns the OpenGL context and a private Wayland connection to
`gamescope-secondary`. Gamescope owns the output and DRM lease. A second
render context or a second lease would duplicate work here. A shared GL
context alone would still need a way to present across the compositor
boundary. The primary renderer can blit directly from the existing
single-sample Fast3D HUD texture into a reusable export texture. This
also keeps HUD drawing independent of compositor backpressure.

On builds with EGL and the stable linux-dmabuf protocol, Starship requests
EGL for SDL X11 when the Armada socket is present. Explicit SDL settings
take precedence. Set `STARSHIP_HUD_TRANSFER=shm` to force the previous
transfer path. Look for `DMA-BUF HUD active` in stderr to confirm selection.

- Three surface-sized opaque RGB textures are allocated once. EGLImage
  export supplies the actual fourcc, modifier, plane count, stride and
  offset. Accept only single-plane layouts advertised by the compositor.
  Wayland carries the descriptor during asynchronous import and each local
  descriptor is closed after marshalling. Each texture, FBO and imported
  Wayland buffer persists for the lifetime of the connection.
- The game blits the original HUD with nearest filtering and the original
  row orientation. During pause a GPU copy of the last submission preserves
  the instruments and only the status area is updated. No CPU pixel data
  enters the DMA-BUF path. The initial black surface uses shared memory.
- On Mesa and Gamescope the producer flushes GL commands before commit
  and relies on implicit DMA-BUF synchronization. Writes require a free
  slot and a completed frame callback. Only Wayland release returns a
  slot to the producer. The latest submission stays reserved for paused
  updates. Busy frames are skipped and the previous image stays visible.
  There is no secondary swap interval, blocking fence wait or worker queue.
  The existing three-second watchdog also covers import and release stalls.
- Missing export support, an incompatible layout or an asynchronous
  rejection selects the existing PBO path. Builds without EGL or the
  stable protocol XML skip DMA-BUF. Desktop SDL uses the PBO and streaming
  texture. The private connection and all GL objects are released on exit
  or display shutdown.

### Readback fallback

The fallback reads the HUD into one reusable pixel pack buffer, polls
its GL fence with zero timeout on later frames, then maps and copies it.
The CPU swaps the completed vector into place for full updates and
copies only the status rectangle on pause. Armada converts and scales
to a released shared-memory slot and creates a fresh Wayland buffer
identity per submission for Gamescope's shared-memory texture cache.
A stale capture is discarded after a mode or status change. A second PBO
would permit more in-flight captures, but the measured submission cost
was small and the completed capture still needs CPU conversion.

The presenter never runs gameplay code or processes game input. If the
secondary surface closes, the output is removed, callbacks or releases
stall, or acquisition fails, the HUD returns to the main display on the
next original frame. Closing the private surface restores the previous
bottom client. No new service or competing DRM lease is created.
The desktop presenter uploads the same completed pixels to a streaming
SDL texture, retains a completed texture for window resize and expose
events, and presents with its own renderer. It restores the game's
OpenGL context after work on the auxiliary renderer, uses SDL's logical
size for aspect-preserving scaling, and handles the instruments window's
resize, close and F11 events. Closing that window switches the saved
dual-screen preference off and returns the HUD to the primary display.

### Ariadne measurements, December 27

The original checkout already used an asynchronous PBO. On the Adreno 740,
submission cost about 0.03 ms. A ready fence did not make mapping and
copying free. The largest costs were on completion and CPU scaling. The
old private Wayland surface used shared memory, with no explicit texture
upload in the game. Gamescope consumed the buffers. Desktop SDL used
a streaming texture. Neither presenter spawned a second simulation.

These runs used the native ARM64 release flags, Mesa 26.3.1 and the
original 120 FPS interpolation setting. A temporary test executable
called the game's mission entry point in a disposable save directory.
Each scene used the same test executable for all three paths. The primary SDL surface was offscreen for the longer runs.
The secondary Gamescope presented to the physical 1240×1080 panel. Audio used the
dummy driver. The opening sequences ran without controller input and
included the transition into player control. All three scenes used
the same 4–63.5 second window out of each 65 second trace. Timing excludes
the separate diagnostic build used to check pixels.

| Mission | Path | FPS | 1% low FPS | p99 ms | Max ms | >12.5 ms | HUD ms/update | CPU % | GPU % |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Corneria | Single | 120.00 | 118.28 | 8.357 | 10.38 | 0 | — | 18.9 | 6.4 |
| Corneria | PBO | 120.00 | 93.72 | 8.357 | 18.99 | 22 | 1.555 | 22.5 | 7.4 |
| Corneria | DMA-BUF | 120.00 | 115.65 | 8.359 | 17.07 | 2 | 0.103 | 20.9 | 7.4 |
| Sector Y | Single | 119.94 | 96.49 | 9.295 | 38.40 | 1 | — | 28.4 | 6.6 |
| Sector Y | PBO | 119.96 | 103.85 | 8.362 | 28.88 | 11 | 1.425 | 33.9 | 7.6 |
| Sector Y | DMA-BUF | 120.00 | 88.27 | 9.439 | 15.58 | 17 | 0.101 | 30.8 | 7.6 |
| Venom, Andross | Single | 120.00 | 117.41 | 8.359 | 15.48 | 1 | — | 22.7 | 6.2 |
| Venom, Andross | PBO | 119.94 | 68.00 | 8.382 | 40.73 | 60 | 1.763 | 26.9 | 8.1 |
| Venom, Andross | DMA-BUF | 119.96 | 114.32 | 8.362 | 29.50 | 1 | 0.102 | 22.0 | 8.1 |

Average FPS is rate-limited. The 1% low is 1000 divided by the mean of
the slowest 1% of intervals. Median intervals were 8.333 ms. HUD cost
sums all secondary service calls over submitted updates. CPU is the final process
CPU reading from ps, where one fully used core is 100%. GPU is an approximate
process busy fraction from one MSM DRM fdinfo engine counter sampled
about once a second. These estimates are process-specific and exclude
Gamescope. Charging prevents a meaningful device power comparison.

The PBO path spent 0.81–1.10 ms polling and copying completed frames
and 0.48–0.51 ms converting, scaling and submitting. GPU submissions
took 0.05–0.06 ms of host time. The PBO path had 92 HUD calls
over 4 ms, 89 of them followed by an interval over 12.5 ms. No DMA-BUF
HUD call reached 4 ms. These measurements include driver overhead.
They do not isolate GPU execution time or the physical scanout latency.

Sector Y had a worse offscreen 1% low with DMA-BUF. The slowest 1% of
those intervals averaged 6.27 ms between presentation and the next
draw, also visible in single-screen mode at 6.48 ms. With the primary
Xwayland window on the primary Gamescope, separate 3–26 second Sector Y
runs yielded 74.32, 75.63 and 87.16 FPS for the single, PBO and GPU
1% lows respectively. The corresponding frame counts above 12.5 ms
were 17, 14 and 4. Each case was one pass and temperature, game events
and compositor scheduling were uncontrolled. Only runs with a confirmed
secondary screen contributed dual measurements.

Separate diagnostic runs logged the radio and boss state once per
second. Corneria included 22 samples with the radio active, followed by
player control. A verified dual-screen Venom run captured Andross with
the boss flag set, at 120 FPS with a 119.17 FPS 1% low over seconds
55–62. This is a short sample of the encounter. Two primary Xwayland
launches of the instrumented Venom test failed the secondary startup
check before the ready callback. Both reverted to the primary HUD.
The offscreen primary repeat used DMA-BUF with the real secondary panel.
A fresh primary Gamescope launch after clean shutdown reached the ready
callback with each backend, including three accepted DMA-BUF imports.
The cause of the two earlier startup failures remains unresolved.

A separate test-only read compared the source to twelve exported Sector Y
frames. Every RGB pixel matched nearest-neighbor 2× replication, including
changing gameplay pixels. Wayland diagnostics confirmed three plane
descriptors at offset zero, 5120-byte stride and modifier
`0x0500000000000001`, repeated commits and releases. Those diagnostic
reads are absent from the release. The final ARM64 X11 build submitted
without PBO calls. An earlier build also passed forced shared-memory,
desktop and single-screen runs. A synthetic SDL
quit returned exit code zero, destroyed the private surface, and left the
same secondary socket and output available. Linux x86-64 passed an SDL
offscreen windowed dual-display smoke test. Physical Duo, long play,
pause and resume, visual scanout and repeated lease loss need hands-on
verification.

To compare modes with your own inputs, preserve each trace under a new
name after exiting. Use `STARSHIP_DUAL=0`, then enable dual screen with
`STARSHIP_HUD_TRANSFER=shm`, then unset the override and verify the DMA-BUF
log. The fallback also includes a vector swap optimization in current
builds. The baseline above predates that change.

```sh
python3 scripts/hud-profile.py --start-ms 4000 --end-ms 63500 single.csv shm.csv gpu.csv
```

Ariadne's live device profile confirmed DSI-2 as the right-rotated top
1080x1920 panel and DSI-1 as the right-rotated bottom 1080x1240 panel.
The primary and secondary Gamescope sessions advertise landscape modes
and stable symlinks `gamescope-primary` and `gamescope-secondary` in
`$XDG_RUNTIME_DIR`. The installed `armada-run-bottom --defaults -- ...`
sets `WAYLAND_DISPLAY=gamescope-secondary` and the secondary Xwayland
DISPLAY, confirmed as `:2` during testing. Installed
`armada-bottom-gamescope.service` ran the existing lease client with
`--drm-lease-client /tmp/gamescope-lease.sock --drm-lease-yield`, applying
panel rotation. Starship connects directly to that already-running
Wayland session using the same approach as the prior Divisi project.

## Campaign checkpoint behavior

In F1 → Settings, **Campaign Checkpoints Enabled** defaults to checked.
Unchecking it returns Main Game to the original new-campaign flow,
hides the continuation menu and disables the Z continuation shortcut.
The existing checkpoint file is preserved while the option is off,
including during new campaigns, mission boundaries, game over and
campaign completion. Re-enabling the checkbox makes the preserved
checkpoint available from Main Game again. If re-enabled during an
active run, that run can replace the checkpoint at its next safe save
boundary. Campaign saving and dual-screen functionality can be toggled
independently for a stock single-screen campaign experience.

`campaign-checkpoint.json` is a separate version-2 JSON file in the
existing Starship user directory (`SHIP_HOME` when set, otherwise the
upstream app-directory behavior). Version-1 mission-start checkpoints
are also accepted and upgraded when the next checkpoint is written.
The original EEPROM data remains
independent. Loading validates ranges, array lengths, campaign levels
and the route using the original map path table. Malformed data is
ignored and logged. Saving writes to a temporary file, flushes and
renames it atomically. The user owns one campaign slot.

A new campaign creates a Corneria checkpoint. After completing a stage,
`Map_Setup_Play` saves a map-selection checkpoint after the results and
team status are finalized and the next default route is determined,
before the map travel animation. Changing the selected course updates
that checkpoint. Confirming the next course, entering the original
zoom/briefing sequence or choosing Retry Course writes the mission-start
state before `Play_Setup` normalizes saved team shields.
Direct Bolse/Area 6 to Venom transitions save before the original
`Game_SetGameState` mission setup. Smaller Venom phase transitions retain
the final mission's start checkpoint. Quitting on the map before route
confirmation preserves the completed mission and the selected next
course, including the original route-change and retry options.
Quitting in flight restores the confirmed mission start on the map,
including lives,
laser upgrades, bombs and rings as they existed at entry; ordinary
mid-stage checkpoints and lost-life progress remain the live game's
responsibility. Game over or campaign completion clears the active
slot when checkpointing is enabled and the current campaign owns it.

The file contains the mission index and level, the route, mission hit
counts and medals, team status and saved shield values, retry shield
values, cumulative hits, lives, laser/bomb/ring state, difficulty,
Great Fox and Star Wolf status, level-clear and map-path status. A
map-selection checkpoint also records the preceding mission outcome
and alternate-course selection. No
actors, pointers, transient render state, or raw memory layout is saved.
Continue Campaign is selectable from the original Main Game card when a
valid checkpoint exists, and both labels are centered using the
original game's text-width calculation. It restores the normal
interactive map through Map_Setup_Menu, rebuilding the visible route
and upcoming planet. Mission-start checkpoints already have a confirmed
course selected. Selecting Proceed or pressing A when a course is
confirmed starts the ordinary mission briefing/Play_Setup sequence, or
the original direct Venom transition. A Z shortcut is also available.

## Verified tests (2026-12-20)

- Native AArch64 baseline built and loaded the player's US 1.1 archive
  on Ariadne. Dynamic libraries resolved against the host, and Starship
  started in the existing compositor. User confirmed playing Corneria.
- An independent ARM64 Wayland test acquired a 1240x1080 fullscreen
  surface and submitted changing test pixels; 54 frames in five seconds
  while the native build was running. The surface released on exit.
- An ARM64 test of the actual BottomDisplay class used a private empty
  runtime directory. Connection failure logged the primary-HUD fallback,
  Ready and CanPresent remained false, and repeated polls and presentation
  attempts completed without a crash. This verifies acquisition failure
  without disrupting the live Armada display sessions.
- Actual Corneria upper/lower captures and the user's physical inspection
  verified that the original player shield moved to the lower display.
  The initial prototype had a stale gauge, fixed by clearing the actual
  color attachment. Subsequent real damage changed the readback from
  624 to 592 to 560 non-black pixels, and the user verified reactions.
  Typical readback in the 320x240 proof was approximately 0.8 ms.
- Full 4:3 relocated HUD capture showed the gauges, score, rings, lives,
  bombs and boost on the lower display with the 3D world, reticle and
  world-space indicators on the upper display. The user reported smooth
  gameplay.
- User completed Corneria, selected Sector Y, and exited. The persisted
  mission-2 file recorded 123 cumulative hits, 3 lives, hyper lasers,
  5 saved rings, prior Corneria hits and the selected Sector Y route.
  The user confirmed continuing Corneria first restarted the mission
  through its original intro, then resumed Sector Y through the new
  menu on a later launch. The full-screen capture confirmed Sector Y.
- A native test executable linked the actual game checkpoint source and
  original route validator. Using a separate copy of the Sector Y file,
  the round trip, unsupported version, negative lives, invalid route,
  wrong array length, out-of-range rings, truncated JSON, atomic rewrite
  and removal checks passed. The active player checkpoint was untouched.
  A subsequent native test used the actual version-2 checkpoint source
  and original route validator to verify version-1 loading, map-selection
  save/load, Katina and Aquas branch choices, rejection of invalid
  outcomes and routes, and preservation of the previous checkpoint on
  a rejected write. The user confirmed that the existing Katina save
  opened the restored interactive map, then proceeded to the mission.
  The subsequent version-2 mission-start file preserved the earlier
  200 total hits, five lives, and both mission results.
  The user then completed Katina with 78 hits and Mission Accomplished.
  Before confirming the next course, the actual map-selection
  checkpoint recorded Solar, all three prior hit counts, 278 total
  hits, five lives, hyper lasers, one saved gold ring, damaged teammate
  shields, and the alternate-route outcome. The user exited from the
  map and relaunched through Continue Campaign. A direct capture of
  the restored Solar map and the user's confirmation verified that
  the mission results, selected planet, lives and visible route were
  preserved. The checkpoint remained in map-selection mode afterward.
  The user also confirmed that the original Proceed / Change Course /
  Retry Course menu was available on the restored map.
- The dual-screen map was tested in the restored Solar campaign on
  Ariadne. The first build showed the original counters, colored route
  links, labels, scores, teammate indicators, clock, and battery meter
  in the intended positions. Its 3D planet icons were outside the
  framebuffer because the translated viewport used the primary Y
  convention. Correcting the offscreen Y origin restored the planet
  models inside the original boxes. Captures confirmed the upper map
  was centered on Solar, and the user approved the display arrangement.
  The user preferred the original 3375-unit overview zoom to the initial
  4200-unit adjustment, so the original distance was restored. The final
  native build captured Solar at the center of the upper 1920x1080 view
  at the original zoom, with the lower 1240x1080 view showing all seven
  route boxes, planet icons, 278 hits, five lives, and live yellow device
  status text. Captures with and without the Solar model verified its
  original flashing behavior. The game-over and retry animation paths
  still need a hands-on test in the new map layout.
- The user approved the shared starfield on the two screens, including
  its movement with the map. Native captures showed the original star
  colors and the complete campaign information over the lower backdrop.
  The user noticed the lower display's lower frame rate during motion.
  Removing the 33 ms limiter still yielded 57.9 upper FPS and 30.3 lower
  submissions per second, with 4.06 ms mean readback/presentation cost.
  An experimental bounded second frame in flight reached 53.6 upper FPS
  and 51.3 lower submissions per second at 4.39 ms mean cost, but the user
  reported audio crackling. At the user's request, the original paced
  presentation path was restored. The starfield remains on both screens.
- The initial idle Great Fox hull panel was tested on the physical title screen.
  The user approved the centered emblem and requested a substantially
  darker hull with stronger contrast. The experimental color combiner subtracted
  the hull's bright base before tinting the remaining panel details, and
  the emblem uses a muted red. The user verified that Continue Campaign
  replaces the idle panel with the original map status and starfield.
  The user then requested a fixed menu-style starfield instead of the
  hull background. The native starfield idle build showed the centered
  emblem and original star colors on the 1240x1080 display. Captures
  taken three seconds apart had identical SHA-256 hashes, confirming
  that the idle scene remained stationary while the upper title sequence
  continued. The user subsequently requested a plain black idle background
  and an even darker red emblem, so idle starfield drawing was removed.
  A native capture confirmed the centered subdued red emblem surrounded
  by black on the lower screen.
  The title and menu screens were subsequently given the original
  starfield as a backdrop. Paired native captures confirmed that the
  lower starfield changes during the original title sequence and becomes
  black when the upper sequence moves indoors. The user independently
  confirmed that the lower movement matches the intro cutscene and
  approved the main-menu appearance. Two lower-display screenshots
  taken two seconds apart while the original main menu was open had
  identical SHA-256 hashes, confirming that its stars remain static.
- New-campaign narration was tested on Ariadne with a backup of the
  active Corneria checkpoint. The first dual-screen prologue capture
  showed the original scrolling narration and illustrations over the
  upper starfield, and the original rotating Arwing over the lower
  starfield. Subsequent captures showed the changed Arwing orientation
  and the next illustrated narration passage. The user requested that
  the Arwing sit 40 physical pixels lower, so the viewport was adjusted.
  The initial transition briefly showed the idle emblem on the Lylat
  System title card. The final native build kept the stars across that
  card, the gradual planet appearance, and the interactive map. A series
  of paired captures verified the transition and the user approved it.
- A fullscreen 1920x1080 Sector Y pause capture showed the game and
  original pause menu on the upper screen and the enlarged HUD frozen
  on the 1240x1080 lower display. The user liked the radio size and
  location and requested clearer grouping of the instruments. The
  second layout iteration groups gauges and counters in a blue strip
  and the hits/rings in a matching left section using original assets.
  The subsequent integer-scale revision built and launched successfully
  on Ariadne. Actual Sector Y captures show the 1920x1080 uncluttered
  top display and 1240x1080 lower panel. The player collected the third
  gold ring, and the extended shield grew rightward while keeping the
  same visible left edge. The hits and ring indicators remained aligned,
  the labels lined up with the counters, and the user confirmed that
  the scaling and alignment looked good on the physical screen.
  Live Falco and Slippy radio captures confirmed consistent character
  spacing and matched teammate bar/portrait edges, including a partially
  depleted teammate shield. The player shield, boost, score and rings
  continued updating through the mission.
  In the Sector Y boss fight, the enlarged original radar displayed
  moving team and enemy marks, the vertical boss health bar appeared in
  the reserved center column, and neither overlapped the radio or
  counter groups. A pause capture preserved the complete lower panel
  and displayed the original pause menu on the upper screen. The
  additional-life animation after collecting three more rings was
  visible, and the life counter changed from three to four.
  At the user's request, the next revision moved the complete radar
  240 physical pixels left and the boss gauge 600 pixels right, to
  maintain the former right margin. The user tested the revised
  positions in Katina and preferred the original right-hand radar and
  center-column boss gauge, so those positions were restored.
  The rebuilt executable had the identical SHA-256 hash as the verified
  Sector Y instrument-panel build.
  The later Katina mission-start checkpoint retained the two completed
  planets (123 and 77 hits), 200 total hits, five lives, seven saved
  rings, single lasers, and the damaged teammates' shield values.
  Relaunching resumed Katina through its original introduction.
  The next layout revision integrated hits and rings into the top strip
  and aligned the outer counters' visible edges. A native paused Katina
  capture verified all three columns, the original radio portrait and
  dialogue directly below, and the centered radar with its projected
  team and enemy marks visible across the lower part of its frame.
  The authentic cockpit-background revision compiled natively on
  Ariadne. The textures were decoded privately from the player's
  existing archive for visual review. A paused Katina capture verified
  that the original console surface rendered beneath the existing HUD
  on the lower screen. The user found the first preview too bright and
  requested a stronger control-panel appearance. The second revision
  darkened the structural material and added the original cockpit
  instrument and switch panels beside the radar. That revision built
  successfully and was launched on Ariadne. The user selected the
  bottom-right switch-bank design as the only background material. The
  switch-bank-only revision built and launched successfully. Its paused
  Katina capture verified that the tiled texture filled the lower
  display underneath the original instruments, radio and radar. The
  user requested one enlarged panel and a substantially darker tint,
  so the final version draws a single symmetrical switch bank. The
  native build and Katina capture confirmed that the panel filled the
  lower display, and the user approved the appearance on Ariadne.
  A later review of original ship textures led to the user's selection
  of the 32x32 Arwing console (`D_arwing_30129F0`). The native build
  draws the single clamped texture with a subdued tint.
  Paused Corneria captures confirmed that it fills the lower display
  beneath the instruments and that the pause menu stays on the upper
  display. The user preferred this texture and requested slightly more
  contrast. The tint was increased from RGB 24/30/40 to 28/34/45 and
  compiled natively. The texture is loaded from the player's existing
  archive and all tinting is performed by the original render commands.
  An independent native SDL power probe reported the same 93 percent
  as Ariadne's system battery interface. The device-status revision
  built and launched in Katina. The capture showed 15:57 and 92 PCT,
  matching the system clock and capacity, and the user approved the
  readout's appearance. The user also plugged in the charger and
  confirmed that the bar turned green and displayed CHG.
  The first pause-refresh implementation exposed a framebuffer ordering
  issue because HUD_Draw restores the primary target before drawing the
  original pause menu. The readout was moved before HUD_Draw, ensuring
  that each status refresh remains on the lower framebuffer.
  The corrected native build was paused across the 16:01 to 16:02
  minute transition. The 1240x1080 lower-display captures differed by
  412 pixels, entirely within the changed final clock digit. Every
  pixel outside the device-status region was identical, and the
  original pause menu remained on the upper display.
- Steam exits previously showed `double free or corruption (!prev)`.
  Signal handling now defers SIGTERM, SIGINT and SIGQUIT to the main
  loop, joins the audio thread and uses matching `delete[]` for the
  upstream allocation pool. An isolated native title-screen SIGTERM
  test exited with status 0 and restored the secondary session. During
  a subsequent physical exit Ariadne itself crashed; the user reported
  similar occasional unrelated device crashes. The cause is unverified.
  After reboot, the next physical Steam exit and relaunch succeeded,
  and the user confirmed that exit was clean.
- An intermittent F1 menu issue was investigated in Steam Gaming Mode.
  A direct F1 X11 event delivered to the focused game window opened the
  existing libultraship menu and updated its saved visibility setting.
  The user remapped F1 to another Steam Input button and confirmed that
  it worked. The precise cause of the former binding issue is unknown.
- Native performance traces during play showed intermittent synchronous
  readback and scaling spikes of roughly 16 ms combined on the main
  rendering thread. CPU and GPU clocks were at their maximum configured
  values, CPU temperatures were approximately 55–59 C, and both the game
  and secondary compositor used relatively little GPU execution time.
  PipeWire reported no errors during the sampled interval, but the
  game's queued samples reached zero when its frame pacing slipped.
  With asynchronous readback and the exact 2x conversion, sampled
  active-HUD intervals at 60 FPS improved from an average 58.3 to
  59.1 FPS, while fewer than three frame intervals per minute exceeded
  25 ms, down from approximately 43. These were separate gameplay runs,
  so the scene and input sequences differed. Captures confirmed the
  original HUD remained visible and the user reported much smoother
  gameplay with clean audio. Secondary presentation averaged about
  23 FPS in those measured intervals.
- At 120 FPS interpolation with game-side Vsync enabled, the native
  trace showed four rendered frames per 30 Hz game update, each about
  16.7 ms, confirming the observed half-speed simulation. With Vsync
  disabled, subsequent 10-second samples measured 119.7 and 118.3 FPS,
  respectively, with no empty audio-queue samples. The user confirmed
  full-speed gameplay.
  The campaign map initially averaged only 103–109 FPS at the same
  target because its simulation and matrix interpolation work was
  concentrated at the start of each original frame. The resulting
  overrun reset the SDL frame deadline, even when later interpolated
  frames had time to recover. Preserving the deadline through overruns
  of at most two frame intervals, and rebasing after longer stalls,
  allowed the map to average 119.6–120.0 FPS over the next two full
  ten-second samples. The audio queue stayed above 1,200 samples, the
  lower map updated about 28–29 times per second, and the user confirmed
  clear audio.
- Both new Graphics menu preferences were tested in the native build.
  The user resumed the saved Meteo campaign and disabled dual-screen
  mode during the session. A paused Meteo capture showed the original
  shield, hits, rings, boost, lives and bombs in their single-screen
  positions. The lower capture showed Armada's normal BottomDash game
  artwork and OS status readouts, confirming that the game's private
  secondary surface had closed. Re-enabling dual screen restored the
  lower instrument panel and active Peppy portrait, shield and message.
  The configuration file recorded the checkbox values and the user
  confirmed that both options worked. The map camera also switches its
  overview target on the next idle or route-selection update.
- The desktop implementation compiled natively as an x86_64 ELF
  executable on Artemis and as AArch64 on Ariadne. The NixOS build
  required X11 development headers for SDL's system-window API and
  literal-text ImGui label calls to satisfy format-security hardening.
  The native x86 `starship-assets` utility also completed a private
  extraction of the player's US 1.1 ROM. Both ZIP archives passed
  integrity checks, and all 15,898 game archive entries and 13 port
  archive entries had identical CRCs and uncompressed sizes to the
  ARM64-generated archives.
  A fresh isolated X11 launch opened only the game window, with the
  dual-screen checkbox unchecked. Enabling it in the Graphics menu
  opened the SDL instruments window. Captures verified the original map
  stars, clock and battery, and the original Corneria gauges and
  counters on the instruments window during paused gameplay. A resize
  from 1116x972 to 1280x720 preserved the HUD's aspect ratio with centered
  side margins while paused. Closing the auxiliary window returned the
  HUD to the original main-screen positions, saved the disabled
  preference, and left the campaign running. The game exited with
  status 0 and a valid mission-start checkpoint.
  A subsequent native Wayland run under isolated Weston opened both
  SDL windows with the saved enabled preference. Its scene graph
  measured 60 primary and 30 secondary commits per second at the title
  screen. That game also exited with status 0. The x86 test configuration
  and test campaign were moved to the ignored `build-x86/test-data`
  directory before the user launched a fresh game on Artemis. The user
  confirmed the real desktop build worked, including two windowed
  surfaces on the same initial monitor, and preferred manual placement.
  Ariadne selected the private Armada presenter, used its existing
  1240x1080 surface, and the user confirmed the Thor layout looked right.
  Ariadne subsequently went offline before the final literal UI label
  and desktop hidden-window checks could be synced and rebuilt there.
  Those final source changes compiled and ran successfully on Artemis.

- Campaign checkpoint and dynamic layout options compiled in the native
  x86_64 Release build on Artemis. The new settings were exercised in
  an isolated X11 session with private copies of the configuration,
  EEPROM file and campaign checkpoint. A synthetic but valid Sector Y
  checkpoint with 123 cumulative hits was available by default.
  Turning checkpoints off with the continuation menu open dismissed
  it, disabled the Z shortcut and entered the stock Corneria narration,
  map and briefing. Both the test checkpoint and EEPROM files retained
  their exact SHA-256 hashes after the disabled run and clean exit.
  The checkbox remained unchecked on relaunch. Re-enabling it exposed
  Continue Campaign and restored the Sector Y route and 123 hits.
  An enabled Katina fixture then saved at the normal course-confirmation
  boundary.
- With the adaptive layout off by default, X11 retained the original
  centered panel with side margins on a 16:9 window. Enabling it
  produced a 480x270 logical canvas at 1280x720 and 1600x900, and
  310x516 at 600x1000. Captures verified Corneria's shield, boost,
  rings, counters and Peppy dialogue, plus Katina's original live
  all-range radar and radio in wide and portrait windows. The map
  displayed restored Corneria, Sector Y and Katina planet models,
  paths, hits and device status at their expected anchors. Resizing
  during pause preserved the whole panel and clock, then adapted
  the layout on resume. Returning to 1240x1080 produced the same
  310x270 canvas and 620x540 framebuffer as static mode. Closing
  the dynamic instruments window during Katina restored the original
  primary HUD and radar with the campaign still running.
- The final rebuild exercised repeated X11 resizes at 60 FPS
  interpolation and 4x MSAA, including 1333x777, 520x1040, 1280x720
  and 1240x1080. The restored map rendered correctly following
  resizing and exited normally. A private headless Weston desktop
  session showed 60 primary and 30 secondary surface commits per
  second. A second independent Weston compositor with the
  `gamescope-secondary` socket and 1240x1080 output exercised
  automatic Armada presenter selection. Dynamic mode produced a
  620x540 source framebuffer, exactly matching static Thor mode,
  and the secondary surface committed at 30 FPS. Terminating that
  private secondary compositor logged the expected HUD fallback;
  the primary compositor continued at 60 FPS and the game exited
  normally. These were local x86 tests using isolated display
  sessions. At that point the new changes had yet to be compiled or
  visually verified on Ariadne, which the user took with them during
  development.

### Native publication builds (2026-12-20)

After the user verified the updated x86 build, source revision
`dc8610d4db64b8da431284186f9f275ad57beb0e` and the pinned renderer
were synchronized to Ariadne. The previous remote source files were
backed up and compared with the local commit history before the
update. A checksum-only rsync verification confirmed the synchronized
source matched the local revision. The existing Fedora 44 ARM64
development container built both targets successfully. The updated
`build-native/Starship` is the executable used by the existing Steam
shortcut, and the previous executable was retained in the build
directory. Both ARM64 executables use the native Linux interpreter
and all shared library dependencies resolve on Armada OS. This
revision still awaits visual verification on the physical Thor.

Artemis retains the tested NixOS build in `build-x86/`. For publication
to ordinary Linux systems, a separate native x86_64 Release build
was compiled inside a rootless Fedora 44 container with project-local
storage under `build-x86/publish-container/`. The source tree came
from the exact committed Starship, libultraship, and Torch revisions,
with the pinned cached dependency sources. This build uses
`/lib64/ld-linux-x86-64.so.2` and conventional shared-library SONAMEs.
The release archives target Fedora 44-compatible runtime libraries,
including glibc 2.43 and spdlog 1.15 / fmt 11. Older or incompatible
distributions can build the same source with their native toolchain.

The Fedora x86 asset tool independently extracted the player's US 1.1
ROM using the publication staging metadata. ZIP integrity checks passed
and the CRC and uncompressed size of all 15,898 game entries and 13
port entries matched the existing verified archives. Both executables'
runtime dependencies resolved inside Fedora. The x86 game ran in a
private X11 session with the game and shader archives beside its
executable. It rendered both windows, resized to the expanded 480x270
logical canvas, displayed the narration and spinning Arwing, wrote a
new campaign checkpoint, returned to the 310x270 Thor-proportioned map,
and exited with status zero. The publication smoke test used a
temporary container and no player's live data.

The publication artifacts are staged locally in
`build-x86/publish/dc8610d4/` as
`Starship-Dual-linux-aarch64-dc8610d4.tar.gz` and
`Starship-Dual-linux-x86_64-dc8610d4.tar.gz`, together with
`SHA256SUMS`. The ARM64 executables were copied from Ariadne and
their checksums matched. Each archive contains the two executables,
the upstream tracked asset-extraction metadata and port inputs,
license notices, runtime-library requirements, and setup instructions.
The player's ROM, generated O2R archives, EEPROM, checkpoints and
configuration files are excluded. Each player runs the supplied
`starship-assets` utility to generate their local O2R archives.

### Optional Fichina name correction (2026-12-20)

F1 → Enhancements → Fixes → **Rename Fortuna to Fichina** is
unchecked by default and saved as `gRenameFortunaToFichina`. The
correction applies independently of dual-screen and campaign checkpoint
settings. It changes the map and mission title cards (including the
pause screen) and uses FI on the campaign strip and saved ranking
routes. The original level ID 14, planet ID 12, scene ID 11, resource
names, route table, and EEPROM and campaign checkpoint format are
unchanged.

The original map and in-mission Fortuna IA8 title cards are identical
168x28 textures in the tested US 1.1 archive. The enhancement builds
a private title texture at runtime using original glyph regions from
the Fortuna, Katina, Sector Y and Macbeth title cards in the player's
own game archive. Only the top name row is recomposed; the original
Former Defense Post subtitle and card dimensions are preserved. No
replacement title textures are stored in the project. The original
resource is selected immediately when the checkbox is unchecked.
The US 1.1 archive's 779 message resources were scanned, with no
Fortuna or Fichina references in the decoded text. Recorded speech
has not been exhaustively audited.

The native x86 build was tested with an isolated valid Fortuna
checkpoint (Corneria → Meteo → Fortuna, 199 hits). The default
campaign strip showed FO, and toggling the checkbox in the map
changed it to FI with both the checkpoint and EEPROM hashes intact.
The selected planet's briefing and the live all-range mission's
pause screen displayed the original-style Fichina title. Turning the
option off during pause restored Fortuna, with the mission-start
checkpoint and EEPROM hashes unchanged. Normal course confirmation
saved mission index 2, level 14 and the same planet route and score.
An isolated ranking fixture extended a preexisting valid default
ranking route to include Fortuna, with a correctly recomputed test
EEPROM checksum. In single-screen mode, its FO label switched to FI
while the ranking score, route, team status and entire EEPROM file
remained unchanged. The test games exited normally.

Source revision `76791ceed04081a6d3d22a9634dab0f110d7ed3f` compiled
on Artemis in both the NixOS and native Fedora 44 build environments,
and on Ariadne in the existing native ARM64 build container. A private
Fedora X11 launch also verified the corrected single-screen campaign
strip and briefing, and exited with status zero. The ARM64 executable
has been installed at the existing Steam shortcut path and its native
library dependencies resolve. Physical Thor verification of this
specific correction is pending.

Updated publication archives and checksums are in
`build-x86/publish/76791cee/`. The earlier publication archives
remain available. The updated archives include the new F1 setting
instructions and exclude private ROMs, extracted O2R archives and
user configuration and saves.

### Linux release resources (2026-12-21)

A report from a Duo user identified two missing files in the previous
publication archives. A native Linux build now generates `starship.o2r`
using the existing Torch packer, and copies the pinned SDL controller
database to the build directory. The database and its license are
included under `third_party/SDL_GameControllerDB/`. The asset utility
can generate `sf64.o2r` with the supplied port archive already present,
and `starship-assets --port-only` can independently rebuild that port
archive from the `port/` directory. Missing port resources cause an
explicit startup diagnostic.

For a native Linux publication build, check out the committed source,
build the game and asset utility, then run the packaging script with
the resulting build directory and an empty publication directory:

```sh
scripts/package-linux.sh build-native publish
```

The optional third argument specifies a host-native `starship-assets`
packer when packaging binaries built on another architecture or in a
different runtime environment. The optional fourth argument supplies
the fetched dependency source directory for license notices. The script
packs only committed port inputs and extraction metadata alongside the
executables, controller database, licenses, and instructions. It includes
the prebuilt port archive and excludes the player's ROM, `sf64.o2r`,
configuration and saves. The release instructions explain how to enable
the existing dynamic layout for other display proportions.

Revision `e3c59f0fe594dfc2bccb99021cf044d54d66df58` built on Artemis
under NixOS and Fedora 44. Three independent US 1.1 extraction tests
produced game archives with all 15,898 resource names, sizes, and CRCs
matching the earlier verified archive. One test began without either
archive and two began with a prebuilt port archive. All three port
archives had the same 13 entries, each matching the tracked port files.
Repeating extraction preserved both existing archives byte-for-byte.
ZIP integrity checks passed. The missing-port diagnostic was also
verified to exit with status one.

The freshly unpacked Fedora release loaded both archives and 758 Linux
controller mappings in a private X11 session. The title, narration and
map rendered, the 1280x720 test secondary window used a 480x270 logical
canvas, and both native test games exited with status zero. The static
Thor layout remains the default. Ariadne was unreachable during this
round, so a new ARM64 executable and physical Duo verification are
pending. The new x86_64 archive, checksums, and an architecture-neutral
support-file archive for existing ARM64 and x86_64 installations are
available locally in `build-x86/publish/e3c59f0f/`.

Later on December 21, Ariadne came online. The same source built natively
in its existing Fedora 44 AArch64 container, including the automatic
port archive target. Both executables resolve their native library
dependencies on Armada OS. The renderer source files match the pinned
fork revision, and the prior executable and asset tool were retained
alongside the new build. The existing game archive, controller database
and campaign checkpoint have unchanged SHA-256 checksums.

The complete ARM64 release was unpacked into a separate directory on
Ariadne. The included `starship-assets` generated the game archive from
the player's US 1.1 ROM in approximately 11 seconds while preserving the
bundled port archive. All 15,898 game entries matched the reference CRCs
and sizes, and independently generating the 13-entry port archive on
AArch64 also matched the shipped resources. Repeating the extraction
preserved both archives. A bounded 15-second native SDL offscreen launch
loaded both archives and 758 controller mappings successfully; the test
ended at its planned timeout. Physical Duo display testing remains
pending.

Matching native ARM64 and x86_64 publication archives, with source
revision `7df16c19` (the packaging source plus its initial test notes),
are staged in `build-x86/publish/7df16c19/`. Both archives passed the
support-file and private-data exclusion checks and their SHA-256
checksums. The existing Steam shortcut on Ariadne points to the updated
native executable.

### Armada 45 startup repair (2026-12-30)

Armada build `20261229.c8e8a36` provides fmt 12 and spdlog 1.17.
The existing Fedora 44 binaries require `libfmt.so.11` and
`libspdlog.so.1.15`. Both failed during dynamic linking, before SDL
startup. Keep the matching libraries beside the executables in
`armada-libs/` when moving this installation. The Steam executable
path stays the same.

To reproduce the local repair from the Starship source directory with
the original Fedora 44 build container running:

```sh
mkdir -p build-native/armada-libs
podman exec starship-dual-build tar -C /usr/lib64 -chf - libfmt.so.11 libspdlog.so.1.15 |
  tar -xf - -C build-native/armada-libs
podman exec starship-dual-build cmake -S /work/Starship -B /work/Starship/build-native \
  -DFETCHCONTENT_FULLY_DISCONNECTED=ON '-DCMAKE_BUILD_RPATH=$ORIGIN/armada-libs'
podman exec starship-dual-build cmake --build /work/Starship/build-native --target Starship starship-assets -j 5
ldd -r build-native/Starship
ldd -r build-native/starship-assets
```

For publication, copy the license notices from the same build container
before packaging. The release script checks both executables' relative
library paths and the architecture of each bundled library.

```sh
podman cp starship-dual-build:/usr/share/licenses/fmt/LICENSE build-native/armada-libs/fmt-LICENSE.txt
podman cp starship-dual-build:/usr/share/licenses/spdlog/LICENSE build-native/armada-libs/spdlog-LICENSE.txt
scripts/package-linux.sh build-native publish
```

Both binaries resolved the libraries on Ariadne. An isolated native
offscreen launch loaded both archives and 740 controller mappings and
ran to the planned 10-second timeout. The asset utility regenerated all
13 port entries byte-for-byte. The December 21 publication archives
predate this local repair.

## Remaining hardware verification

The user has tested Corneria, Sector Y, radio, score, shield changes,
additional rings, mission completion, route selection and pause/resume.
Sector Y's all-range radar and boss gauge were verified with live
captures. The following broader cases require further hands-on testing:
radar and boss bars in additional stages, Aquas and Landmaster indicators,
mission retry/game over and the ending, MSAA and resolution multipliers,
long-running gameplay performance at various interpolation rates, display
lease loss, and repeated Steam shutdowns after a full mission. The
renderer clear and readback paths use a fixed independent single-sample
HUD framebuffer, and the primary reset opcode is aware of MSAA. Actual
coverage of each graphics option is still pending. The native Steam
shortcut has been tested; no compatibility layer or system modifications
were used. Keep the isolated development and asset files separate from
other installed ports.
