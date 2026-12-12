# Original HUD sprite import — 2026-10-17

The installed game was opened read-only. Source bundle:
`C:/Program Files (x86)/Steam/steamapps/common/ULTRAKILL/ULTRAKILL_Data/StreamingAssets/aa/StandaloneWindows64/assets_assets_assets/textures.bundle`.

`tools/inspect_ultrakill_hud.py` exports matching Sprite objects outside Steam to
`C:/NoContent-backups/ultrakill-hud-originals-20261017`. The inventory records sprite
names, PathIDs and CAB names. Original exports remain unchanged there.

The live mod now uses SingleRevolver, Shotgun, Railcannon,
lightningboltbigvector and ArmFeedbacker instead of hand-authored SVG substitutes.
`tools/import_ultrakill_hud.py` preserves source alpha masks and their edge
antialiasing, normalizing RGB to white for NoContent's multiplicative UI tint.
The exported originals use black RGB and cannot be displayed correctly merely by
applying a cyan multiplication tint. Weapon aspect ratios are preserved.
`hud-original-sprites.json` records source hashes and runtime filenames.

Animation distinction: these are individual sprites, not animated sprite sheets.
WeaponHUD.UpdateImage changes weapon sprites and variation colors in code;
HudController.UpdateFistIcon switches the arm sprites. HUDPos manages left/right
layout preferences rather than a playback timeline. Unity scripts/prefabs cannot
be executed by NoContent's Lua runtime. Existing Lua-driven rail fill, opacity,
weapon switching, health and stamina updates remain in use; no Unity animation
clip is claimed to have been imported. The requested 10-second recharge differs
from the original game's researched timing and remains intentionally unchanged.

Limits: panel geometry, text placement and rank layout still use the existing
NoContent adaptation. This change does not claim a complete original Unity HUD
renderer or a frame-identical recreation of its perspective and material glow.

Original ULTRAKILL and installed Doriax sources are not modified. Game-state or
movement code is not changed by this import.
