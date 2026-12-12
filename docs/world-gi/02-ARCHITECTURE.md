# Выбор архитектуры

| Подход | Качество / динамика | Нагрузка / память | Совместимость и сложность |
|---|---|---|---|
| GPU DDGI + аппаратный RT | Хорошая видимость, динамические сцены | Компактные пробы, нужен RT acceleration structure | GL 4.1 не подходит; не общий базовый путь |
| Voxel GI | Динамика возможна; тонкие стены и детали требуют высокой плотности | Память растёт кубически, voxelization/mips | Большое расширение renderer, compute недоступен на baseline |
| Полная software BVH path tracing каждого пикселя | Хорошая геометрическая точность, шум | Слишком дорого для слабых CPU и 1080p | Общая математика, но непригодный базовый realtime режим |
| **Пробы + software triangle BVH** | Off-screen diffuse transport, color bleed, dynamic snapshots | Фоновый CPU transport; небольшой GPU atlas; ограниченная пространственная детализация | **Выбрано**: общий GL/VK shader, без RT/compute, возможен будущий GPU tracer |

Это собственная probe GI, вдохновлённая DDGI, а не интеграция NVIDIA SDK. Основы: [JCGT DDGI paper](https://jcgt.org/published/0008/02/01/paper-lowres.pdf), [visibility sampling reference](https://github.com/NVIDIAGameWorks/RTXGI-DDGI/blob/main/rtxgi-sdk/shaders/ddgi/Irradiance.hlsl). Дистанционные моменты уменьшают протекание, но не обеспечивают точную видимость между каждой парой точек.

Поток данных: world visual meshes/materials/lights → immutable snapshot → фоновый BVH → адаптивные probe jobs → irradiance SH + directional distance moments → RGBA32F atlas → visibility-weighted trilinear interpolation → diffuse PBR. Камера влияет только на приоритет обновления, не на существование отражающей геометрии. Масштаб — метры, Y вверх; transform берётся из фактической формы.

Одна проба хранит SH2 (9 RGB), 8×8 octahedral distance moments, position/validity. Lambert convolution производится при накоплении; shader умножает irradiance на diffuse albedo / π. Обычный ambient отключён при GI. Direct light/shadows не входят в probe sampling на конечной поверхности повторно: пробы содержат radiance от уже освещённых пересечённых поверхностей.

История относится к сцене и расположению проб. Изменившиеся области получают сброс, остальные — ограниченный срок жизни и повышенный приоритет. Смена света инвалидирует всю историю. Устаревший результат worker нельзя загружать после смены snapshot. Отрицательные/нечисловые значения, энергия материалов и размеры ресурсов ограничиваются.

Пресеты меняют spacing, rays, число probes/job, update Hz, CPU job budget и target GPU ms. GPU budget — обратная связь измеренного shader/render overhead; не обещание фиксированного времени. Нельзя скрывать CPU tracer cost под названием GPU tracing. Игра забирает готовый результат без ожидания worker; shutdown дожидается лишь короткого отменяемого задания.

Проверки: A red bounce, B camera independence, C spawn/move/delete/material, D light color/intensity/off, thin-wall occlusion/history, bounded resources/cancellation; затем настоящие GL/VK кадры, timestamps, memory и одинаковая сцена Off/On. Результаты каждого этапа фиксируются в `03-PROGRESS.md`.
