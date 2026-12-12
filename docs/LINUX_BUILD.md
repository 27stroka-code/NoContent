# Linux x86-64

## Build

Source dependencies are the existing Doriax checkout, Lua 5.4.7, Jolt, miniz,
stb, Box2D, HarfBuzz and SheenBidi. No additional physics library was found.
The installed engine is not edited: guarded generated overlays live in the
build directory, as with the existing World GI renderer hook.

For Debian/Ubuntu development packages:

```sh
sudo apt-get install build-essential cmake ninja-build pkg-config \
  libx11-dev libxi-dev libxcursor-dev libgl1-mesa-dev libgtk-3-dev \
  libharfbuzz-dev librsvg2-common fonts-dejavu-core xdg-utils
export DORIAX_ROOT=/absolute/path/to/Doriax/engine
cmake --preset linux-legacy
cmake --build --preset linux-legacy
ctest --preset linux-legacy
```

Other configurations: `linux-debug`, `linux-release`. All Linux configurations
use x86-64-v1/SSE2, including all bundled source dependencies; Legacy additionally
chooses cheaper graphics defaults. No AVX dispatcher is needed. Normal Release
optimization remains enabled. CPU-specific optional Jolt and Box2D AVX2 settings
are disabled before their CMake subdirectories run.

Headless contracts without desktop dependencies:

```sh
cmake -S . -B ../NoContent-linux-core -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build ../NoContent-linux-core --parallel 2
ctest --test-dir ../NoContent-linux-core --output-on-failure
```

## Runtime

Use an X11 desktop or working XWayland, GTK3 and an OpenGL 4.1 **core** driver.
The existing Doriax GLX backend and GLSL410 shaders are reused. GL compute and
Vulkan are not required. This initial Linux distribution builds OpenGL only;
a saved Vulkan preference falls back to OpenGL rather than restarting in a loop.
No Windows DLL, Java EXE or proprietary Windows font is part of the package.

```sh
cmake --install ../NoContent-linux-build/linux-legacy --component Runtime --prefix ../NoContent-Linux
cd ../NoContent-Linux
./NoContent.sh
```

The native GTK menu remains open while the game runs in a child process. It
creates/edits sessions, selects folder/ZIP mods and their options, opens the mods
folder, lists previews, changes settings, and supports pause/resume/menu/exit.
Steam Workshop remains unavailable. Linux uses DejaVu HUD fonts when installed, with Doriax's embedded fallback.

User data: `$NC_USERDATA` override, otherwise `$XDG_DATA_HOME/NoContent`, otherwise
`$HOME/.local/share/NoContent`. Settings and existing session format remain v1;
older files without `graphics_preset` load as Auto. Session locks use `flock` and
are released by process exit even after a crash. Launcher/game logs use the user
data `logs/` directory. Folder assets remain relative to the executable/package.

The Minecraft bridge has a POSIX transport and owner-only 0600 endpoint file;
it still needs a separate compatible **Linux Java 21 + Prism/MultiMC** runtime
and the matching client adapter. Windows Java and Prism files are not portable.
Base-game CPU/GPU compatibility does not certify the full winterF modpack.

## Lighting modes

- **Modern** retains the real CPU BVH/probe World GI and optional GPU fragment
  filtering. It does not rely on compute shaders.
- **Legacy / Potato PC** uses ordinary direct lighting plus a small explicitly
  approximate ambient term, 512px ceiling shadows, no dynamic point-light shadow
  atlases, up to two mod lights, reduced concrete texture and 64m far clip.
  Selecting this preset sets 1280x720 and GI/filter Off. Physics, Lua and gameplay
  remain enabled.
- **GI Off** has initialized 1x1 RGBA8 fallback bindings, no transport worker,
  no probe uploads and no filter/G-buffer passes. Direct lighting, materials and
  shadows remain active. Legacy ambient is not presented as World GI.

`--legacy` forces the safe path; `--modern` permits testing supported settings in
a Legacy-default binary. Auto uses CPU worker budget and actual texture/uniform/framebuffer limits,
float sampling and reported VRAM where available; no GPU-name blacklist.
Capabilities include an actual RGBA8 + depth framebuffer completeness test.
The GPU extension list and selected policy are written to
`logs/graphics-capabilities.json` under the user-data directory on Linux (beside
the executable on Windows). Unsupported contexts produce a diagnostic.

The original NVIDIA 390.157 supported-chip list includes GTX550Ti. This does not
certify a particular current distribution/kernel installation: use the target's
actual driver and `glxinfo -B`, not a guessed capability based on its name.
[NVIDIA support list](https://download.nvidia.com/XFree86/Linux-x86_64/390.157/README/supportedchips.html).

## Target-machine acceptance

```sh
sh tools/linux/diagnose.sh
./NoContent --legacy --physics-smoke --events-smoke --graphics-capture
./NoContent --legacy --gi-smoke --gi off
./NoContent --modern --gi-smoke --gi low
```

Use 1280x720 for comparisons, record the exact CPU/RAM/driver, resolution,
mods, scene, VSync and GI setting. Do not equate GPU timestamps with wall-frame
time or video-memory counters with RSS. Linux VRAM process usage is currently
unavailable (report null; legacy CSV value 0 means unavailable).

The shipped evidence and outstanding limitations are in
[`LINUX_PORT_STATUS.md`](../LINUX_PORT_STATUS.md).

## Packaged artifact

The current test artifact is `C:\NoContent-Linux` / `NoContent-Linux-x86_64.tar.gz`.
It targets glibc 2.35+ and uses distro GTK3/HarfBuzz/GL/X11. It was configured
natively and compiled with the documented baseline Clang cross workflow, then
linked and executed inside Linux. See the status document for exact coverage
and limitations; the real GTX550Ti has not been benchmarked.

`--render-smoke` waits for actual GPU resources, reads a completed frame, rejects
a blank image or GL errors, and exits. `NC_TEST_SIZE=128x72` is a diagnostic-only
small-image override accepted with that flag; normal gameplay settings retain
their ordinary minimum. It does not claim to exercise the full gameplay smoke.
