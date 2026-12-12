# Аудит World GI — 17.10.2026

Проверены фактические `C:/Doriax/engine` и `C:/NoContent/src`, а не предполагаемый API.

* Doriax: общий shader target — GLSL 410 / SPIR-V 1.0. VulkanContext создаёт Vulkan 1.3; обязательных RT extensions нет. OpenGL 4.1 не гарантирует compute/SSBO. Наличие этих типов в Sokol не означает их доступность на базовом GL.
* `RenderSystem::drawMesh` собирает PBR, punctual lights и shadow atlas. `Scene::setGlobalIllumination` передаёт постоянный ambient: это **не GI**. SSR, SSAO и reflection/sky probes не заменяют diffuse world transport.
* `MeshComponent` сохраняет CPU vertex/index buffers, submeshes, material, transform. NoContent world prefabs — реальные box/sphere/cylinder meshes; first-person GLB рисуются в отдельной Scene. Новая система не должна принимать HUD/руки за геометрию мира.
* WorldView хранит все объекты, включая скрытые chunk culling. Lua spawn/move/remove/color проходят World/WorldView::sync. Текстуры папок и ZIP уже декодируются TextureData. Jolt продолжает отвечать за физику; трассировка освещения должна использовать визуальную геометрию, а не физические bounding boxes.
* TextureRender::createDynamicTexture уже создаёт RGBA32F stream texture. ObjectRender умеет привязывать texture и uniform block. ShaderData содержит имена/слоты ресурсов. Однако общего пользовательского callback для ресурсов перед draw нет.
* CLI компилирует встроенные варианты. SDAT v1 содержит GLSL либо SPIR-V и reflection. Vulkan SDK здесь содержит spirv-cross/glslang/spirv-val. Можно воспроизводимо расширить сгенерированные варианты, сохранив reflection и штатные PBR/shadow shaders.

Минимальное изменение: NoContent-owned build overlay RenderSystem с callback перед lit draw. Исходный Doriax не переписывается. Callback привязывает atlas и три vec4 параметров только для world Scene. Штатные depth/animation/UI пути сохраняются. GPU timestamps требуют отдельного backend bridge; CPU wall time нельзя выдавать за GPU time.

Исходники: `core/subsystem/RenderSystem.cpp`, `core/component/MeshComponent.h`, `core/pool/ShaderPool.cpp`, `core/shader/ShaderDataSerializer.cpp`, `renders/sokol/SokolTexture.cpp`, `platform/common/VulkanContext.cpp`, NoContent `WorldView.cpp`, `Presentation.cpp`, `World.cpp`, `ClientBridge.cpp`.
