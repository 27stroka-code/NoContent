NoContent — Linux x86-64 / Legacy

Запуск: распакуйте папку, затем выполните ./NoContent.sh
Если распаковщик потерял разрешения: chmod +x NoContent NoContent.sh diagnose.sh
Для старого ПК: ./NoContent.sh --legacy

Проверочная сборка рассчитана на glibc 2.35 или новее (Ubuntu 22.04 и совместимые).
Нужны X11/XWayland, GTK3, HarfBuzz и драйвер с OpenGL 4.1 core.
Vulkan, compute shaders, AVX и SSE4 не требуются.
Для Debian/Ubuntu: libgtk-3-0 libharfbuzz0b libgl1 libx11-6 libxi6
libxcursor1 librsvg2-common fonts-dejavu-core xdg-utils.
Для звука нужен обычный звуковой стек Linux (в Ubuntu — libasound2).
Драйвер NVIDIA устанавливается средствами вашего дистрибутива.

Legacy / Potato PC: прямой свет, тени 512px, GI/фильтрация отключены,
до двух источников света модов и дальность 64 м. Моды и физика работают.
Modern сохраняет World GI, но может быть слишком дорогим для старого ПК.

Сохранения и логи: ~/.local/share/NoContent (либо XDG_DATA_HOME/NoContent).
Папка mods содержит обычные Lua-моды. Поддерживаются также ZIP-пакеты.
Minecraft bridge отдельно требует Linux Java 21, Prism/MultiMC и адаптер;
Windows Java/Prism в этот комплект не входят.

Сбор характеристик: ./diagnose.sh
Минимальная графическая проверка: ./NoContent --legacy --render-smoke
Полная проверка: ./NoContent --legacy --physics-smoke --events-smoke --graphics-capture

Это проверяемый Linux-порт, а не подтверждение FPS на Pentium/GTX 550 Ti.
Проверка на физическом целевом компьютере остаётся отдельным этапом.
Подробности реализации и результаты: docs/LINUX_PORT_STATUS.md.
