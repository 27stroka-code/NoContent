# Linux port evidence — 2026-10-20

Final functional checks from the disposable SSE2-only, two-CPU Linux lab.
`linux-ctest-shipping.log`: all ten CTest targets pass.
`linux-render-720.png`: actual 1280x720 Legacy room.
`linux-package-shadows.png`: relocated package with sources hidden and physical
lighting fixtures; cube/pillar/plate shadow rendering.
`gtk-*.png`: real GTK dialogs, including the Legacy settings and mod options.
`linux-legacy-back.json` / `linux-modern-back.json`: live OpenGL 4.1 capabilities
and selected lighting policies, compute disabled.
`compile-baseline-audit.json`: 427 native generated compile commands audited.
`engine-integrity.json`: 1709 original engine files remain unchanged.

The Windows CTest/gameplay/World GI logs are independent regression checks.
Earlier 1.89ms GPU timestamps are discussed in LINUX_PORT_STATUS.md and are not
Linux or GTX550Ti measurements. Software Mesa/QEMU timing is not target-machine
performance evidence. The physical Pentium/RAM/distro/driver are still pending.
