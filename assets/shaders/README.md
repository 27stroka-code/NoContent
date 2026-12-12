# Шейдеры Doriax

17 октября 2026: lit/shadow/depth варианты перегенерированы для обоих backend. Добавлены mesh:Uv1,Puc,Nor,Vc4 и mesh:Puc,Nor,Vc4 для освещения без теней (контрольная QA-сцена). Дальность/мощность/угол света и bias адаптируются в NoContent к размеру комнаты; см. docs/ROOM_LIGHTING.md.

Сгенерированы локальным `C:/Doriax/doriax-editor-cmd.exe` для OpenGL (glsl410) и Vulkan (spirv10).
Освещённая комната использует mesh:Uv1,Puc,Shw,Nor,Vc4; нетекстурированные освещённые объекты — mesh:Puc,Shw,Nor,Vc4; карта теней — depth. Unlit-варианты mesh:Ult,Vc4 и mesh:Ult,Uv1,Vc4 сохранены для светящейся панели и других материалов. UI:Vc4/UI:Tex,Vc4 — интерфейс, UI:Ftx — текст.

Команда воспроизведения находится в docs/BUILD.md. Нельзя заменять .sdat обычным .spv: Doriax хранит собственный сериализованный shader descriptor.

World GI: четыре lit-варианта дополнены atlas sampling общим GL/Vulkan кодом `world-gi/sample.glsl`. `tools/build_world_gi.py` сохраняет исходный reflection/SDAT v1, добавляет свободные texture/sampler/uniform slots, компилирует и проверяет SPIR-V. `tools/dev.ps1 -Action shaders` выполняет этот этап автоматически. Исходные файлы Doriax не изменяются. См. docs/WORLD_GI.md.
