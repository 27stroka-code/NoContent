# Camera bank replaces translation — 2026-10-17

Supersedes 11-CAMERA-STRAFE-OFFSET.md following the user's correction.
ULTRAKILL A/D now bank the view left/right by 4.5 degrees. Holding W together
with A/D reduces the bank to 3 degrees. Eye position no longer gets a 20 cm
offset. Aim direction and the player's Jolt body remain unchanged.

The world camera up vector rotates about the viewing direction. The separate
weapon camera receives the same bank; HUD remains level. Existing bob is
preserved. Exponential smoothing remains 22/second for transitions and return.
W alone, opposing lateral keys, cursor mode and leaving ULTRAKILL level the view.
Player restore resets bank. No installed engine or original game changes.

Native checks cover signed 4.5/3-degree angles, actual camera up vectors,
matching weapon camera bank, unchanged eye/aim/body, centering, mode gating
and frame-rate independent response. Backup:
C:/NoContent-backups/camera-roll-20261017.

18.10.2026: боковой наклон A/D уменьшен до 4,5°. Наклон при W+A/D остаётся 3°, плавность сохранена.
