# NoContent — Linux port / legacy compatibility

Linux-порт собран и запущен: меню, Lua, физика, Legacy и Modern. На Linux проверен кадр 1280×720. Проверка физического Pentium/GTX 550 Ti остаётся после получения характеристик ПК.

## Audit (2026-10-20)

Baseline: C++17, Doriax native X11/GLX Linux backend, bundled Jolt, Lua 5.4.7,
miniz, JSON, stb, miniaudio. No separate Physics & Materials Lib found: physical
materials and contact routing are implemented in NoContent and Jolt.

| Area | Finding / required change |
|---|---|
| Build | Core links Winsock/BCrypt unconditionally; game hook links Win32 GUI/DXGI. Add Linux build and presets, conditional libraries. |
| Window/input | Doriax already has X11/GLX, mouse capture, keyboard/gamepad and fullscreen. Reuse it. Current shaders/context require OpenGL 4.1, not compute. |
| Launcher | Win32-only native menu. Add GTK3 implementation with session/mod/settings dialogs and persistent menu. |
| Session lifecycle | DPI, exclusive file locks, child launch and fullscreen display switch use Win32. Isolate OS operations, use POSIX locks/processes on Linux. |
| Paths/saves | NC_USERDATA exists; add XDG data path and executable resolution. Keep directory/ZIP Lua VFS and validated JSON saves. |
| Minecraft bridge | Windows socket, randomness, private ACL and process launcher. Port to POSIX sockets, secure random, mode 0600 and argv-based launch; preserve IPC contracts. Java/Minecraft requirements remain separate from the base game. |
| GL tools | Profiler/capture include Windows headers and WGL. Use GLX loading and actual drawable size; no DXGI VRAM metric on Linux. |
| GPU | Probe real GL features/limits/formats. Legacy lighting must skip GI transport/filter and use bounded shadows/lights. |
| GI | Software BVH/probes on a CPU worker, GPU sampling + fragment filter. Does NOT require compute. GI Off currently allocates a small initialized atlas; keep bindings initialized. |
| CPU/Jolt | Bundled Jolt has SSE2 fallback. Disable optional SSE4/AVX/F16C/FMA/LZCNT/TZCNT for baseline Linux builds; no native CPU tuning. Check compile flags as well as options. |
| Threads | Jolt currently uses logical cores minus one; cap legacy pool and preserve the fixed 1/60 s physics step. |
| Dependencies | All source dependencies present. Linux system dependencies: C/C++ toolchain, CMake, X11, GL, GTK3 development packages. Vulkan optional. |

## Earlier performance numbers

`docs/evidence/world-gi/smooth-dynamic/summary.json`: 4669 total frames,
medium GI, dynamic scene, room 16 m. The CSV has 4669 total frames over 14.0024 s; the reported means use 1962 rows after the first 8 s of warm-up. **GPU mean 1.893577 ms**, **frame mean
3.123250 ms**, 320.18 FPS. `local_video_bytes=301731840` is process local
**video memory**, not RAM (DXGI). GI atlas 245760 bytes. This is a Windows
modern-machine capture. A reproducible 200 MB process-RAM measurement has not
been located; neither number certifies Pentium/GTX550Ti or Linux performance.

## Validation constraints

Host is Windows; WSL has no installed runtime. A disposable QEMU Linux lab was used outside the source and portable Windows distribution. Physical
Pentium model, RAM and GTX550Ti driver/context must still be measured on the
target machine. Emulation/software Mesa checks cannot certify its FPS or VRAM.

The supplied specification stops at the heading `Milestone 7 — Lua & C`.
No missing requirements have been invented. Existing Lua/mod contracts remain
part of regression testing.

## References

- [NVIDIA 390.157 supported chips](https://download.nvidia.com/XFree86/Linux-x86_64/390.157/README/supportedchips.html)
- [Jolt build options and SIMD](https://jrouwe.github.io/JoltPhysicsDocs/5.1.0/md__build__r_e_a_d_m_e.html)
- [QEMU Windows distributions](https://www.qemu.org/download/)

## Implemented

- Native Linux CMake game target, Debug/Release/Legacy presets and a separate
  Runtime installation component. X11/GLX backend, GTK3 launcher, OpenGL only.
- SSE2/x86-64-v1 flags applied before all source dependencies. Optional Jolt
  SSE4/AVX/FMA/F16C/LZCNT/TZCNT and Box2D AVX2 paths disabled; Release stays O3.
- Jolt uses zero auxiliary workers on two logical CPUs, at most four on larger
  CPUs. The main thread participates in jobs. Simulation remains 1/60 s.
  Resource loading retains at least one auxiliary worker to avoid deadlocks.
- GTK dialogs fit the monitor work area (including 720p desktops), with scrollable content.
  Session creation, custom/mod worlds, session editing, autosave choices,
  previews, mod profiles and validated mod options, settings and pause actions.
  Main menu stays in its own process. Language changes refresh main buttons.
- XDG saves/logs, POSIX session locks and process launch. Lua folder/ZIP loading,
  event API, authority checks, saves and gameplay are retained.
- POSIX Minecraft IPC with cryptographic random tokens, private endpoint files,
  bounds/authentication/reconnect checks and direct argv-based launcher spawning.
- GL capability/extension/limit and framebuffer probes after context creation.
  Linux Sokol overlay uses TexImage instead of SDK-header-based GL4.2 storage;
  compute, texture views and base-instance paths are excluded in the GL4.1 build.
- Legacy: GI/filter Off, initialized 1x1 RGBA8 binding, no GI worker or G-buffer,
  512px ceiling shadows, no dynamic point-light shadows, two mod lights, 64m far
  clip, 512px concrete texture. Direct light plus a small approximate ambient.
- Modern retains CPU world-space BVH/probe GI and optional GPU fragment filter.
  The algorithm was not replaced by screen-space GI.
- Linux fullscreen uses a fixed world-render resolution with a full-window blit;
  it does not write a render size into the native fullscreen window dimensions.
- GL procedure/context/drawable access isolated from Xlib macros. Screenshot
  checks run after rendering and reject empty frames and GL errors.
- System HarfBuzz is shared with GTK/Pango on Linux. Windows retains its existing
  dependencies. Linux uses installed DejaVu fonts with embedded font fallback.
- Original Doriax checkout remains byte-identical: 1709 baseline files checked.
  All engine adaptation is generated in the build directory.

## Actual validation

Environment: Linux 6.12 guest, Ubuntu 22.04 userland/glibc 2.35, Xvfb,
Mesa llvmpipe 23.2.1. QEMU CPU explicitly disables SSE3/SSSE3/SSE4/AVX/AVX2;
two guest logical CPUs are online. This validates instruction compatibility,
not the speed of a physical Pentium or an NVIDIA driver.

The full native CMake project was configured with GCC 11/CMake 3.22.1.
To avoid compiling the whole engine under CPU emulation, its generated compile
commands were executed with Zig/Clang targeting x86_64-linux-gnu.2.35 on Windows,
using Ubuntu headers. Final game linking used GNU ld/GCC inside Ubuntu.
All game/engine/Jolt objects were rebuilt from source with the baseline flags.
This artifact statically includes LLVM libc++/libc++abi/libunwind; a normal
native GCC source build instead uses the distro C++ runtime. It is an ELF Linux
application, not Wine and not a collection of Windows DLLs.

| Check | Result |
|---|---|
| Linux core/mods/events/sessions/presentation/GI/GI Lua/Minecraft/Jolt | 10/10 CTest targets pass |
| Jolt gravity/contact/impulse/fixed constraint, 0 and 1 auxiliary worker | Pass on SSE2 guest |
| Actual game physics/controller preflight and contact routing | Pass; the longer 150-frame software-render run was time limited |
| Actual GTK create/cancel/edit/list/mod profile/options/settings persistence | Pass; dialog PNGs reviewed |
| OpenGL 4.1 Legacy GI Off, materials, ordinary shadow allocation, nonempty readback | Pass at 1280x720; PNG reviewed |
| OpenGL 4.1 Modern GI Low with compute disabled, nonempty readback | Pass |
| Windows OpenGL and Vulkan Release build + CTest | 10/10 each |
| Windows actual physics/events/Legacy and Modern world-GI checks | Pass; see retained logs |
| Native Linux Debug and Release presets | Configuration passes; shipped ELF is Release/Legacy |
| Packaged game relocated with the entire source directory hidden, lighting fixtures/shadows | Pass |
| Compile flag audit | 427/427 source units carry the SSE2 baseline; no positive forbidden flags |
| Physical Pentium / GTX550Ti / driver / FPS / VRAM / RAM | Not yet tested; exact CPU/RAM/distro pending from user |

Evidence: `docs/evidence/linux/`. Mesa checks are functional smoke checks,
not a Linux GPU performance benchmark. Small render-only checks use 128x72 to
bound software rendering in CPU emulation. The 1280x720 Legacy run also completed successfully with 921600/921600 visible
pixels and a reviewed room PNG; never infer a target-hardware FPS from either.

## Remaining target-machine acceptance

1. Obtain the exact Pentium model, RAM, distro/kernel and GL driver report with
   `diagnose.sh`. No AVX/SSE4 extension is assumed.
2. Run the packaged menu, create/reopen a session, move/jump/crouch, use mods and
   pause/exit/relaunch on the physical desktop, including fullscreen/windowed.
3. Test 1280x720 Legacy with representative objects and shadows, measure real
   frame time, process RSS and available VRAM. Compare GI Off/Modern only if the
   target can afford Modern. No target FPS or 200MB RAM claim has been certified.
4. The shipped check binary targets glibc 2.35+. An older distro needs a native
   build or an artifact built against its older baseline; a Windows Java runtime
   cannot be reused. Linux winterF/Prism/Java21 is a separate integration check.

The earlier GTK screenshot attempt failed inside gdk_pixbuf_get_from_window;
widget-to-image drawing avoids that backend bug. A fixed solver-call-count GI
unit check was made independent of the scheduler's wall-time budget, and the
chunk smoke check now measures its own visible fixture baseline instead of
assuming that other active mods have no entities.


## Distribution

`C:\NoContent-Linux` contains only the Linux game, assets, Lua mods, launcher,
diagnostic script, instructions and dependency notices. The ready directory is
approximately 27.1 MB (decimal), excluding Linux system libraries. The tar.gz
archive preserves executable modes. No Windows DLL/EXE, compiler, PDB, object
files, Java runtime or build cache is included. Windows Release binaries were
rebuilt and tested in `C:\NoContent-build`; the user's pre-existing Windows
portable distribution was not replaced.
