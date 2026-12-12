# Materials Lib — выполненная проверка

28.10.2026. Проверены реальные Release-сборки NoContent в OpenGL и Vulkan.
API остаётся экспериментальным v0. Список файлов — `IMPLEMENTATION.md`,
контракт — `../../MATERIALS_LIB.md`.

| Проверка | Фактический результат |
|---|---|
| MSVC / CMake Release OpenGL | Успешная сборка |
| MSVC / CMake Release Vulkan | Успешная сборка |
| Полный CTest OpenGL, финальный последовательный прогон | 29/29 PASS, 31.33 s |
| Полный CTest Vulkan | 29/29 PASS, 26.86 s |
| Native Materials Lib GL, мод-папка | PASS |
| Native Materials Lib Vulkan, мод-папка | PASS |
| Native Materials Lib GL, ZIP с текстурами | PASS |
| Native Materials Lib Vulkan, ZIP с текстурами | PASS |
| Native Materials Lib GL, runtime Surface SDK | PASS |
| Native Materials Lib Vulkan, runtime Surface SDK | PASS |
| Прежний native Lighting/Surface SDK GL active | PASS, включая Q editor и сохранённые лампы |
| Прежний native Lighting/Surface SDK Vulkan active | PASS, включая Q editor и сохранённые лампы |
| Компилятор Surface SDK | 164 GL/SPIR-V варианта, детерминизм, last-good после ошибки и запрет traversal PASS |
| Дополнительные PBR/depth/G-buffer варианты | 140 SDAT для двух бэкендов, GLSL/SPIR-V validation PASS |

Native-тесты запускали собственные скрытые процессы игры и собственные
сохранения под `C:/NoContent-build/materials-native`, без пользовательских
сессий. OpenGL framebuffer сохранён как `materials.png` и просмотрен.
Vulkan подтверждён настоящими GPU shader objects и параметрами сцены;
снимок рабочего стола Vulkan не снимался, визуальная идентичность по пикселям
не заявляется.

## Что проверяет новый headless test

Регистрация и чтение Lua; все шесть базовых материалов; копирование полученной
таблицы; namespace/ownership; отсутствие capability; неверные аргументы,
типы, NaN, диапазоны и пути; assignment; независимость физики и roughness;
обновление плотности; sparse overrides без утечки на другой объект; сохранение
ID и overrides в session.json; restore без определения с fallback; clear к
префабу; удаление владельца и оставшийся чужой объект; безопасный старый
снимок после unload; комбинирование контактов; лимит реестра.

## Что проверяет новый native test

Настоящий Lua-мод создаёт шесть объектов. Проверяются эффективная масса через
inverse mass Jolt, реальные friction/restitution, сохранение BodyID и скорости
при обновлении, PBR/linear color/emission/opacity/face culling, загрузка PNG из
папки/ZIP, созданные GPU shaders. WorldSceneCapture получает ту же поверхность
и отмечает materialChanged без geometryChanged.

В работающей сцене один и тот же объект переключается между normal-map PBR,
alpha mask и blend/glass, затем возвращается к исходному материалу. Для каждого
этапа дожидаемся последующих кадров и проверяем созданный GPU shader. Optional
SDK без нужного семейства выбирает PBR. В конце проверяются неизвестный ID,
clear и удаление определений владельца.

## Замечания к результатам

Один промежуточный параллельный OpenGL CTest-прогон завершил прежний
`nc_core_contract` ошибкой `Lua argument validation and authority`; подробный
Lua error этим старым тестом не печатается. Отдельный повтор и полный финальный
последовательный прогон прошли. Причина не подтверждена; лимиты Lua не
ослаблялись и тесты не отключались. Исходный лог сохранён для прозрачности.

В процессе native QA были обнаружены и исправлены недостающие normal/alpha
PBR и masked-depth варианты, а также выбор fallback у runtime SDK. Финальные
шесть native прогонов выполнены после этих исправлений.

Нормальная диагностика текущего GI transport: `normal_map_geometric_fallback`
и `alpha_transport_unavailable`. Это задокументированные ограничения, а не
заявление о полном GI через стекло. Разрушение, рефракция и тепловая симуляция
не реализованы библиотекой.

## Воспроизведение

```powershell
ctest --test-dir C:/NoContent-build/gl -C Release --output-on-failure --parallel 1
ctest --test-dir C:/NoContent-build/vk -C Release --output-on-failure --parallel 1
python C:/NoContent/tools/test_materials_native.py --backend gl
python C:/NoContent/tools/test_materials_native.py --backend vk --zip
python C:/NoContent/tools/test_materials_native.py --backend vk --sdk
python C:/NoContent/tools/test_shader_sdk.py --sdk C:/VulkanSDK/1.4.357.0/Bin
```

Логи и OpenGL-снимок рядом с этим документом. Установка фиксируется отдельно
в `installation.json`: hashes обеих сборок, список файлов и путь резервной
копии. Демонстрационный мод не включается автоматически в сессии игрока.
