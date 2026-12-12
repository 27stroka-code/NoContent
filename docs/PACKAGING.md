# Переносимая сборка, 15 октября 2026

Готовая папка: `C:/NoContent-Portable/NoContent`. Запуск — NoContent.exe (OpenGL). Vulkan executable — renderers/vulkan/NoContent.exe; выбор через Settings. Архив рядом: NoContent.zip.

Размер чистого комплекта: **16 088 419 байт / 15.34 МиБ / 16.09 МБ**. ZIP: **8 510 881 байт / 8.12 МиБ**. Размер включает оба Release executable (~5.7 МиБ каждый), общие ресурсы (~2.74 МиБ), все девять модов, совместимый Lua bootstrap, документацию, лицензии и диагностическую утилиту. Исходников, .lib/.pdb, SDK/компилятора, кэша, тестовых executable, старых вариантов бетона и QA-изображений нет.

Пользовательские сохранения/настройки остаются в %LOCALAPPDATA%/NoContent и не входят в размер. Существующие сессии доступны из комплекта. Для переноса прогресса на другой ПК нужно перенести эту папку отдельно. Windows x64 и подходящий GPU-драйвер обязательны; Vulkan loader vulkan-1.dll поставляется драйвером, SDK не нужен.

## Переносимость

Маркер nocontent.portable задаёт корень данных. main.cpp берёт моды из общей папки комплекта и устанавливает рабочий каталог для общих assets/lua независимо от каталога запуска. backendExecutable ищет соседний renderer внутри комплекта. Без маркера сохраняются прежние пути разработки. Логи каждого executable остаются рядом с ним. Все физические обходы особенностей движка, Lua quotas, protected trampoline и очистка ресурсов сохранены.

dumpbin /dependents подтвердил статический C++ runtime: нет MSVCP/VCRUNTIME/debug DLL. OpenGL использует системный OPENGL32.dll, Vulkan — драйверный vulkan-1.dll; остальные импорты — библиотеки Windows. Другая машина не проверялась.

## Проверки

- Пять ctest прошли в обеих Release-конфигурациях: evidence/portable-release-{gl,vk}-contracts.log.
- Точная копия комплекта запускалась из другого каталога `QA relocated/NoContent` с пробелом, рабочий каталог запуска был TEMP. В каждом renderer прошли launcher (менеджер/настройки/повторные реальные запуски с сохранением открытого меню), Physics, Events и все семь Sandbox-комбинаций на настоящем Jolt. Изолированная NC_USERDATA не меняла пользовательские сессии. Evidence: portable-release-relocated-check.log, portable-release-{gl,vk}-sandbox.log, portable-release-mod-manager.png.
- Каждый файл чистого комплекта сверен с SHA256-манифестом. Каждый файл ZIP прочитан и сверен с оригиналом. Тестовая копия вынесена в C:/NoContent-backups/portable-release-QA-20261015, в готовой папке её нет.

ZIP SHA256: CD4BC38F30D08EF466BE0CC90A777AE6A13D401BE7ECEB4F846D8060EE5A08B8.

## Повторная упаковка

Собрать оба backend: tools/dev.ps1 -Action build -Backend gl -Config Release (затем vk). Запустить tools/package.ps1 -Destination <новая папка>. Скрипт отказывается перезаписывать существующую папку. Проверить копию через tools/Check.ps1 -Full; короткая проверка доступна файлом «Проверить игру.cmd». SHA256/размер каждого исходного файла записан в tools/package-manifest.csv; сам манифест не хеширует себя. Логи и новые пользовательские моды после запуска увеличивают размер установки.

Текущий комплект включает играбельный ULTRAKILL Sandbox Arena; инструкция — mods/ultrakill/README.md, API — tools/GAMEPLAY_EXTENSIONS.md. Отдельный архив мода рядом с NoContent.zip, не нужно устанавливать поверх уже включённого bundled ultrakill. В Check.ps1 -Full теперь также --ultrakill-smoke. Свежая переносимая QA — evidence/ultrakill-portable-check.log; прежние ссылки выше исторические. Чистый комплект и QA вынесены в NoContent-backups/ultrakill-arena-clean-20261015 и ultrakill-arena-QA-20261015. Личные моды/логи существующей готовой папки сохранены, поэтому её текущий размер может быть больше чистого архива.

Текущая версия ULTRAKILL 1.1: собственные детальные view_mesh модели/руки, ui.meter/ui.effect, свет выстрела, искры, три wall jumps, без волн/врагов/двойного прыжка. Evidence ultrakill-v11-*. QA/clean текущего комплекта находятся в NoContent-backups/ultrakill-v11-QA-20261015 и ultrakill-v11-clean-20261015. Mod ZIP: 78 808 байт, SHA256 F5BCD56ACBBC439FD47357D76DEBCB22E5E3FCF68839C13970CB9067B470F689.

## 2026-10-15 — ULTRAKILL 1.2: supplied V1 arms, one-handed viewmodel, instrument HUD
Imported the actual forearm/palm/finger triangles from the user-provided Downloads/v1-ultrakill.zip glTF; source retained under art/v1-reference, untouched original archive. Runtime JSON meshes bake subdivided source texture samples into linear vertex colors. Full body and Python tooling are excluded from portable distribution. Right hand holds every gun; left hand appears briefly on T and retracts after 0.2s. Both clear on V/unload. Weapons now include additional chamber flutes, screws, rails, charge screens, barrel hardware and coil wiring. Walking viewmodel motion is independently vertical-dominant with speed gating.
HUD: shared bounded optional ui.meter style (sidearm/scatter/coil/segments/rank), code-authored cyan silhouettes on translucent bevelled plates, three stamina cells, weapon readiness; score panel appears when scoring. No invented health system. Texture paths must use asset://ui/, not assets/ui/ (checked in real rendered captures). No gameplay branch by mod id in renderer. Existing seven-argument API stays compatible; style validation covered by platform tests. Native test additionally verifies punch retraction, vertical motion, segment count and cleanup.
Release GL/VK five ctest + five gameplay smoke tests passed (ultrakill-v12-{gl,vk}-regression.log). Portable Full passed both renderers including launcher persistent-menu checks; final ZIP variant also passed actual ULTRAKILL smoke on both renderers after final finger pose adjustment. GL screenshots reviewed for all weapons, punch, fire, slide: docs/evidence/ultrakill-v12-*.png. No enemies/waves/doublejump; max3 wall jumps, sparks, muzzle lighting and N charge detonation retained.
Ready C:/NoContent-Portable/NoContent updated preserving unrelated mods/logs/saves. All manifest files match clean source and every ZIP entry checked byte-for-byte. Clean package 20,382,872 bytes (19.44 MiB); NoContent.zip 8,977,648 bytes, SHA256 CEAA3876067BFEB323FA98A0E416FE0E616967839EF7E52AD98B70385B1E6F1F. ULTRAKILL-mod.zip 507,030 bytes, SHA256 0FB3948DAC43BEB62399B565884E68DCB9585CC5916633101C5CF98640690556. Backups: before-ultrakill-v12-20261015; QA and clean: ultrakill-v12-{QA,clean}-20261015. The separate ZIP needs the updated engine/HUD assets; bundled copy is already installed.
