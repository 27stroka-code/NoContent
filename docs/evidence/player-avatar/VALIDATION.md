# Player avatar — 27.10.2026

Проверена окончательная геометрия с наклонными основаниями рук (±24°).
Размеры и анимация: [PLAYER_AVATAR.md](../../PLAYER_AVATAR.md).

- Release OpenGL и Vulkan успешно собраны.
- CTest: 27/27 на каждой сборке. Изменение последней геометрии рук затрагивает
  только renderer; native проверки ниже выполнены после этого изменения.
- Native GL: idle, walk, sprint, down, crouch, crouch_down; сохранены реальные
  framebuffer PNG. Внешний ракурс существует только в явно включённом QA.
- Native Vulkan: дневная карта idle и закрытая комната crouch. Реальные shader
  resources и `WorldView::ready()` проверены; скрытый Vulkan запуск без desktop
  screenshot, поэтому визуальная проверка Vulkan снимка не заявляется.
- Native контракт: 4 замкнутые пирамиды, outward winding/flat normals, обычное
  освещение/cast shadows, все вершины-узлы совпадают, камера в центре головы,
  наклон оснований, пропорция ширины рук 2/3, standing clearance 0,80 м,
  crouch clearance 0,00 м и отсутствие проникновения при разных фазах,
  больший размах бега, маски left/right viewmodel. Дополнительных bodies нет.
- Native GL physics smoke и sandbox smoke: PASS.
- Native Vulkan physics smoke: все Jolt проверки прошли; первый общий smoke
  не успел получить scene-ready при GI/TAA и загрузке всех модов. Повтор с
  изолированными настройками 1280×720, GI/TAA off прошёл. Сохранены оба лога.

Тестовые userdata и сессии изолированы в
`C:/NoContent-build/player-avatar-native/`. Сохранения игрока не открывались.
В runtime нет принудительного внешнего ракурса, тестовой позы или нового
управления: используются существующие камера, input, controller и viewmodel slots.

Изменены/созданы:

- `src/doriax/PlayerAvatar.h`, `PlayerAvatar.cpp`
- `src/doriax/WorldView.h`, `WorldView.cpp`
- `src/server/WorldMetrics.h`
- `src/tests/PlayerAvatarChecks.h`, `PlayerAvatarChecks.cpp`, `PhysicsChecks.cpp`
- `src/main.cpp`, `ProjectBuild.cmake`
- `tools/test_player_avatar_native.py`
- `docs/PLAYER_AVATAR.md`, этот каталог evidence

Doriax engine и существующие пользовательские моды не изменены.
