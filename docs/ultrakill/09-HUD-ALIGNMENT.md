# HUD alignment — 2026-10-17

Removed the mismatched perspective slants from the background, health and
stamina shapes and the HP text. The original weapon sprites are unchanged.
Main weapon and rail panels share a top and bottom edge. Health/stamina and
Feedbacker panels share a separate bottom row. Spacing is four logical units
between panels; the three stamina segments have equal widths and level edges.
Weapon icons preserve aspect ratio and share the center of the weapon panel.

Reproducible layout: `tools/align_ultrakill_hud.py`.
Backup: `C:/NoContent-backups/ultrakill-hud-aligned-20261017`.
Inspected native capture: `docs/evidence/ultrakill-hud-aligned-20261017/piercer.png`.
Portable OpenGL and Vulkan ULTRAKILL checks passed with isolated user data;
both error logs are clean. Updated portable files and manifest-based clean ZIP.
No gameplay or engine code changes.
