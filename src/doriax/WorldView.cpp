#include "TemporalAA.h"
#include "ReflectionBridge.h"
#include "HdrPipeline.h"
#include "WorldView.h"
#include "BrowserWorkspace.h"
#include "ModelMeshes.h"
#include "ScenarioMediaView.h"
#include "WorldGIRender.h"
#include "SurfaceMaterialBridge.h"
#include "ShaderSDK.h"
#include "MaterialRenderer.h"
#include "PlayerAvatar.h"
#include "WorkspaceView.h"
#include "platform/GraphicsCapabilities.h"
#include "platform/Launcher.h"
#include "platform/ModLocalization.h"
#include "Engine.h"
#include "Input.h"
#include "component/Body3DComponent.h"
#include "util/Angle.h"
#include "subsystem/RenderSystem.h"
#include "subsystem/MeshSystem.h"
#include "component/ModelComponent.h"
#include "pool/ShaderPool.h"
#include "texture/TextureData.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <fstream>
#include "Jolt/Physics/Collision/RayCast.h"
#include "Jolt/Physics/Collision/ShapeCast.h"
#include "Jolt/Physics/Collision/CollisionCollectorImpl.h"
#include "Jolt/Physics/Collision/Shape/SphereShape.h"
#include "Jolt/Physics/Collision/CastResult.h"
#include "Jolt/Physics/Body/BodyFilter.h"
#include "Jolt/Physics/Body/BodyLock.h"
#include "subsystem/PhysicsSystem.h"

#include "LightingStyle.h"
namespace nc {
namespace {
void makeSheetMesh(doriax::Scene& scene, doriax::Shape& shape, const EntityMetadata& entity) {
    using namespace doriax;
    shape.createBox(.01f, .01f, .01f);
    auto& mesh = shape.getComponent<MeshComponent>();
    mesh.buffer.clearAll();
    mesh.indices.clear();
    mesh.submeshes[0].attributes.clear();
    mesh.buffer.addAttribute(AttributeType::POSITION, 3);
    mesh.buffer.addAttribute(AttributeType::NORMAL, 3);
    mesh.buffer.addAttribute(AttributeType::TEXCOORD1, 2);
    mesh.buffer.addAttribute(AttributeType::COLOR, 4);
    unsigned count = 0;
    const auto face = [&](Vector3 a, Vector3 b, Vector3 c) {
        auto normal = (b - a).crossProduct(c - a);
        normal.normalize();
        for (auto point : {a, b, c}) {
            mesh.buffer.addVector3(AttributeType::POSITION, point);
            mesh.buffer.addVector3(AttributeType::NORMAL, normal);
            mesh.buffer.addVector2(AttributeType::TEXCOORD1, {point.x, point.y});
            mesh.buffer.addVector4(AttributeType::COLOR, {1, 1, 1, 1});
        }
        count += 3;
    };
    const float z = float(entity.sheet->thickness * .5);
    for (const auto& prism : entity.physics.colliders) {
        const auto vertex = [&](unsigned i, float depth) {
            return Vector3(float(prism.offset.x + prism.polygon[i].x), float(prism.offset.y + prism.polygon[i].y), depth);
        };
        face(vertex(0, z), vertex(1, z), vertex(2, z));
        face(vertex(2, -z), vertex(1, -z), vertex(0, -z));
    }
    for (const auto& ring : entity.sheet->contours) {
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const auto a = physics::sheet::metres(ring[i]);
            const auto b = physics::sheet::metres(ring[(i + 1) % ring.size()]);
            const Vector3 p(float(a.x), float(a.y), -z), q(float(b.x), float(b.y), -z);
            face(p, q, {q.x, q.y, z});
            face(p, {q.x, q.y, z}, {p.x, p.y, z});
        }
    }
    mesh.vertexCount = mesh.submeshes[0].vertexCount = count;
    mesh.needUpdateBuffer = mesh.needUpdateAABB = true;
    scene.getSystem<MeshSystem>()->calculateMeshAABB(mesh);
    shape.setCastShadows(true);
    shape.setReceiveShadows(true);
    shape.setReceiveLights(true);
}
constexpr float pi = 3.14159265f;
constexpr float roomHalfWidth = static_cast<float>(metrics::roomWidth * 0.5);
constexpr float roomHalfDepth = static_cast<float>(metrics::roomDepth * 0.5);
constexpr float roomHeight = static_cast<float>(metrics::roomHeight);
constexpr float wallThickness = 0.16f;
constexpr float playerRadius = 0.28f;
constexpr float standingHalfHeight = 0.67f; // Existing 1.9 m capsule; the visual avatar is 1.8 m tall.
constexpr float crouchedHalfHeight = 0.24f;
constexpr float standingEyeHeight = static_cast<float>(metrics::standingEyeHeight);
constexpr float crouchedEyeHeight = static_cast<float>(metrics::crouchedEyeHeight);
constexpr float moveSpeed = 4.5f;
constexpr float sprintMultiplier = 1.7f;
constexpr float crouchMultiplier = 0.55f;
constexpr float jumpSpeed = 6.2f;
constexpr float playerFallGravityFactor = 2.5f;
constexpr float concreteTileMetres = 2.0f;
constexpr float standingPlayerMass = 72.0f;
constexpr float crouchedPlayerMass = 38.0f; // Explicit gameplay choice, independent of collider size.
constexpr float mouseSensitivity = 0.0030f;
constexpr float walkGaitFrequency = 1.8f;
constexpr float sprintGaitFrequency = 2.15f;
constexpr float crouchSpringFrequency = 7.0f;
constexpr float cameraSpringFrequency = 9.0f;
constexpr float cameraSpringDamping = 0.78f;

float capsuleHalfHeight(bool crouched) {
    return crouched ? crouchedHalfHeight : standingHalfHeight;
}

bool playerGroundSupport(doriax::Scene& scene,const doriax::Body3D& body,bool crouched,doriax::Vector3 velocity,doriax::Vector3* surfaceVelocity=nullptr,doriax::Vector3* surfaceNormal=nullptr){
    auto* world=scene.getSystem<doriax::PhysicsSystem>()->getWorld3D();
    struct SupportFilter final:JPH::BodyFilter {
        JPH::BodyID player;
        explicit SupportFilter(JPH::BodyID id):player(id){}
        bool ShouldCollide(const JPH::BodyID& id)const override{return id!=player;}
        bool ShouldCollideLocked(const JPH::Body& other)const override{return !other.IsSensor();}
    } filter(body.getComponent<doriax::Body3DComponent>().body);
    // Sweep the bottom hemisphere, rather than a ray through its centre.
    // The 2 cm shrink/raise avoids initial overlap; the remaining reach is the
    // existing 8 cm support tolerance. Partial ledges count, side walls do not.
    const auto p=body.getPosition();
    JPH::SphereShape foot(playerRadius-.02f);
    const JPH::RShapeCast cast(&foot,JPH::Vec3::sReplicate(1),
        JPH::RMat44::sTranslation({p.x,p.y-capsuleHalfHeight(crouched)+.02f,p.z}),{0,-.12f,0});
    JPH::ShapeCastSettings settings;settings.mReturnDeepestPoint=true;
    JPH::AllHitCollisionCollector<JPH::CastShapeCollector> hits;
    world->GetNarrowPhaseQuery().CastShape(cast,settings,JPH::RVec3::sZero(),hits,{},{},filter);
    for(const auto& hit:hits.mHits){
        const auto normal=-hit.mPenetrationAxis.NormalizedOr(JPH::Vec3::sAxisY());
        if(normal.GetY()<=.55f)continue;
        JPH::BodyLockRead lock(world->GetBodyLockInterface(),hit.mBodyID2);if(!lock.Succeeded())continue;
        const auto supportVelocity=lock.GetBody().GetPointVelocity(JPH::RVec3(hit.mContactPointOn2));
        const auto relative=JPH::Vec3(velocity.x,velocity.y,velocity.z)-supportVelocity;
        // Uphill/platform motion may have positive world Y without separating
        // from support. An actual takeoff still fails this test (no air jumps).
        if(relative.Dot(normal)<=.15f){
            if(surfaceVelocity)*surfaceVelocity={supportVelocity.GetX(),supportVelocity.GetY(),supportVelocity.GetZ()};
            if(surfaceNormal)*surfaceNormal={normal.GetX(),normal.GetY(),normal.GetZ()};return true;
        }
    }
    return false;
}

float clampf(float value, float low, float high) {
    return std::max(low, std::min(value, high));
}

doriax::Vector3 horizontalForward(float yaw) {
    return doriax::Vector3(std::sin(yaw), 0.0f, std::cos(yaw));
}

doriax::Vector3 horizontalRight(float yaw) {
    return doriax::Vector3(-std::cos(yaw), 0.0f, std::sin(yaw));
}
void tileBoxInMetres(doriax::Shape& shape, float sx, float sy, float sz) {
    auto& mesh = shape.getComponent<doriax::MeshComponent>();
    auto* uv = mesh.buffer.getAttribute(doriax::AttributeType::TEXCOORD1);
    auto* normal = mesh.buffer.getAttribute(doriax::AttributeType::NORMAL);
    for (unsigned int i = 0; i < mesh.buffer.getCount(); ++i) {
        const auto n = mesh.buffer.getVector3(normal, i);
        auto coord = mesh.buffer.getVector2(uv, i);
        const float width = std::abs(n.x) > 0.5f ? sz : sx;
        const float height = std::abs(n.y) > 0.5f ? sz : sy;
        coord.x *= width / concreteTileMetres;
        coord.y *= height / concreteTileMetres;
        mesh.buffer.setVector2(i, uv, coord);
    }
    mesh.needUpdateBuffer = true;
}
}

WorldView::WorldView(const ModRegistry& mods, World& world, RoomOptions room, double sensitivity)
    : mods_(mods), world_(world), roomOptions_(room), roomHalfWidth(static_cast<float>(room.x*.5)),
      roomHalfDepth(static_cast<float>(room.z*.5)), roomHeight(static_cast<float>(room.y)),
      mouseSensitivity(static_cast<float>(.003*sensitivity)), viewCamera_(&viewScene_), camera_(&scene_), physics_(scene_) {
    scene_.setBackgroundColor(0.035f, 0.038f, 0.042f);
    hdrPipeline_=std::make_unique<HdrPipeline>(scene_);
    shaderSDK_=std::make_unique<ShaderSDK>(mods_);
    materialRenderer_=std::make_unique<MaterialRenderer>();
    scene_.setLightState(doriax::LightState::ON);
    // Small constant approximation of reflected light, not another punctual source.
    scene_.setGlobalIllumination(0.08f, doriax::Vector3(0.80f, 0.86f, 0.94f));
    scene_.setShadowQuality(graphicsPolicy().legacy?doriax::ShadowQuality::LOW:doriax::ShadowQuality::MEDIUM);
    if(graphicsPolicy().legacy){scene_.setSSAOEnabled(false);scene_.setSSREnabled(false);}
    camera_.setPerspective(doriax::Angle::degToDefault(70), 960.0f / 540, 0.05f,
        std::min(static_cast<float>(chunks_.farClip()),graphicsPolicy().farClip));
    camera_.setAutoResize(true);
    createRoom();
    createCeilingLight();
    createPlayer();
    playerAvatar_=std::make_unique<PlayerAvatar>(scene_);
    world_.attachPhysics(physics_);
    updateCamera();
    scenarioMedia_=std::make_unique<ScenarioMediaView>(scene_,world_);
    camera_.activate();
    doriax::Engine::setScene(&scene_);
    try{
        preparePresentation();
        const unsigned quality=unsigned(graphicsPolicy().reflections);
        if(quality){
            constexpr unsigned divisors[]{1,3,2,2,1};
            constexpr int steps[]{0,24,40,64,96};
            constexpr float distances[]{0,6,9,12,16};
            constexpr float blur[]{0,.55f,.7f,.85f,1.f};
            reflections::scenes.emplace(&scene_,reflections::Controls{divisors[quality]});
            scene_.setSSRMaxSteps(steps[quality]);
            scene_.setSSRMaxDistance(distances[quality]);
            scene_.setSSRThickness(.24f);
            scene_.setSSRBlur(blur[quality]);
            scene_.setSSRIntensity(1.f);
            scene_.setSSREnabled(true);
        }
    }catch(...){reflections::scenes.erase(&scene_);world_.detachPhysics();doriax::Engine::removeScene(&scene_);doriax::Engine::removeScene(&viewScene_);doriax::Engine::removeScene(&hudScene_);throw;}
}
void WorldView::configureTAA(bool enabled){temporalAA_.reset();if(enabled&&!graphicsPolicy().legacy)temporalAA_=std::make_unique<TemporalAA>(scene_);}
WorldView::~WorldView() {
    reflections::scenes.erase(&scene_);
    surface::clocks.erase(&scene_);
    hdrPipeline_.reset();
    temporalAA_.reset();
    workspaceView_.reset();
    scenarioMedia_.reset();
    doriax::Engine::removeScene(&minecraftScene_);
    worldGI_.reset();
    // Called from onViewDestroyed, while renderer and Scene are still usable.
    world_.detachPhysics();
    doriax::Engine::removeScene(&scene_);
    doriax::Engine::removeScene(&hudScene_);
    doriax::Engine::removeScene(&viewScene_);
    std::error_code ec;for(const auto& path:cachedModels_)std::filesystem::remove(path,ec);
    if(!modelCache_.empty())std::filesystem::remove(modelCache_,ec);
}

void WorldView::configureGI(gi::Config config){
    environmentGIPending_=false;
    requestedGI_=config;
    const bool custom=!environmentOwner_.empty()&&environment_.replaceRoom;
    if(custom&&!environment_.worldGI)config=gi::Config::preset(gi::Quality::off);
    gi::Bounds volume{{-roomHalfWidth,0,-roomHalfDepth},{roomHalfWidth,roomHeight,roomHalfDepth}};
    if(custom&&environment_.worldGI)volume={{float(environment_.giMin.x),float(environment_.giMin.y),float(environment_.giMin.z)},
        {float(environment_.giMax.x),float(environment_.giMax.y),float(environment_.giMax.z)}};
    worldGI_.reset();
    worldGI_=std::make_unique<WorldGIRender>(scene_,config,volume);
    // Keep baked/transport bounce and constant fallback mutually exclusive.
    if(!custom && roomOptions_.ceiling && balancedLighting() && config.quality==gi::Quality::off)
        scene_.setGlobalIllumination(.145f,{.80f,.88f,1.f});
    captureLightingBaseline();
    if(custom)std::cout<<"[WORLD_GI] experimental=0 enabled="<<(config.quality!=gi::Quality::off)<<" bounds="<<volume.min.x<<','<<volume.min.y<<','<<volume.min.z<<':'<<volume.max.x<<','<<volume.max.y<<','<<volume.max.z<<'\n';
}
void WorldView::createRoom() {
    doriax::Material concrete;
    concrete.name = "NoContent / concrete";
    concrete.metallicFactor = 0;
    concrete.roughnessFactor = 0.98f;
    concrete.baseColorTexture.setPath("asset://textures/concrete-uniform.png");
    if(graphicsPolicy().legacy){
        doriax::TextureData pixels;
        if(!pixels.loadTextureFromFile("asset://textures/concrete-uniform.png"))throw std::runtime_error("Concrete texture missing");
        const float reduction=512.f/std::max(pixels.getWidth(),pixels.getHeight());
        if(reduction<1)pixels.resize(std::max(1,int(pixels.getWidth()*reduction)),std::max(1,int(pixels.getHeight()*reduction)));
        concrete.baseColorTexture.setData("nc-concrete-legacy-512",pixels);
    }
    concrete.baseColorTexture.setWrapU(doriax::TextureWrap::REPEAT);
    concrete.baseColorTexture.setWrapV(doriax::TextureWrap::REPEAT);
    concrete.baseColorTexture.setMinFilter(doriax::TextureFilter::LINEAR_MIPMAP_LINEAR);
    concrete.baseColorTexture.setMagFilter(doriax::TextureFilter::LINEAR);
    auto addBox = [this, &concrete](float sx, float sy, float sz, float x, float y, float z) {
        auto shape = std::make_unique<doriax::Shape>(&scene_);
        shape->createBox(sx, sy, sz);
        shape->setPosition(x, y, z);
        tileBoxInMetres(*shape, sx, sy, sz);
        shape->setMaterial(concrete);
        shape->setReceiveLights(true);
        shape->setReceiveShadows(true);
        // With the only source inside a convex room, its walls cannot occlude one
        // another. Keep them as receivers; omitting these redundant casters avoids
        // wide-spot self-shadow aliasing while prefab shadows still land on them.
        shape->setCastShadows(!roomOptions_.ceiling);
        auto body = shape->getBody3D();
        body.createBoxShape(sx, sy, sz);
        body.load();
        body.setPosition({x,y,z});
        physics_.registerExternal(body,room_.empty()?ContactKind::floor:room_.size()==1&&roomOptions_.ceiling?ContactKind::ceiling:ContactKind::wall);
        room_.push_back(std::move(shape));
    };

    addBox(roomHalfWidth * 2.0f, wallThickness, roomHalfDepth * 2.0f, 0, -wallThickness * 0.5f, 0);
    if(roomOptions_.ceiling) addBox(roomHalfWidth * 2.0f, wallThickness, roomHalfDepth * 2.0f, 0, roomHeight + wallThickness * 0.5f, 0);
    addBox(roomHalfWidth * 2.0f, roomHeight, wallThickness, 0, roomHeight * 0.5f, -roomHalfDepth - wallThickness * 0.5f);
    addBox(roomHalfWidth * 2.0f, roomHeight, wallThickness, 0, roomHeight * 0.5f, roomHalfDepth + wallThickness * 0.5f);
    addBox(wallThickness, roomHeight, roomHalfDepth * 2.0f, -roomHalfWidth - wallThickness * 0.5f, roomHeight * 0.5f, 0);
    addBox(wallThickness, roomHeight, roomHalfDepth * 2.0f, roomHalfWidth + wallThickness * 0.5f, roomHeight * 0.5f, 0);
}
void WorldView::createCeilingLight() {
    sunShafts_.reset();sky_.reset();lightFixture_.clear();sunShadow_.reset();ceilingLight_.reset();
    if(!roomOptions_.ceiling){createOutdoorSky();return;}
    ceilingLight_ = std::make_unique<doriax::Light>(&scene_);
    ceilingLight_->setType(doriax::LightType::SPOT);
    ceilingLight_->setPosition(0, roomHeight - 0.19f, 0);
    ceilingLight_->setDirection(0, -1, 0);
    const bool balanced=balancedLighting();
    if(balanced)ceilingLight_->setColor(1.f,.963f,.89f);
    else ceilingLight_->setColor(0.80f, 0.88f, 1.0f);
    const float sourceHeight=roomHeight-.19f;
    const float farthest=std::sqrt(sourceHeight*sourceHeight+roomHalfWidth*roomHalfWidth+roomHalfDepth*roomHalfDepth);
    const float range=std::max(20.f,farthest*1.6f);
    // Preserve the original floor illumination as ceiling height changes, taking
    // the punctual shader's inverse-square and finite-range attenuation into account.
    const float referenceHeight=4.81f;
    const float attenuation=1.f-std::pow(sourceHeight/range,4.f);
    const float referenceAttenuation=1.f-std::pow(referenceHeight/20.f,4.f);
    ceilingLight_->setIntensity((balanced?126.f:140.f)*std::pow(sourceHeight/referenceHeight,2.f)*referenceAttenuation/attenuation);
    ceilingLight_->setRange(range);
    // Keep the upper third of the walls outside the direct cone in tall as well
    // as low rooms. The floor's corners remain inside the outer cone.
    const float wallDistance=std::max(roomHalfWidth,roomHalfDepth);
    const float outer=std::clamp(2.f*std::atan2(wallDistance,std::max(.3f,roomHeight/3.f-.19f))*180.f/pi,15.f,179.f);
    // A tall room needs a broad penumbra, otherwise inverse-square compensation
    // overexposes a narrow ring on its walls. Preserve the low-room appearance.
    const float tallBlend=std::clamp((roomHeight-5.f)/15.f,0.f,1.f);
    const float wallInner=2.f*std::atan2(wallDistance,std::max(.3f,sourceHeight-roomHeight*.25f))*180.f/pi;
    const float shoulder=balanced?std::min(16.f,outer*.3f):8.f;
    const float inner=(outer-shoulder)*(1.f-tallBlend)+std::min(outer-shoulder,wallInner)*tallBlend;
    ceilingLight_->setConeAngle(doriax::Angle::degToDefault(inner), doriax::Angle::degToDefault(outer));
    ceilingLight_->setShadows(true);
    ceilingLight_->setShadowMapSize(graphicsPolicy().shadowSize);
    // A large normalized depth bias erases shadows from small/low props at long
    // light distances. A tighter near plane and small bias preserve those contacts.
    ceilingLight_->setShadowCameraNearFar(std::clamp(roomHeight*.04f,.35f,1.f), range);
    ceilingLight_->setBias(.002f*std::sqrt(referenceHeight/sourceHeight));
    ceilingLight_->getComponent<doriax::LightComponent>().shadowNormalBias = 3.0f;
    profileBaseSunColor_=ceilingLight_->getComponent<doriax::LightComponent>().color;profileBaseSunIntensity_=ceilingLight_->getIntensity();
    auto fixturePart = [this](float sx, float sy, float sz, float y, bool panel) {
        auto shape = std::make_unique<doriax::Shape>(&scene_);
        shape->createBox(sx, sy, sz);
        shape->setPosition(0, y, 0);
        doriax::Material material;
        material.metallicFactor = 0;
        material.roughnessFactor = 0.9f;
        shape->setMaterial(material);
        if(panel && balancedLighting())shape->setColor(1.f,.97f,.92f);
        else shape->setColor(panel ? 0.80f : 0.12f, panel ? 0.90f : 0.14f, panel ? 1.0f : 0.17f);
        shape->setReceiveLights(!panel);
        shape->setCastShadows(!panel);
        shape->setReceiveShadows(!panel);
        lightFixture_.push_back(std::move(shape));
    };
    fixturePart(0.95f, 0.14f, 0.95f, roomHeight - 0.07f, false);
    fixturePart(0.78f, 0.025f, 0.78f, roomHeight - 0.155f, true);
}

void WorldView::createPlayer() {
    playerBodyObject_ = std::make_unique<doriax::Object>(&scene_);
    const doriax::Vector3 start(0.0f, playerRadius + standingHalfHeight, std::min(2.4f,roomHalfDepth-playerRadius-.2f));
    playerBodyObject_->setPosition(start);
    rebuildPlayerCollider(false, start, doriax::Vector3(0.0f, 0.0f, 0.0f));
}
PlayerSave WorldView::savePlayer() const {
    // Anchors are transient. Restore the player's pre-anchor location so the
    // solid capsule does not load inside the saved support object.
    if(!anchorOwner_.empty()){
        auto safe=anchorSafeFeet_;
        safe.y+=playerColliderHeight()*.5;
        return {safe,yaw_,pitch_,crouched_};
    }
    const auto p=playerBody_->getPosition();
    return {{p.x,p.y,p.z},yaw_,pitch_,crouched_};
}
void WorldView::restorePlayer(const PlayerSave& state) {
    const float radius=playerRadius+capsuleHalfHeight(state.crouched);
    const bool insideRoom=environmentOwner_.empty()||!environment_.replaceRoom;
    auto position=doriax::Vector3(float(state.position.x),float(state.position.y),float(state.position.z));
    if(insideRoom){
        position.x=clampf(position.x,-roomHalfWidth+playerRadius,roomHalfWidth-playerRadius);
        position.z=clampf(position.z,-roomHalfDepth+playerRadius,roomHalfDepth-playerRadius);
        position.y=std::max(radius,position.y);
        if(roomOptions_.ceiling)position.y=std::min(position.y,roomHeight-radius);
    }
    rebuildPlayerCollider(state.crouched,position,doriax::Vector3::ZERO);
    cameraRoll_=0;
    if(playerAvatar_)playerAvatar_->resetMotion();
    yaw_=static_cast<float>(state.yaw);pitch_=clampf(static_cast<float>(state.pitch),-metrics::maxLookPitch,metrics::maxLookPitch);resetMouseLook();updateCamera();
}

void WorldView::rebuildPlayerCollider(bool crouched, doriax::Vector3 position,
                                      doriax::Vector3 velocity) {
    if (playerBody_) {
        physics_.unregisterExternal(*playerBody_);
        playerBodyObject_->removeBody3D();
        playerBody_.reset();
    }

    auto body = playerBodyObject_->getBody3D();
    body.createCapsuleShape(capsuleHalfHeight(crouched), playerRadius);
    const float capsuleVolume = pi * playerRadius * playerRadius * (2.0f * capsuleHalfHeight(crouched))
        + 4.0f / 3.0f * pi * playerRadius * playerRadius * playerRadius;
    body.getComponent<doriax::Body3DComponent>().shapes[0].density
        = (crouched ? crouchedPlayerMass : standingPlayerMass) / capsuleVolume;
    body.setType(doriax::BodyType::DYNAMIC);
    // Keep the same jump rise; faster descent is independent of mass and capsule size.
    body.setGravityFactor(velocity.y < 0.0f ? playerFallGravityFactor : 1.0f);
    body.setAllowedDOFs(true, true, true, false, false, false);
    body.setMotionQuality(doriax::Body3DMotionQuality::LINEAR_CAST);
    body.load();
    body.setFriction(0.0f);
    body.setRestitution(0.0f);
    body.setAllowSleeping(false);
    body.setPosition(position);
    body.setLinearVelocity(velocity);
    playerBody_ = std::make_unique<doriax::Body3D>(body);
    physics_.registerExternal(*playerBody_,ContactKind::player);
    if(bodyPaused_){
        pausedMass_=playerBody_->getMass();pausedVelocity_=velocity;pausedGravity_=playerBody_->getGravityFactor();pausedType_=doriax::BodyType::DYNAMIC;
        playerBody_->setType(doriax::BodyType::KINEMATIC);playerBody_->setGravityFactor(0);playerBody_->setLinearVelocity({0,0,0});
    }
    crouched_ = crouched;
}

void WorldView::setCrouched(bool crouched) {
    if(bodyPaused_)return;
    if(!anchorOwner_.empty())return;
    if (!playerBody_ || crouched == crouched_) return;

    const doriax::Vector3 position = playerBody_->getPosition();
    const doriax::Vector3 velocity = playerBody_->getLinearVelocity();
    const float footY = position.y - playerRadius - capsuleHalfHeight(crouched_);
    const float newCenterY = footY + playerRadius + capsuleHalfHeight(crouched);
    rebuildPlayerCollider(crouched,
        doriax::Vector3(position.x, newCenterY, position.z), velocity);
    grounded_ = playerGroundSupport(scene_,*playerBody_,crouched_,velocity);
    updateCamera();
    if(playerEventSink_) playerEventSink_("player:crouch",{{"crouched",crouched_}});
}

bool WorldView::jump() {
    if(!bodyInputEnabled())return false;
    if(!anchorOwner_.empty())return false;
    if (!playerBody_ || manualController_) return false;

    doriax::Vector3 velocity = playerBody_->getLinearVelocity();
    grounded_ = playerGroundSupport(scene_,*playerBody_,crouched_,velocity);
    if (!grounded_) return false;

    velocity.y = jumpSpeed;
    playerBody_->setGravityFactor(1.0f);
    playerBody_->setLinearVelocity(velocity);
    cameraImpulseVelocity_ -= 2.0f;
    grounded_ = false;
    if(playerEventSink_) playerEventSink_("player:jump",{{"velocity_y",static_cast<double>(velocity.y)}});
    return true;
}

void WorldView::fixedUpdatePlayer(float dt) {
    if(minecraftState_.attached)return;
    if (!playerBody_) return;
    if(bodyPaused_){playerBody_->setLinearVelocity({0,0,0});playerBody_->setGravityFactor(0);physics_.prepareFixedStep();return;}
    if(!anchorOwner_.empty()){updateAnchor();physics_.prepareFixedStep();return;}
    dt = clampf(dt, 0.0f, 0.05f);

    if(!cursorFree_)setCrouched(doriax::Input::isKeyPressed(D_KEY_LEFT_CONTROL)
        || doriax::Input::isKeyPressed(D_KEY_RIGHT_CONTROL));

    doriax::Vector3 wish(0.0f, 0.0f, 0.0f);
    if (doriax::Input::isKeyPressed(D_KEY_W)) wish.z += 1.0f;
    if (doriax::Input::isKeyPressed(D_KEY_S)) wish.z -= 1.0f;
    if (doriax::Input::isKeyPressed(D_KEY_A)) wish.x -= 1.0f;
    if (doriax::Input::isKeyPressed(D_KEY_D)) wish.x += 1.0f;
    if(cursorFree_&&!workspaceCarryWalk())wish={0,0,0};

    doriax::Vector3 horizontalVelocity(0.0f, 0.0f, 0.0f);
    const bool moving = wish.squaredLength() > 0.0f;
    const bool sprinting = moving && !crouched_ && !cursorFree_
        && (doriax::Input::isKeyPressed(D_KEY_LEFT_SHIFT)
            || doriax::Input::isKeyPressed(D_KEY_RIGHT_SHIFT));
    if (wish.squaredLength() > 0.0f) {
        wish.normalize();
        const doriax::Vector3 forward = horizontalForward(yaw_);
        const doriax::Vector3 right = horizontalRight(yaw_);
        float speed = modSpeed_>0?modSpeed_:moveSpeed;
        if (sprinting&&modSpeed_==0) speed *= sprintMultiplier;
        if (crouched_&&modSpeed_==0) speed *= crouchMultiplier;
        horizontalVelocity = (right * wish.x + forward * wish.z) * speed;
    }

    doriax::Vector3 velocity = playerBody_->getLinearVelocity();
    // Steer towards input without erasing all horizontal momentum from contacts each step.
    const float steering = manualController_&&!cursorFree_?0.f:1.0f - std::exp(-(grounded_ ? modGround_ : modAir_) * dt);
    velocity.x += (horizontalVelocity.x - velocity.x) * steering;
    velocity.z += (horizontalVelocity.z - velocity.z) * steering;
    playerBody_->setGravityFactor(manualController_?controllerGravity_/9.81f:velocity.y < 0.0f ? playerFallGravityFactor : 1.0f);
    playerBody_->setLinearVelocity(velocity);

    const bool wasGrounded = grounded_;
    doriax::Vector3 supportVelocity,supportNormal;
    grounded_ = playerGroundSupport(scene_,*playerBody_,crouched_,velocity,&supportVelocity,&supportNormal);
    const auto relative=velocity-supportVelocity;
    // Balance only gravity parallel to a walkable support while settling at
    // rest. Keep the dynamic frictionless capsule and physical collision
    // impulses; do not pin its coordinates or overwrite vertical velocity.
    const bool resting=grounded_&&!moving&&!manualController_
        &&relative.x*relative.x+relative.z*relative.z<.65f*.65f;
    if(resting){
        const auto g=scene_.getSystem<doriax::PhysicsSystem>()->getWorld3D()->GetGravity();
        const float factor=velocity.y<0.f?playerFallGravityFactor:1.f;
        const doriax::Vector3 gravity(g.GetX()*factor,g.GetY()*factor,g.GetZ()*factor);
        const auto tangent=gravity-supportNormal*gravity.dotProduct(supportNormal);
        playerBody_->applyForce(-tangent*playerBody_->getMass());
    }
    if (!wasGrounded && grounded_) cameraImpulseVelocity_ -= 2.8f;
    physics_.prepareFixedStep();
    const bool motion=moving||std::abs(velocity.x)+std::abs(velocity.z)>0.02f;
    if(playerEventSink_&&(motion||wasMoving_)) playerEventSink_("player:move",
        {{"moving",motion},{"input_active",moving},{"sprinting",sprinting},{"velocity_x",static_cast<double>(velocity.x)},
            {"velocity_y",static_cast<double>(velocity.y)},{"velocity_z",static_cast<double>(velocity.z)}});
    wasMoving_=motion;
}
EntityId WorldView::interactionTarget(float distance) {
    return raycast(distance).entity;
}
PlayerContext WorldView::playerContext() const {
    if(minecraftState_.attached){PlayerContext p;p.worldFeet=p.position=p.feet={minecraftState_.x,minecraftState_.y,minecraftState_.z};p.eye={p.position.x,p.position.y+minecraftState_.eyeHeight,p.position.z};p.velocity={minecraftState_.vx,minecraftState_.vy,minecraftState_.vz};const double yaw=minecraftState_.yaw*3.141592653589793/180,pitch=minecraftState_.pitch*3.141592653589793/180;p.direction={-std::sin(yaw)*std::cos(pitch),-std::sin(pitch),std::cos(yaw)*std::cos(pitch)};p.crouched=minecraftState_.eyeHeight<1.5;p.health=minecraftState_.health*5;p.cursor=minecraftState_.screen;p.grounded=minecraftState_.ground;p.primary=doriax::Input::isMousePressed(D_MOUSE_BUTTON_LEFT);p.secondary=doriax::Input::isMousePressed(D_MOUSE_BUTTON_RIGHT);return p;}
    auto eye=bodyEye_,direction=bodyForward_;direction.normalize();
    const auto p=playerBody_->getPosition(),v=playerBody_->getLinearVelocity();
    PlayerContext result{{eye.x,eye.y,eye.z},{direction.x,direction.y,direction.z},{p.x,p.y,p.z},{v.x,v.y,v.z},playerMass(),crouched_};
    result.grounded=grounded_;result.jump=doriax::Input::isKeyPressed(D_KEY_SPACE);result.sprint=doriax::Input::isKeyPressed(D_KEY_LEFT_SHIFT)||doriax::Input::isKeyPressed(D_KEY_RIGHT_SHIFT);
    result.primary=doriax::Input::isMousePressed(D_MOUSE_BUTTON_LEFT);result.secondary=doriax::Input::isMousePressed(D_MOUSE_BUTTON_RIGHT);result.cursor=cursorFree_||!bodyInputEnabled();
    const auto forward=horizontalForward(yaw_),right=horizontalRight(yaw_);
    auto wish=forward*static_cast<float>(int(doriax::Input::isKeyPressed(D_KEY_W))-int(doriax::Input::isKeyPressed(D_KEY_S)))+right*static_cast<float>(int(doriax::Input::isKeyPressed(D_KEY_D))-int(doriax::Input::isKeyPressed(D_KEY_A)));
    if(wish.squaredLength()>0)wish.normalize();result.wish={wish.x,wish.y,wish.z};result.bounds={roomHalfWidth,roomHeight,roomHalfDepth};
    if(result.cursor){
        result.jump=result.sprint=result.primary=result.secondary=false;
        if(!workspaceCarryWalk())result.wish={};
    }
    result.feet={p.x,p.y-playerRadius-capsuleHalfHeight(crouched_),p.z};
    result.worldFeet={result.feet.x+coordinateOrigin_.x,result.feet.y+coordinateOrigin_.y,result.feet.z+coordinateOrigin_.z};
    result.health=health_;result.hardDamage=hardDamage_;
    auto* physics=const_cast<doriax::Scene&>(scene_).getSystem<doriax::PhysicsSystem>()->getWorld3D();JPH::IgnoreSingleBodyFilter filter(playerBody_->getComponent<doriax::Body3DComponent>().body);
    float nearest=1;for(const auto& d:{doriax::Vector3(1,0,0),doriax::Vector3(-1,0,0),doriax::Vector3(0,0,1),doriax::Vector3(0,0,-1)}){
        JPH::RayCastResult hit;if(physics->GetNarrowPhaseQuery().CastRay(JPH::RRayCast(JPH::RVec3(p.x,p.y,p.z),JPH::Vec3(d.x*.62f,0,d.z*.62f)),hit,{},{},filter)&&hit.mFraction<nearest){
            JPH::BodyLockRead lock(physics->GetBodyLockInterface(),hit.mBodyID);if(lock.Succeeded()){auto n=lock.GetBody().GetWorldSpaceSurfaceNormal(hit.mSubShapeID2,JPH::RVec3(p.x+d.x*.62f*hit.mFraction,p.y,p.z+d.z*.62f*hit.mFraction));if(std::abs(n.GetY())<.4f){nearest=hit.mFraction;result.wallNormal={n.GetX(),n.GetY(),n.GetZ()};}}}}
    return result;
}
bool WorldView::configureMotion(const std::string& owner,double speed,double ground,double air){
    if(speed==0){if(motionOwner_==owner){motionOwner_.clear();cameraRoll_=0;updateCamera();modSpeed_=0;modGround_=12;modAir_=3;manualController_=false;controllerGravity_=24;health_=100;hardDamage_=0;hardDamageDelay_=0;}return true;}
    if((!motionOwner_.empty()&&motionOwner_!=owner)||(!anchorOwner_.empty()&&anchorOwner_!=owner))return false;
    motionOwner_=owner;modSpeed_=static_cast<float>(speed);modGround_=static_cast<float>(ground);modAir_=static_cast<float>(air);return true;
}
bool WorldView::setPlayerVelocity(const std::string& owner,Position velocity){
    if(motionOwner_!=owner)return false;playerBody_->setLinearVelocity({float(velocity.x),float(velocity.y),float(velocity.z)});playerBody_->activate();return true;
}
void WorldView::cleanupMod(const std::string& owner){
    if(cameraOwner_==owner)setCameraMode(owner,{});
    if(avatarOwner_==owner)setAvatarPose(owner,nullptr);
    if(anchorOwner_==owner)releaseAnchor(owner,true);
    for(auto it=regions_.begin();it!=regions_.end();)if(it->second.owner==owner){for(auto& collider:it->second.colliders)physics_.unregisterExternal(collider->getBody3D());it=regions_.erase(it);}else ++it;
    if(environmentOwner_==owner)setEnvironment(owner,nullptr);
    for(auto it=modLights_.begin();it!=modLights_.end();)if(it->first.rfind(owner+":",0)==0)it=modLights_.erase(it);else ++it;
    cleanupLogicalLights(owner);
    configureMotion(owner,0,0,0);equipModel(owner,"");equipSlot(owner,"left","");showHud(owner,"");visualEffect(owner,"clear",{},{});
    cachedHuds_.erase(owner);hudPaths_.erase(owner);
    for(auto it=sounds_.begin();it!=sounds_.end();)if(it->first.rfind(owner+":",0)==0){it->second->stop();it=sounds_.erase(it);}else ++it;
    for(auto it=projectileBatches_.begin();it!=projectileBatches_.end();)if(it->second.owner==owner)it=projectileBatches_.erase(it);else ++it;
    for(auto it=modelPool_.begin();it!=modelPool_.end();)if(it->first.rfind(owner+".",0)==0)it=modelPool_.erase(it);else ++it;
    for(auto it=labels_.begin();it!=labels_.end();)if(it->second.owner==owner)it=labels_.erase(it);else ++it;
}
bool WorldView::visualEffect(const std::string& owner,const std::string& kind,Position position,Position color){
    if(kind=="clear"){for(auto it=projectiles_.begin();it!=projectiles_.end();)if(it->second.owner==owner)it=projectiles_.erase(it);else ++it;for(auto it=flashes_.begin();it!=flashes_.end();)if(it->first==owner||it->first.rfind(owner+":",0)==0)it=flashes_.erase(it);else ++it;beams_.erase(std::remove_if(beams_.begin(),beams_.end(),[&](const auto& p){return p.owner==owner;}),beams_.end());particles_.erase(std::remove_if(particles_.begin(),particles_.end(),[&](const auto& p){return p.owner==owner;}),particles_.end());for(auto& sound:sounds_)if(sound.first.rfind(owner+":",0)==0)sound.second->stop();refreshProjectileBatches();refreshImpactBatches();
    refreshGenericParticles();refreshSlideBatches();return true;}
    if(kind=="flash"||kind=="revolver_hit"||kind=="revolver_muzzle"||kind=="shotgun_hit"||kind=="shotgun_muzzle"){
        const bool muzzle=kind=="revolver_muzzle"||kind=="shotgun_muzzle";
        const auto key=kind=="flash"?owner:owner+":"+kind;
        if(!flashes_.count(key)&&scene_.getComponentArray<doriax::LightComponent>()->size()>=6)return false;
        if(!flashes_.count(key)&&flashes_.size()>=4)return false;auto& flash=flashes_[key];
        if(!flash.light){flash.light=std::make_unique<doriax::Light>(&scene_);flash.light->setType(doriax::LightType::POINT);flash.light->setShadows(false);}
        flash.light->setRange(muzzle?3.5f:kind!="flash"?4.5f:5.f);
        flash.light->setPosition(float(position.x),float(position.y),float(position.z));flash.light->setColor(float(color.x),float(color.y),float(color.z));
        flash.intensity=muzzle?19.5f:kind!="flash"?36.f:150.f;flash.light->setIntensity(flash.intensity);flash.life=kind=="flash"?.075f:.050f;
        if(kind=="flash"&&modelOwner_==owner)weaponKick_=1;
        if(kind!="revolver_hit")return true; // A muzzle flash is light only, with no particle geometry.
    }
    const auto ownerCount=std::count_if(particles_.begin(),particles_.end(),[&](const auto& p){return p.owner==owner;});
    const int ownerLimit=(kind=="shotgun_sparks"||kind=="shotgun_smoke")?240:(kind=="revolver_hit"||kind=="revolver_muzzle")?224:(kind=="slide_sparks"||kind=="slide_dust"||kind=="slide_haze")?192:96;
    if(particles_.size()>=256||ownerCount>=ownerLimit)return false;
    const auto motion=playerBody_->getLinearVelocity();
    auto random=[&]{particleSeed_=1664525*particleSeed_+1013904223;return float((particleSeed_>>8)&0xffff)/65535.f;};
    if(kind=="debris_dust"){
        const unsigned count=24;
        for(unsigned i=0;i<count&&particles_.size()<256&&ownerCount+int(i)<96;++i){
            Particle p;p.owner=owner;p.color=color;p.impactSmoke=true;
            const float angle=random()*2*pi,radius=.1f+random()*.55f;
            p.position={float(position.x)+std::cos(angle)*radius,float(position.y)+(random()-.5f)*.6f,float(position.z)+std::sin(angle)*radius};
            const float size=.4f+random()*.6f;p.size={size,1,size};
            p.velocity={std::cos(angle)*(.4f+random()),.3f+random()*.7f,std::sin(angle)*(.4f+random())};
            p.total=p.life=.9f+random()*.9f;p.opacity=.22f+random()*.22f;p.cameraOffset.x=random()*2*pi;
            particles_.push_back(std::move(p));
        }return true;
    }
    if(kind=="shotgun_sparks"||kind=="shotgun_smoke"){
        auto normal=camera_.getPosition()-doriax::Vector3(float(position.x),float(position.y),float(position.z));if(normal.squaredLength()<.001f)normal={0,0,1};normal.normalize();
        auto right=doriax::Vector3(0,1,0).crossProduct(normal);if(right.squaredLength()<.001f)right={1,0,0};right.normalize();const auto up=normal.crossProduct(right);
        const bool smoke=kind=="shotgun_smoke";const int count=smoke?2:5;
        for(int i=0;i<count&&particles_.size()<256&&ownerCount+i<ownerLimit;++i){Particle p;p.owner=owner;p.color=color;p.impactSmoke=smoke;p.impactSpark=!smoke;
            p.position=doriax::Vector3(float(position.x),float(position.y),float(position.z))+normal*.025f;
            if(smoke){const float size=.13f+random()*.16f;p.size={size,1,size};
                p.velocity=normal*(.2f+random()*.35f)+right*((random()-.5f)*.5f)+doriax::Vector3(0,.18f+random()*.3f,0);
                p.total=p.life=.45f+random()*.35f;p.opacity=.22f+random()*.18f;p.cameraOffset.x=random()*2*pi;
            }else{p.lineLength=.2f+random()*.3f;p.size={.055f+random()*.035f,1,p.lineLength};
                p.velocity=normal*(2+random()*5)+right*((random()-.5f)*7)+up*((random()-.5f)*7);
                p.total=p.life=.16f+random()*.18f;p.opacity=.85f+random()*.15f;
            }
            particles_.push_back(std::move(p));
        }return true;
    }
    if(kind=="revolver_hit"){
        auto normal=camera_.getPosition()-doriax::Vector3(float(position.x),float(position.y),float(position.z));if(normal.squaredLength()<.001f)normal={0,0,1};normal.normalize();
        auto right=doriax::Vector3(0,1,0).crossProduct(normal);if(right.squaredLength()<.001f)right={1,0,0};right.normalize();const auto up=normal.crossProduct(right);
        const int count=16+int(random()*5);
        for(int i=0;i<count&&particles_.size()<256&&ownerCount+i<ownerLimit;++i){Particle p;p.owner=owner;p.position={float(position.x),float(position.y),float(position.z)};p.shape=std::make_unique<doriax::Shape>(&scene_);
            p.color={1,.58+random()*.42,.01+random()*.06};p.total=p.life=.16f+random()*.20f;const float size=.012f+random()*.040f;p.shape->createBox(size,size,size);p.velocity=normal*(1.f+random()*3.f)+right*((random()-.5f)*8)+up*((random()-.5f)*8);
            p.shape->setTransparent(true);auto& mesh=p.shape->getComponent<doriax::MeshComponent>();mesh.submeshes[0].material.alphaMode=doriax::MaterialAlphaMode::BLEND;mesh.needReload=true;
            p.shape->setReceiveLights(false);p.shape->setCastShadows(false);p.shape->setReceiveShadows(false);p.shape->setColor(float(p.color.x),float(p.color.y),float(p.color.z),p.opacity);p.shape->setPosition(p.position);particles_.push_back(std::move(p));
        }return true;
    }
    if(kind=="slide_sparks"||kind=="slide_dust"||kind=="slide_haze"){
        if(motionOwner_!=owner)return false;
        const float speed=std::sqrt(motion.x*motion.x+motion.z*motion.z);if(speed<1)return true;
        const doriax::Vector3 course(motion.x/speed,0,motion.z/speed),side(-course.z,0,course.x);
        const bool haze=kind=="slide_haze",dust=kind=="slide_dust";
        const auto liveLines=std::count_if(particles_.begin(),particles_.end(),[](const auto&p){return p.slide&&!p.dust;});
        const int baseCount=(haze?2:dust?3:1)+int(random()*2);
        const int count=dust?baseCount:int(std::floor(baseCount*1.7f+random()));
        for(int i=0;i<count&&particles_.size()<256&&ownerCount+i<ownerLimit&&(dust||liveLines+i<68);++i){
            Particle p;p.owner=owner;p.dust=dust;p.slide=true;p.haze=haze;p.color=color;
            p.position=doriax::Vector3(float(position.x),float(position.y),float(position.z))+side*((random()-.5f)*(dust?.32f:.12f));
            p.total=p.life=haze?.28f+random()*.14f:dust?.35f+random()*.2f:.18f+random()*.12f;
            p.opacity=dust?.28f:.05f+random()*.35f;p.renderAlpha=p.opacity;
            if(dust){const float azimuth=random()*2*pi,radius=.12f+random()*.20f;p.position+=side*(std::cos(azimuth)*radius)+course*(std::sin(azimuth)*radius);
                const float width=(.28f+random()*.2f)*2.5f,height=(.28f+random()*.2f)*2.5f;p.size={width,1,height};p.velocity=-course*(2+random()*2)+doriax::Vector3(0,.35f+random()*.35f,0);
            }else{
                const float depth=1.1f+random()*.4f,angle=random()*2*pi,radius=.42f+random()*.55f;
                const float halfY=std::tan(doriax::Angle::defaultToRad(camera_.getYFov())*.5f);
                p.cameraOffset={depth*halfY*camera_.getAspect()*radius*std::cos(angle),depth*halfY*radius*std::sin(angle),depth};
                if(random()<.6f)p.blur=float(10+std::min(3,int(random()*4))*5)/100.f;
                p.lineLength=haze?.25f+random()*.25f:6.f*(.22f+random()*.20f);
                p.size={haze?(p.blur>0?.064f:.016f):(p.blur>0?.096f:.024f),1,p.lineLength};
                p.velocity=-course*(haze?2+random()*2:3.5f+random()*3);
            }
            particles_.push_back(std::move(p));
        }
        return true;
    }
    for(int i=0;i<5&&particles_.size()<256&&ownerCount+i<96;++i){Particle p;p.owner=owner;p.color=color;p.position={float(position.x),float(position.y),float(position.z)};p.velocity={-motion.x*.25f+(random()-.5f)*2.5f,.3f+random()*1.3f,-motion.z*.25f+(random()-.5f)*2.5f};p.total=p.life=.18f+random()*.2f;
        p.shape=std::make_unique<doriax::Shape>(&scene_);p.shape->createBox(.012f,.012f,.10f+random()*.06f);p.shape->setReceiveLights(false);p.shape->setCastShadows(false);p.shape->setColor(float(color.x),float(color.y),float(color.z));p.shape->setPosition(p.position);particles_.push_back(std::move(p));}
    return true;
}
bool WorldView::equipModel(const std::string& owner,const std::string& prefab){
    if(!modelOwner_.empty()&&modelOwner_!=owner)return false;
    if(prefab.empty()){equipSlot(owner,"right","");weaponModel_.clear();modelOwner_.clear();modelPrefab_.clear();weaponKick_=0;return true;}
    const auto visual=mods_.visuals.find(prefab);if(visual==mods_.visuals.end()||visual->second.parts.size()>8)return false;
    if(visual->second.viewModel){if(!equipSlot(owner,"right",prefab))return false;weaponModel_.clear();modelOwner_=owner;modelPrefab_=prefab;return true;}
    std::vector<std::unique_ptr<doriax::Shape>> shapes;
    if(!visual->second.viewMesh.empty()){
        auto shape=std::make_unique<doriax::Shape>(&scene_);shape->createBox(.01f,.01f,.01f);
        auto& mesh=shape->getComponent<doriax::MeshComponent>();mesh.buffer.clearAll();mesh.indices.clear();mesh.buffer.addAttribute(doriax::AttributeType::POSITION,3);mesh.buffer.addAttribute(doriax::AttributeType::COLOR,4);
        auto* positions=mesh.buffer.getAttribute(doriax::AttributeType::POSITION);auto* colors=mesh.buffer.getAttribute(doriax::AttributeType::COLOR);
        for(const auto& v:visual->second.viewMesh){mesh.buffer.addVector3(positions,{v[0],v[1],v[2]});mesh.buffer.addVector4(colors,{v[3],v[4],v[5],1});}
        mesh.vertexCount=static_cast<unsigned>(visual->second.viewMesh.size());mesh.needUpdateBuffer=mesh.needUpdateAABB=true;shape->setFaceCulling(false);shape->setReceiveLights(false);shape->setCastShadows(false);shapes.push_back(std::move(shape));
    }else
    for(const auto& part:visual->second.parts){if(!part.texture.empty())return false;auto shape=std::make_unique<doriax::Shape>(&scene_);
        if(part.shape==VisualShape::box)shape->createBox(float(part.size.x),float(part.size.y),float(part.size.z));
        else if(part.shape==VisualShape::sphere)shape->createSphere(float(part.size.x*.5));else shape->createCylinder(float(part.size.x*.5),float(part.size.y));
        shape->setColor(part.color[0],part.color[1],part.color[2]);shape->setReceiveLights(false);shape->setCastShadows(false);shapes.push_back(std::move(shape));}
    weaponModel_=std::move(shapes);modelOwner_=owner;modelPrefab_=prefab;updateCamera();return true;
}
bool WorldView::showLabel(const std::string& owner,const OverlayLabel& label){
    const auto key=owner+":"+label.id;auto it=labels_.find(key);
    if(label.text.empty()){if(it!=labels_.end())labels_.erase(it);return true;}
    if(it!=labels_.end()&&it->second.style!=label.style){labels_.erase(it);it=labels_.end();}
    if(it==labels_.end()){
        if(labels_.size()>=128||std::count_if(labels_.begin(),labels_.end(),[&](const auto& p){return p.second.owner==owner;})>=8)return false;
        enableHud();Label widget;widget.owner=owner;widget.style=label.style;
        if(label.panel){auto image=[&](int width,int height){auto result=std::make_unique<doriax::Image>(&hudScene_);result->setSize(width,height);result->createImage();return result;};widget.background=image(210,48);widget.track=image(182,3);widget.fill=image(182,3);widget.background->setColor(.035f,.045f,.055f,.9f);widget.track->setColor(.14f,.18f,.22f,1);
            if(!label.style.empty()){
                const bool segmented=label.style=="segments",rank=label.style=="rank";
                widget.background->setSize(rank?210:320,rank?70:segmented?58:142);
                widget.background->setTexture("asset://ui/"+(segmented?std::string("segments"):rank?std::string("rank"):label.style)+".png");widget.background->setColor(1,1,1,1);
                if(segmented)for(int i=0;i<3;++i){auto part=image(86,12);widget.segments.push_back(std::move(part));}
            }}
        widget.text=std::make_unique<doriax::Text>(&hudScene_);widget.text->setFont(nc::hudFont());widget.text->setFontSize(label.style=="rank"?26:label.panel?14:18);widget.text->setMaxTextSize(512);it=labels_.emplace(key,std::move(widget)).first;
    }
    auto& w=it->second;w.time=0;w.hold=float(label.hold);w.fade=float(label.fade);w.source=label.text;w.text->setText(modLocalization::display(w.source));w.text->setColor(1,1,1,1);
    const auto anchor=label.anchor=="bottom_left"?doriax::AnchorPreset::BOTTOM_LEFT:label.anchor=="bottom_right"?doriax::AnchorPreset::BOTTOM_RIGHT:label.anchor=="top_right"?doriax::AnchorPreset::TOP_RIGHT:doriax::AnchorPreset::CENTER;
    w.text->setAnchorPreset(anchor);w.text->setPositionOffset({label.anchor=="bottom_left"?22.f:label.anchor=="center"?0.f:-22.f,label.anchor=="top_right"?24.f:label.anchor=="center"?-20.f:-24.f});
    if(w.background){const bool left=label.anchor=="bottom_left",top=label.anchor=="top_right";const float x=left?20.f:-20.f;
        w.background->setAnchorPreset(anchor);w.background->setPositionOffset({x,top?20.f:-20.f});
        w.text->setColor(.86f,.91f,.94f,1);w.text->setPositionOffset({left?34.f:-34.f,top?30.f:-50.f});
        for(auto* image:{w.track.get(),w.fill.get()}){image->setAnchorPreset(anchor);image->setPositionOffset({left?34.f:-34.f,top?62.f:-32.f});}
        w.fill->setWidth(std::max(1u,unsigned(182*label.value)));w.fill->setColor(float(label.color.x),float(label.color.y),float(label.color.z),label.value>0?1.f:0.f);
        if(!label.style.empty()){
            const bool segmented=label.style=="segments",rank=label.style=="rank";
            const float base=segmented?-24.f:-88.f;
            w.background->setPositionOffset({left?24.f:-24.f,top?24.f:base});
            w.text->setPositionOffset({left?40.f:-40.f,top?30.f:segmented?-72.f:-118.f});
            w.text->setColor(float(label.color.x),float(label.color.y),float(label.color.z),1);
            w.track->setPositionOffset({left?40.f:-40.f,top?84.f:base-12.f});
            w.fill->setPositionOffset({left?40.f:-40.f,top?84.f:base-12.f});
            w.track->setWidth(rank?182:278);w.fill->setWidth(std::max(1u,unsigned((rank?182:278)*label.value)));
            if(segmented){w.track->setAlpha(0);w.fill->setAlpha(0);for(std::size_t i=0;i<w.segments.size();++i){auto& part=w.segments[i];const float amount=std::max(0.f,std::min(1.f,float(label.value*3-i)));part->setAnchorPreset(anchor);part->setPositionOffset({40.f+float(i)*94.f,-42.f});part->setWidth(std::max(1u,unsigned(86*amount)));part->setColor(float(label.color.x),float(label.color.y),float(label.color.z),amount>0?1.f:0.f);}}
        }
    }return true;
}
void WorldView::impulsePlayer(Position p){if(bodyPaused_)return;playerBody_->applyImpulse({static_cast<float>(p.x),static_cast<float>(p.y),static_cast<float>(p.z)});playerBody_->activate();grounded_=false;}
void WorldView::enableHud() {
    if(hudReady_)return;hudReady_=true;
    // UISystem reads the scene camera while constructing text, before the first engine load.
    // HUD sprites/labels are passive; Workspace and gameplay route their input.
    hudScene_.setEnableUIEvents(false);hudScene_.load();
    auto make=[this](const std::string& text,int size,doriax::AnchorPreset anchor,float x,float y){auto t=std::make_unique<doriax::Text>(&hudScene_);t->setFont(nc::hudFont());t->setFontSize(size);t->setMaxTextSize(512);t->setText(text);t->setColor(1,1,1,.8f);t->setAnchorPreset(anchor);t->setPositionOffset({x,y});return t;};
    noticeText_=make("",16,doriax::AnchorPreset::TOP_LEFT,16,66);
    doriax::Engine::addSceneLayer(&hudScene_);
}
void WorldView::notify(const std::string& text){if(noticeText_){noticeSource_=text;noticeText_->setText(modLocalization::display(noticeSource_));noticeTime_=4;}}
void WorldView::attachWorkspace(Workspace& workspace){
    workspace_=&workspace;
    enableHud();workspace.cursorRay=[this](double x,double y){return cursorRay(x,y);};
    workspace.raycast=[this](Position o,Position d,double range,EntityId ignore){return raycastFrom(o,d,range,ignore);};
    workspaceView_=std::make_unique<WorkspaceView>(workspace,mods_,world_,scene_,hdrPipeline_->workspace);
}
bool WorldView::workspaceCarryWalk() const {
    return workspace_ && workspace_->carryControlsActive() && bodyInputEnabled() && !bodyPaused_ && anchorOwner_.empty();
}
void WorldView::updateWorkspaceCarryLook(float dt) {
    if (!cursorFree_ || !workspaceCarryWalk() || cameraDetached() || minecraftState_.attached) return;
    const float step=clampf(dt,0.f,.05f);
    const auto [x,y]=workspace_->carryLook(step);
    if (x==0 && y==0) return;
    yaw_-=float(x)*1.65f*step;
    pitch_=clampf(pitch_-float(y)*1.2f*step,-metrics::maxLookPitch,metrics::maxLookPitch);
    updateCamera();
}
void WorldView::updateWorkspace(){if(workspaceView_)workspaceView_->update();}
const BrowserWorkspace* WorldView::browser()const{return workspaceView_?workspaceView_->browser():nullptr;}
CursorRay WorldView::cursorRay(double x,double y)const{
    const auto eye=camera_.getPosition();auto forward=camera_.getTarget()-eye;forward.normalize();auto right=forward.crossProduct(camera_.getUp());right.normalize();auto up=right.crossProduct(forward);up.normalize();
    const double half=std::tan(doriax::Angle::defaultToRad(camera_.getYFov())*.5),width=std::max(1,doriax::Engine::getCanvasWidth()),height=std::max(1,doriax::Engine::getCanvasHeight());
    auto direction=forward+right*float((2*x/width-1)*half*camera_.getAspect())+up*float((1-2*y/height)*half);direction.normalize();
    return {{eye.x,eye.y,eye.z},{direction.x,direction.y,direction.z}};
}
AimHit WorldView::raycast(double requested) {
    auto d=camera_.getTarget()-camera_.getPosition();return raycastDirection({d.x,d.y,d.z},requested);
}
AimHit WorldView::raycastDirection(Position requestedDirection,double requested) {
    const auto p=camera_.getPosition();return raycastFrom({p.x,p.y,p.z},requestedDirection,requested);
}
AimHit WorldView::raycastFrom(Position origin,Position requestedDirection,double requested,EntityId ignore) {
    const float distance=static_cast<float>(requested);
    if(!playerBody_) return {};
    const doriax::Vector3 start(float(origin.x),float(origin.y),float(origin.z));
    doriax::Vector3 direction(float(requestedDirection.x),float(requestedDirection.y),float(requestedDirection.z));direction.normalize();
    auto* physics=scene_.getSystem<doriax::PhysicsSystem>()->getWorld3D();
    struct QueryFilter final:JPH::BodyFilter {JPH::BodyID player;const DoriaxPhysics& physics;EntityId ignored;
        QueryFilter(JPH::BodyID p,const DoriaxPhysics& f,EntityId i):player(p),physics(f),ignored(i){}
        bool ShouldCollide(const JPH::BodyID& id)const override{return id!=player&&(!ignored||physics.entityForBody(id)!=ignored);}
    } filter(playerBody_->getComponent<doriax::Body3DComponent>().body,physics_,ignore);
    JPH::RayCastResult hit;
    if(!physics->GetNarrowPhaseQuery().CastRay(JPH::RRayCast(JPH::RVec3(start.x,start.y,start.z),
          JPH::Vec3(direction.x*distance,direction.y*distance,direction.z*distance)),hit,{},{},filter)) return {false,0,{start.x+direction.x*distance,start.y+direction.y*distance,start.z+direction.z*distance},distance};
    const double length=distance*hit.mFraction;
    AimHit result{true,physics_.entityForBody(hit.mBodyID),{start.x+direction.x*length,start.y+direction.y*length,start.z+direction.z*length},length};
    JPH::BodyLockRead lock(physics->GetBodyLockInterface(),hit.mBodyID);if(lock.Succeeded()){const auto n=lock.GetBody().GetWorldSpaceSurfaceNormal(hit.mSubShapeID2,JPH::RVec3(result.position.x,result.position.y,result.position.z));result.normal={n.GetX(),n.GetY(),n.GetZ()};}return result;
}

AimHit WorldView::spherecastFrom(Position origin,Position requestedDirection,double requested,double radius,EntityId ignore){
    if(!playerBody_)return {};
    doriax::Vector3 direction(float(requestedDirection.x),float(requestedDirection.y),float(requestedDirection.z));direction.normalize();
    auto* physics=scene_.getSystem<doriax::PhysicsSystem>()->getWorld3D();
    struct QueryFilter final:JPH::BodyFilter {JPH::BodyID player;const DoriaxPhysics& physics;EntityId ignored;
        QueryFilter(JPH::BodyID p,const DoriaxPhysics& f,EntityId i):player(p),physics(f),ignored(i){}
        bool ShouldCollide(const JPH::BodyID& id)const override{return id!=player&&(!ignored||physics.entityForBody(id)!=ignored);}
    } filter(playerBody_->getComponent<doriax::Body3DComponent>().body,physics_,ignore);
    JPH::SphereShape sphere{float(radius)};
    const JPH::RShapeCast cast(&sphere,JPH::Vec3::sReplicate(1),JPH::RMat44::sTranslation(JPH::RVec3(origin.x,origin.y,origin.z)),JPH::Vec3(direction.x,direction.y,direction.z)*float(requested));
    JPH::ShapeCastSettings settings;settings.mReturnDeepestPoint=true;
    JPH::ClosestHitCollisionCollector<JPH::CastShapeCollector> collector;
    physics->GetNarrowPhaseQuery().CastShape(cast,settings,JPH::RVec3::sZero(),collector,{},{},filter);
    if(!collector.HadHit())return {false,0,{origin.x+direction.x*requested,origin.y+direction.y*requested,origin.z+direction.z*requested},requested};
    const auto& hit=collector.mHit;const auto point=hit.mContactPointOn2;auto n=-hit.mPenetrationAxis.NormalizedOr(JPH::Vec3::sAxisY());
    return {true,physics_.entityForBody(hit.mBodyID2),{point.GetX(),point.GetY(),point.GetZ()},requested*hit.mFraction,{n.GetX(),n.GetY(),n.GetZ()}};
}

void WorldView::updatePlayer(float dt) {
    surface::advance(&scene_,std::clamp(dt,0.f,.05f));
    if(environmentSkyPending_){
        environmentSkyPending_=false;
        if(environmentOwner_.empty()||!environment_.replaceRoom){
            createCeilingLight();
            if(!environmentOwner_.empty()){if(sky_)sky_->getComponent<doriax::SkyComponent>().visible=false;if(sunShafts_)sunShafts_->setEnabled(false);}
        }
        else if(environment_.sky){
            createOutdoorSky(environment_.sunPreset);
            if(sunShafts_)sunShafts_->setSunFillFalloff(environment_.sunFillFalloff,environment_.sunFillMinimum);
            scene_.setGlobalIllumination(float(environment_.ambient),{.95f,.98f,1.f});
        }
        camera_.getComponent<doriax::CameraComponent>().needUpdate=true;
        captureLightingBaseline();
    }
    if(environmentGIPending_){
        // Worker joins / GPU resource creation must not consume a mod's Lua
        // callback deadline. Coalesce requests and apply the final owner state.
        configureGI(requestedGI_);
        if(!environmentOwner_.empty())scene_.setGlobalIllumination(float(environment_.ambient),environment_.sky?doriax::Vector3(.95f,.98f,1.f):doriax::Vector3(1,.95f,.83f));
        captureLightingBaseline();
        std::cout<<"[WORLD_ENV] gi_transition="<<(!environmentOwner_.empty()&&environment_.replaceRoom?"custom_world":"session")<<'\n';
    }
    applyLightingProfile();
    if(minecraftState_.attached){
        updateCameraLean(dt,float(int(doriax::Input::isKeyPressed(D_KEY_D))-int(doriax::Input::isKeyPressed(D_KEY_A))),float(int(doriax::Input::isKeyPressed(D_KEY_W))-int(doriax::Input::isKeyPressed(D_KEY_S))));
        viewCamera_.setUp(-std::sin(cameraRoll_),std::cos(cameraRoll_),0);updatePresentation(dt);return;
    }
    updateLogicalLights(dt);
    if(worldGI_){
        std::vector<doriax::Shape*> shapes;
        std::vector<doriax::Entity> meshes,immutableMeshes;
        std::vector<unsigned> transientLights;
        if(worldGI_->wantsCapture(dt)){
            for(auto&s:room_)shapes.push_back(s.get());
            for(auto&s:lightFixture_)shapes.push_back(s.get());
            for(auto&object:objects_)for(auto&s:object.second)shapes.push_back(s.get());
            for(const auto&region:regions_)for(auto* m:{region.second.batch.get(),region.second.terrain.get()})if(m)meshes.push_back(m->getEntity());
            for(const auto& model:worldModels_)
                forEachModelMesh(scene_,*model.second,[&](doriax::Mesh& mesh){immutableMeshes.push_back(mesh.getEntity());});
            for(const auto&flash:flashes_)if(flash.second.light)transientLights.push_back(unsigned(flash.second.light->getEntity()));
            for(const auto&light:logicalLightObjects_)transientLights.push_back(unsigned(light.second->getEntity()));
        }
        worldGI_->update(dt,shapes,camera_,transientLights,meshes,logicalGILights_,immutableMeshes);
    }
    updatePresentation(dt);
    if (!playerBody_) return;
    if(!anchorOwner_.empty())updateAnchor();
    const bool roomFrame=environmentOwner_.empty()||!environment_.replaceRoom;
    if(roomFrame&&playerBody_->getPosition().y<-20.f) {
        rebuildPlayerCollider(crouched_,{0,playerRadius+capsuleHalfHeight(crouched_),0},doriax::Vector3::ZERO);
        cameraImpulseOffset_=cameraImpulseVelocity_=0;grounded_=true;
    }
    if(playerAvatar_)playerAvatar_->advanceMotion(dt,grounded_||bodyPaused_||!anchorOwner_.empty(),playerBody_->getLinearVelocity().y);
    updateDetachedCamera(dt);
    dt = clampf(dt, 0.0f, 0.05f);
    weaponKick_=std::max(0.f,weaponKick_-dt*9);
    for(auto it=flashes_.begin();it!=flashes_.end();){it->second.life-=dt;if(it->second.life<=0)it=flashes_.erase(it);else{it->second.light->setIntensity(it->second.intensity*std::min(1.f,it->second.life/.025f));++it;}}
    for(auto it=particles_.begin();it!=particles_.end();){it->life-=dt;if(it->life<=0){it=particles_.erase(it);continue;}if(it->generic){
            it->velocity.y-=it->gravity*dt;it->position+=it->velocity*dt;
            it->velocity*=std::exp(-dt*it->drag);
            if(it->generic==2&&roomFrame&&it->position.y<.015f){it->position.y=.015f;it->velocity.y=std::abs(it->velocity.y)*.2f;it->velocity.x*=.6f;it->velocity.z*=.6f;}
            ++it;continue;
        }if(it->viewSmoke){
            it->position+=it->velocity*dt;it->velocity.x*=std::exp(-dt*2);it->velocity.z*=std::exp(-dt*2);
            const float age=it->total-it->life,a=it->life/it->total;it->shape->setPosition(it->position);it->shape->setScale(1+age*2.2f);it->shape->setAlpha(it->opacity*a*std::min(1.f,age/.04f));
            auto n=-it->position;if(n.squaredLength()<.001f)n={0,0,-1};n.normalize();auto right=viewCamera_.getUp().crossProduct(n);if(right.squaredLength()<.001f)right={1,0,0};right.normalize();const auto z=right.crossProduct(n);const auto x=right*std::cos(it->cameraOffset.x)+z*std::sin(it->cameraOffset.x);it->shape->setRotation(doriax::Quaternion(x,n,x.crossProduct(n)));++it;continue;
        }if(it->impactSmoke||it->impactSpark){
            if(it->impactSpark)it->velocity.y-=dt*6;
            it->position+=it->velocity*dt;
            if(it->impactSmoke){it->velocity.x*=std::exp(-dt*2);it->velocity.z*=std::exp(-dt*2);}else if(roomFrame)it->position.y=std::max(.012f,it->position.y);
            ++it;continue;
        }if(it->slide){
            if(it->dust){it->position+=it->velocity*dt;if(roomFrame)it->position.y=std::max(.012f,it->position.y);}
            ++it;continue;
        }it->velocity.y-=dt*6;it->position+=it->velocity*dt;if(roomFrame)it->position.y=std::max(.012f,it->position.y);it->shape->setPosition(it->position);const float a=it->life/it->total;
        it->shape->setColor(float(it->color.x)*std::sqrt(a),float(it->color.y)*a,float(it->color.z)*a);++it;}
    refreshImpactBatches();
    refreshGenericParticles();
    const auto translations=modLocalization::revision();
    if(translationRevision_!=translations){
        translationRevision_=translations;
        if(noticeTime_>0&&noticeText_)noticeText_->setText(modLocalization::display(noticeSource_));
        for(auto& item:labels_)item.second.text->setText(modLocalization::display(item.second.source));
        for(auto* huds:{&modHuds_,&cachedHuds_})
            for(auto& hud:*huds)for(auto& widget:hud.second)
                if(widget.text)widget.text->setText(modLocalization::display(widget.layout.text));
    }
    if(noticeTime_>0&&(noticeTime_-=dt)<=0&&noticeText_)noticeText_->setText("");
    for(auto it=labels_.begin();it!=labels_.end();){auto& w=it->second;w.time+=dt;if(w.hold>0&&w.time>=w.hold+w.fade){it=labels_.erase(it);continue;}if(w.hold>0&&w.time>w.hold&&w.fade>0)w.text->setColor(1,1,1,std::max(0.f,1-(w.time-w.hold)/w.fade));++it;}
    const bool moving = bodyInputEnabled()&&(!cursorFree_||workspaceCarryWalk())&&(doriax::Input::isKeyPressed(D_KEY_W) || doriax::Input::isKeyPressed(D_KEY_S)
        || doriax::Input::isKeyPressed(D_KEY_A) || doriax::Input::isKeyPressed(D_KEY_D));
    const bool sprinting = moving && !crouched_ && !cursorFree_
        && (doriax::Input::isKeyPressed(D_KEY_LEFT_SHIFT) || doriax::Input::isKeyPressed(D_KEY_RIGHT_SHIFT));

    const float crouchTarget = crouched_ ? crouchedEyeHeight - standingEyeHeight : 0.0f;
    const float crouchSpring = crouchSpringFrequency * crouchSpringFrequency;
    const float crouchDamping = 2.0f * cameraSpringDamping * crouchSpringFrequency;
    crouchCameraVelocity_ += ((crouchTarget - crouchCameraOffset_) * crouchSpring
        - crouchDamping * crouchCameraVelocity_) * dt;
    crouchCameraOffset_ += crouchCameraVelocity_ * dt;

    // A lightly under-damped spring makes jump and landing dips feel weighted, then settle.
    const float springOmega = cameraSpringFrequency;
    const float springAcceleration = -springOmega * springOmega * cameraImpulseOffset_
        - 2.0f * cameraSpringDamping * springOmega * cameraImpulseVelocity_;
    cameraImpulseVelocity_ += springAcceleration * dt;
    cameraImpulseOffset_ += cameraImpulseVelocity_ * dt;

    const bool stepping = moving && grounded_;
    gaitBlend_ += (float(stepping) - gaitBlend_) * (1.0f - std::exp(-9.0f * dt));
    gaitSprintBlend_ += (float(sprinting && stepping) - gaitSprintBlend_) * (1.0f - std::exp(-8.0f * dt));
    if (stepping) {
        const float frequency = sprinting ? sprintGaitFrequency : walkGaitFrequency;
        gaitPhase_ = std::fmod(gaitPhase_ + 2.0f * pi * frequency * dt, 2.0f * pi);
    }
    updateCameraLean(dt,
        float(int(doriax::Input::isKeyPressed(D_KEY_D))-int(doriax::Input::isKeyPressed(D_KEY_A))),
        float(int(doriax::Input::isKeyPressed(D_KEY_W))-int(doriax::Input::isKeyPressed(D_KEY_S))));
    updateCamera();
}

void WorldView::updateCameraLean(float dt,float lateral,float forward){
    if(cursorFree_)lateral=forward=0;
    float target=0;
    if(motionOwner_=="ultrakill"&&!cursorFree_&&std::abs(lateral)>.01f){
        target=(lateral>0?1.f:-1.f)*(forward>0?3.f:4.5f)*pi/180.f;
    }
    // Exponential response reaches 90% in about 0.1 s without overshoot,
    // independent of the render frame rate. Roll does not move the eye or aim.
    const float blend=1-std::exp(-22.f*clampf(dt,0.f,.05f));
    cameraRoll_+=(target-cameraRoll_)*blend;
}

float WorldView::playerMass() const {
    if(bodyPaused_)return pausedMass_;
    return playerBody_ ? playerBody_->getMass() : 0.0f;
}

float WorldView::playerColliderHeight() const {
    return 2.0f * (playerRadius + capsuleHalfHeight(crouched_));
}

float WorldView::playerVerticalSpeed() const {
    return playerBody_ ? playerBody_->getLinearVelocity().y : 0.0f;
}

void WorldView::look(float mouseX, float mouseY) {
    if (!hasMouse_) {
        lastMouseX_ = mouseX;
        lastMouseY_ = mouseY;
        hasMouse_ = true;
        return;
    }

    const float dx = mouseX - lastMouseX_;
    const float dy = mouseY - lastMouseY_;
    lastMouseX_ = mouseX;
    lastMouseY_ = mouseY;

    if(cameraDetached()&&cameraMode_.mode=="free"){
        detachedYaw_-=dx*mouseSensitivity;detachedPitch_=clampf(detachedPitch_-dy*mouseSensitivity,-metrics::maxLookPitch,metrics::maxLookPitch);
        const doriax::Vector3 f(std::sin(detachedYaw_)*std::cos(detachedPitch_),std::sin(detachedPitch_),std::cos(detachedYaw_)*std::cos(detachedPitch_));
        detachedUp_=doriax::Vector3(-std::cos(detachedYaw_),0,std::sin(detachedYaw_)).crossProduct(f);updateCamera();return;
    }
    if(cameraDetached()&&!bodyInputEnabled())return;
    yaw_ -= dx * mouseSensitivity;
    pitch_ = clampf(pitch_ - dy * mouseSensitivity, -metrics::maxLookPitch, metrics::maxLookPitch);
    updateCamera();
}

void WorldView::resetMouseLook() {
    hasMouse_ = false;
}

void WorldView::updateCamera() {
    if (!playerBody_) return;

    const float cp = std::cos(pitch_);
    doriax::Vector3 forward(std::sin(yaw_) * cp, std::sin(pitch_), std::cos(yaw_) * cp);
    doriax::Vector3 right = horizontalRight(yaw_);
    const doriax::Vector3 bodyPosition = playerBody_->getPosition();
    const float halfHeight = playerRadius + capsuleHalfHeight(crouched_);
    const float footY = bodyPosition.y - halfHeight;
    const float crouchGaitScale = crouched_ ? 0.55f : 1.0f;
    const float eyeHeight = anchorOwner_.empty()?standingEyeHeight + crouchCameraOffset_
        + cameraImpulseOffset_:anchorEye_;
    doriax::Vector3 eyePosition(bodyPosition.x,footY + eyeHeight,bodyPosition.z);
    if(playerAvatar_)eyePosition=playerAvatar_->pose(eyePosition,footY,yaw_,pitch_,gaitPhase_,
        gaitBlend_*crouchGaitScale,gaitSprintBlend_,
        cameraDetached()||cameraMode_.mode=="follow"||modelSlots_.count("left")==0,
        cameraDetached()||cameraMode_.mode=="follow"||(modelSlots_.count("right")==0&&modelOwner_.empty()),
        !minecraftState_.attached);
    bodyEye_=eyePosition;bodyForward_=forward;bodyForward_.normalize();
    followDistance_=0;
    if(cameraMode_.mode=="follow"&&cameraMode_.distance>.23){
        const auto back=-bodyForward_;
        // Keep the near plane clear too, even beside a wall or low ceiling.
        const auto hit=spherecastFrom({eyePosition.x,eyePosition.y,eyePosition.z},{back.x,back.y,back.z},
                                      cameraMode_.distance,.19);
        followDistance_=float(std::max(0.0,hit.hit?hit.distance-.04:cameraMode_.distance));
        if(followDistance_>.23f)eyePosition+=back*followDistance_;
    }
    if(cameraDetached()){
        eyePosition=detachedPosition_;forward={std::sin(detachedYaw_)*std::cos(detachedPitch_),std::sin(detachedPitch_),std::cos(detachedYaw_)*std::cos(detachedPitch_)};
        right={-std::cos(detachedYaw_),0,std::sin(detachedYaw_)};
    }
    camera_.setPosition(eyePosition);
    camera_.setTarget(eyePosition + forward);
    const auto upright=right.crossProduct(forward);
    camera_.setUp(cameraDetached()?detachedUp_:upright*std::cos(cameraRoll_)+right*std::sin(cameraRoll_));
    viewCamera_.setUp(-std::sin(cameraRoll_),std::cos(cameraRoll_),0);
    const auto cameraUp=camera_.getUp(),screenRight=forward.crossProduct(cameraUp);
    const float halfY=std::tan(doriax::Angle::defaultToRad(camera_.getYFov())*.5f),halfX=halfY*camera_.getAspect();
    auto travel=playerBody_->getLinearVelocity();travel.y=0;const bool hasTravel=travel.squaredLength()>.01f;if(hasTravel)travel.normalize();
    for(auto& p:particles_)if(p.slide&&!p.dust){
        const float age=p.total-p.life,speed=p.velocity.length();
        // World-space streaks follow actual sliding, including strafing and steering.
        // Their camera-relative motion runs opposite to the player's travel.
        if(hasTravel)p.velocity=-travel*speed;
        auto axis=p.velocity;if(axis.squaredLength()<.001f)continue;axis.normalize();
        p.position=eyePosition+screenRight*p.cameraOffset.x+cameraUp*p.cameraOffset.y+forward*p.cameraOffset.z+axis*(age*speed);
        const float depth=(p.position-eyePosition).dotProduct(forward),safeDepth=.35f+std::abs(axis.dotProduct(forward))*p.lineLength*.5f;
        if(depth<safeDepth)p.position+=forward*(safeDepth-depth);
        auto normal=eyePosition-p.position;normal.normalize();auto across=normal.crossProduct(axis);
        if(across.squaredLength()<.001f)across=cameraUp.crossProduct(axis);
        if(across.squaredLength()<.001f)across=doriax::Vector3(1,0,0).crossProduct(axis);
        across.normalize();p.rotation=doriax::Quaternion(across,axis.crossProduct(across),axis);
        // Fade a streak if its projected segment would cover the aiming area.
        auto project=[&](doriax::Vector3 point){const auto v=point-eyePosition;const float z=std::max(.05f,v.dotProduct(forward));return doriax::Vector2(v.dotProduct(screenRight)/(z*halfX),v.dotProduct(cameraUp)/(z*halfY));};
        const auto a=project(p.position-axis*(p.lineLength*.5f)),b=project(p.position+axis*(p.lineLength*.5f));
        const float dx=b.x-a.x,dy=b.y-a.y,denom=dx*dx+dy*dy,t=denom>.000001f?std::clamp(-(a.x*dx+a.y*dy)/denom,0.f,1.f):0.f;
        const float distance=std::hypot(a.x+dx*t,a.y+dy*t),fade=std::clamp((distance-.22f)/.12f,0.f,1.f);
        p.renderAlpha=p.opacity*fade*fade*(3-2*fade);
    }
    refreshSlideBatches();
    if(!weaponModel_.empty()){
        for(auto& shape:weaponModel_)shape->setVisible(!externalView());
        const auto up=right.crossProduct(forward);
        const doriax::Quaternion rotation(-right,up,forward);
        const auto origin=eyePosition+right*.28f-up*(.21f+weaponKick_*.018f)+forward*(.72f-weaponKick_*.055f);
        const auto& parts=mods_.visuals.at(modelPrefab_).parts;
        if(!mods_.visuals.at(modelPrefab_).viewMesh.empty()){weaponModel_[0]->setPosition(origin);weaponModel_[0]->setRotation(rotation);}
        else for(std::size_t i=0;i<weaponModel_.size();++i){const auto& o=parts[i].offset;weaponModel_[i]->setPosition(origin+right*float(o.x)+up*float(o.y)+forward*float(o.z));weaponModel_[i]->setRotation(rotation);}
    }
    updateWorldHud();
}

void WorldView::installWorldModel(const EntityMetadata& entity,const std::string& prefab) {
    const auto& visual=mods_.visuals.at(prefab);
    if(!ensurePresentationCache())throw ModResourceError(entity.owner,"models/","world_model_cache_failed");
    auto cached=worldModelFiles_.find(visual.worldModel.get());
    if(cached==worldModelFiles_.end()){
        const auto path=modelCache_/("world-"+std::to_string(worldModelFiles_.size())+".glb");
        const auto& bytes=visual.worldModel->bytes;
        std::ofstream file(path,std::ios::binary);
        file.write(reinterpret_cast<const char*>(bytes.data()),bytes.size());
        file.close();
        if(!file)throw ModResourceError(entity.owner,"models/","world_model_cache_failed");
        cachedModels_.push_back(path);
        cached=worldModelFiles_.emplace(visual.worldModel.get(),path).first;
    }
    auto model=std::make_unique<doriax::Model>(&scene_);
    if(!model->loadGLTF(cached->second.generic_string()))throw ModResourceError(entity.owner,cached->second.generic_string(),"world_model_load_failed");
    auto configure=[this,&visual,&entity](doriax::Mesh& mesh){
        shaderSDK_->apply(mesh,entity.prefabId);
#ifndef NC_DORIAX_LEGACY
        mesh.setLodEnabled(entity.physics.motion==BodyMotion::staticBody
            &&visual.worldModel->clips.empty()&&!visual.waterSurface&&!mesh.isTransparent());
#endif
        mesh.setCastShadows(visual.waterSurface?false:visual.castShadows);
        mesh.setReceiveShadows(visual.waterSurface?false:visual.receiveShadows);mesh.setReceiveLights(true);
        if(visual.waterSurface){auto& component=mesh.getComponent<doriax::MeshComponent>();
            for(unsigned i=0;i<component.numSubmeshes;++i){auto& part=component.submeshes[i];part.material.name=surface::waterMaterial;part.overrideFields|=doriax::SubmeshOverride_MaterialName;}}
    };
    forEachModelMesh(scene_,*model,configure);
    if(visual.waterSurface)std::cout<<"[WATER_SURFACE] entity="<<entity.id<<" near_detail_m=2 far_detail_m=22\n";
    ModelPlayback playback;
    playback.state.prefab=prefab;
    if(!visual.worldAnimation.empty()){
        playback.state.clip=visual.worldAnimation;
        playback.animation.emplace(model->findAnimation(visual.worldAnimation));
        playback.animation->setLoop(true);
        model->playAnimation(visual.worldAnimation,0.f);
        std::cout<<"[WORLD_MODEL] looping="<<visual.worldAnimation<<" entity="<<entity.id<<'\n';
    }
    syncWorldPose(entity,playback,*model);
    // Commit only after the replacement and its default clip have loaded.
    auto chunk=entityChunks_.try_emplace(entity.id,ChunkVisibility{{},true}).first;
    model->setVisible(chunk->second.visible);
    objects_.try_emplace(entity.id);
    animatedModelPoses_.erase(entity.id);
    modelPoseDefaults_.erase(entity.id);
    playback_.insert_or_assign(entity.id,std::move(playback));
    worldModels_.insert_or_assign(entity.id,std::move(model));
    std::cout<<"[WORLD_MODEL] created entity="<<entity.id<<" prefab="<<prefab<<'\n';
}

void WorldView::syncWorldPose(const EntityMetadata& entity,ModelPlayback& playback,doriax::Model& model) {
    const auto& state=playback.state;
    const auto* body=entity.physics.enabled ? physics_.renderObject(entity.id) : nullptr;
    const auto& p=entity.position;
    const auto& q=entity.rotation;
    const auto position=body ? body->getPosition() : doriax::Vector3(float(p.x),float(p.y),float(p.z));
    const auto rotation=body ? body->getRotation() : doriax::Quaternion(float(q[0]),float(q[1]),float(q[2]),float(q[3]));
    const auto& offset=state.offset;
    const auto origin=position+rotation*doriax::Vector3(float(offset.x),float(offset.y),float(offset.z));
    const auto orientation=rotation*playback.localRotation;
    if(model.getPosition()!=origin)model.setPosition(origin);
    if(model.getRotation()!=orientation)model.setRotation(orientation);
    if(playback.dirty)model.setScale(float(state.scale));
}

void WorldView::sync(const World& world) {
    scenarioMedia_->sync();
    syncMaterials(world,true);
    for (auto it = objects_.begin(); it != objects_.end();) {
        if (world.entities().count(it->first) == 0) {
            std::cout << "[VIEW] removed entity=" << it->first << '\n';
            renderedEntities_.erase(it->first);
            entityChunks_.erase(it->first);
            playback_.erase(it->first);
            worldModels_.erase(it->first);
            modelPoseDefaults_.erase(it->first);
            animatedModelPoses_.erase(it->first);
            it = objects_.erase(it);
        } else ++it;
    }
    for (const auto& pair : world.entities()) {
        const auto& entity = pair.second;
        const bool terminalScreen=entity.prefabId=="terminal.physical_screen"&&!entity.physics.colliders.empty();
        const auto fitTerminalFrame=[&](doriax::Shape& mesh){
            if(!terminalScreen)return;
            const auto size=entity.physics.colliders.front().size;
            mesh.setScale({float(size.x/1.9),float(size.y/1.12),1});
        };
        if(entity.owner==BrowserWorkspace::owner&&entity.prefabId==BrowserWorkspace::prefab)continue;
        const auto visualIt = mods_.visuals.find(entity.prefabId);
        if (visualIt == mods_.visuals.end()) throw std::runtime_error("missing_visual_recipe: " + entity.prefabId);
        const auto& visual = visualIt->second;
        if (entity.sheet) {
            const auto previous = renderedEntities_.find(entity.id);
            if (previous == renderedEntities_.end() || previous->second.sheet != entity.sheet) {
                std::vector<std::unique_ptr<doriax::Shape>> parts;
                auto mesh = std::make_unique<doriax::Shape>(&scene_);
                makeSheetMesh(scene_, *mesh, entity);
                shaderSDK_->apply(*mesh, entity.prefabId);
                parts.push_back(std::move(mesh));
                playback_.erase(entity.id);
                worldModels_.erase(entity.id);
                modelPoseDefaults_.erase(entity.id);
                animatedModelPoses_.erase(entity.id);
                objects_.insert_or_assign(entity.id, std::move(parts));
            }
            auto& mesh = *objects_.at(entity.id).front();
            mesh.setPosition(float(entity.position.x), float(entity.position.y), float(entity.position.z));
            mesh.setRotation({float(entity.rotation[0]), float(entity.rotation[1]),
                              float(entity.rotation[2]), float(entity.rotation[3])});
            mesh.setColor(float(entity.color[0]), float(entity.color[1]), float(entity.color[2]));
            entityChunks_.insert_or_assign(entity.id, ChunkVisibility{visualChunks(entity, visual), true});
            renderedEntities_[entity.id] = entity;
            continue;
        }
        if(visual.worldModel){
            if(!worldModels_.count(entity.id))installWorldModel(entity,entity.prefabId);
            auto& playback=playback_.at(entity.id);
            auto& model=*worldModels_.at(entity.id);
            // Alpha changes even when this render frame has no new physics tick.
            syncWorldPose(entity,playback,model);
            const auto previous=renderedEntities_.find(entity.id);
            const bool appearance=previous==renderedEntities_.end() ||
                previous->second.color!=entity.color || previous->second.materialSerial!=entity.materialSerial;
            if(appearance || playback.dirty){
                forEachModelMesh(scene_,model,[&](doriax::Mesh& mesh){
                    mesh.setColor(float(entity.color[0]),float(entity.color[1]),float(entity.color[2]));
                    shaderSDK_->apply(mesh,entity.prefabId);
                });
            }
            if(appearance || playback.dirty || previous->second.position.x!=entity.position.x ||
                previous->second.position.y!=entity.position.y || previous->second.position.z!=entity.position.z ||
                previous->second.rotation!=entity.rotation){
                entityChunks_.at(entity.id).range=visualChunks(entity,mods_.visuals.at(playback.state.prefab));
                renderedEntities_.insert_or_assign(entity.id,entity);
                playback.dirty=false;
            }
            continue;
        }
        const auto existing = objects_.find(pair.first);
        if (existing != objects_.end()) {
            const auto previous = renderedEntities_.find(pair.first);
            const bool moved = previous == renderedEntities_.end()
                || previous->second.position.x != entity.position.x
                || previous->second.position.y != entity.position.y
                || previous->second.position.z != entity.position.z
                || previous->second.rotation != entity.rotation;
            if (previous != renderedEntities_.end()
                && (previous->second.position.x != entity.position.x
                    || previous->second.position.y != entity.position.y
                    || previous->second.position.z != entity.position.z
                    || previous->second.color != entity.color
                    || previous->second.rotation != entity.rotation
                    || previous->second.materialSerial != entity.materialSerial)) {
                auto& shapes = existing->second;
                for (std::size_t index = 0; index < shapes.size(); ++index) {
                    const auto& part = visual.parts[index];
                    const doriax::Quaternion rotation(static_cast<float>(entity.rotation[0]),
                        static_cast<float>(entity.rotation[1]), static_cast<float>(entity.rotation[2]),
                        static_cast<float>(entity.rotation[3]));
                    const auto offset = rotation * doriax::Vector3(static_cast<float>(part.offset.x),
                        static_cast<float>(part.offset.y), static_cast<float>(part.offset.z));
                    shapes[index]->setPosition(
                        static_cast<float>(entity.position.x) + offset.x,
                        static_cast<float>(entity.position.y) + offset.y,
                        static_cast<float>(entity.position.z) + offset.z);
                    shapes[index]->setRotation(rotation);
                    shapes[index]->setColor(part.color[0] * static_cast<float>(entity.color[0]),
                        part.color[1] * static_cast<float>(entity.color[1]),
                        part.color[2] * static_cast<float>(entity.color[2]));
                    shaderSDK_->apply(*shapes[index],entity.prefabId);
                }
                previous->second = entity;
            }
            if(terminalScreen)for(auto& shape:existing->second)fitTerminalFrame(*shape);
            if(previous==renderedEntities_.end()) renderedEntities_.emplace(pair.first,entity);
            if (moved) entityChunks_.at(pair.first).range = visualChunks(entity, visual);
            continue;
        }
        std::vector<std::unique_ptr<doriax::Shape>> parts;
        for (const auto& part : visual.parts) {
            auto shape = std::make_unique<doriax::Shape>(&scene_);
            if (part.shape == VisualShape::box)
                shape->createBox(static_cast<float>(part.size.x), static_cast<float>(part.size.y), static_cast<float>(part.size.z));
            else if (part.shape == VisualShape::sphere)
                shape->createSphere(static_cast<float>(part.size.x * 0.5));
            else
                shape->createCylinder(static_cast<float>(part.size.x * 0.5), static_cast<float>(part.size.y));
            const doriax::Quaternion rotation(static_cast<float>(entity.rotation[0]),
                static_cast<float>(entity.rotation[1]), static_cast<float>(entity.rotation[2]),
                static_cast<float>(entity.rotation[3]));
            const auto offset = rotation * doriax::Vector3(static_cast<float>(part.offset.x),
                static_cast<float>(part.offset.y), static_cast<float>(part.offset.z));
            shape->setPosition(static_cast<float>(entity.position.x) + offset.x,
                static_cast<float>(entity.position.y) + offset.y, static_cast<float>(entity.position.z) + offset.z);
            fitTerminalFrame(*shape);
            shape->setRotation(rotation);
            shape->setColor(part.color[0] * static_cast<float>(entity.color[0]),
                part.color[1] * static_cast<float>(entity.color[1]),
                part.color[2] * static_cast<float>(entity.color[2]));
            if (!part.texture.empty()) {
                std::vector<std::uint8_t> bytes;
                try { bytes = visual.files->readBytes(part.texture); }
                catch (const std::exception& e) {
                    throw ModResourceError(entity.prefabId.substr(0, entity.prefabId.find('.')),
                        visual.files->source() + "/" + part.texture, e.what());
                }
                doriax::TextureData texture(const_cast<unsigned char*>(bytes.data()),
                    static_cast<unsigned int>(bytes.size()));
                if (!texture.getData() || texture.getWidth() <= 0 || texture.getHeight() <= 0)
                    throw ModResourceError(entity.prefabId.substr(0, entity.prefabId.find('.')),
                        visual.files->source() + "/" + part.texture, "texture_decode_failed");
                shape->setTexture(visual.files->source() + "/" + part.texture, texture);
            }
            auto material = shape->getMaterial();
            material.metallicFactor = 0;
            material.roughnessFactor = 0.85f;
            shape->setMaterial(material);
            shaderSDK_->apply(*shape,entity.prefabId);
            shape->setReceiveLights(true);
            shape->setReceiveShadows(visual.receiveShadows);
            shape->setCastShadows(visual.castShadows);
            parts.push_back(std::move(shape));
        }
        objects_.emplace(entity.id, std::move(parts));
        renderedEntities_[entity.id] = entity;
        entityChunks_.emplace(entity.id, ChunkVisibility{visualChunks(entity, visual), true});
        std::cout << "[VIEW] created entity=" << entity.id << '\n';
    }
    syncMaterials(world,false);
    if(sunShafts_){
        sunShafts_->clearCasterSizes();
        if(balancedLighting())for(const auto& item:regions_){
            const auto& r=item.second;
            if(r.scatter)sunShafts_->setGrassReceiver(r.scatter->getEntity());
            if(r.scatterCasters)sunShafts_->setGrassReceiver(r.scatterCasters->getEntity());
        }
        if(playerAvatar_){
            const auto owner=playerAvatar_->part(PlayerAvatar::head).getEntity();
            for(unsigned i=0;i<PlayerAvatar::partCount;++i)
                sunShafts_->setShadowOwner(playerAvatar_->part(static_cast<PlayerAvatar::Part>(i)).getEntity(),owner);
        }
        auto sizeOf=[&](EntityId id){const auto& parts=mods_.visuals.at(renderedEntities_.at(id).prefabId).parts;
            doriax::Vector3 lo(std::numeric_limits<float>::max()),hi(std::numeric_limits<float>::lowest());
            for(const auto& part:parts){const float p[3]{float(part.offset.x),float(part.offset.y),float(part.offset.z)},s[3]{float(part.size.x),float(part.size.y),float(part.size.z)};
                lo.x=std::min(lo.x,p[0]-s[0]*.5f);lo.y=std::min(lo.y,p[1]-s[1]*.5f);lo.z=std::min(lo.z,p[2]-s[2]*.5f);
                hi.x=std::max(hi.x,p[0]+s[0]*.5f);hi.y=std::max(hi.y,p[1]+s[1]*.5f);hi.z=std::max(hi.z,p[2]+s[2]*.5f);}
            const auto extent=hi-lo;
            return std::max({extent.x,extent.y,extent.z});};
        for(const auto& item:objects_)if(!item.second.empty()){
            const auto size=sizeOf(item.first);
            const auto owner=item.second.front()->getEntity();
            for(const auto& part:item.second){
                sunShafts_->setCasterSize(part->getEntity(),size);
                sunShafts_->setShadowOwner(part->getEntity(),owner);
            }
        }
        for(const auto& item:worldModels_){const auto size=sizeOf(item.first);sunShafts_->setCasterSize(item.second->getEntity(),size);
            for(const auto& node:item.second->getComponent<doriax::ModelComponent>().meshNodesMapping){
                sunShafts_->setCasterSize(node.second,size);
                sunShafts_->setShadowOwner(node.second,item.second->getEntity());
            }
        }
    }
    updateChunkVisibility();
}
void WorldView::setRenderDistanceChunks(int radius) {
    chunks_.setRadius(radius);
    explicitRenderDistance_=true;
    updateChunkVisibility();
}
ChunkRange WorldView::visualChunks(const EntityMetadata& entity, const PrefabVisual& visual) const {
    Position minimum{std::numeric_limits<double>::infinity(), 0, std::numeric_limits<double>::infinity()};
    Position maximum{-std::numeric_limits<double>::infinity(), 0, -std::numeric_limits<double>::infinity()};
    const doriax::Quaternion rotation(static_cast<float>(entity.rotation[0]),
        static_cast<float>(entity.rotation[1]), static_cast<float>(entity.rotation[2]),
        static_cast<float>(entity.rotation[3]));
    const auto playback=playback_.find(entity.id);
    // Conservative bounds of every visual part, including rotated offsets and large objects.
    // These AABBs only control visibility; mass still uses actual collision-shape volume.
    for (const auto& part : visual.parts) {
        for (int x : {-1, 1}) for (int y : {-1, 1}) for (int z : {-1, 1}) {
            auto local = doriax::Vector3(
                static_cast<float>(part.offset.x + x * part.size.x * 0.5),
                static_cast<float>(part.offset.y + y * part.size.y * 0.5),
                static_cast<float>(part.offset.z + z * part.size.z * 0.5));
            if(playback!=playback_.end()){
                const auto& state=playback->second.state;
                local=playback->second.localRotation*(local*float(state.scale))+
                    doriax::Vector3(float(state.offset.x),float(state.offset.y),float(state.offset.z));
            }
            const auto corner=rotation*local;
            minimum.x = std::min(minimum.x, entity.position.x + corner.x);
            minimum.z = std::min(minimum.z, entity.position.z + corner.z);
            maximum.x = std::max(maximum.x, entity.position.x + corner.x);
            maximum.z = std::max(maximum.z, entity.position.z + corner.z);
        }
    }
    return chunksOverlapping(minimum, maximum);
}
void WorldView::updateChunkVisibility() {
    const auto p = camera_.getPosition();
    const bool mapDistance=!environmentOwner_.empty()&&environment_.viewDistance>0;
    float requested=mapDistance?float(environment_.viewDistance):float(chunks_.farClip());
    if(mapDistance&&explicitRenderDistance_)requested=std::min(requested,float(chunks_.radius()*metrics::chunkSide));
    const float limit=(mapDistance||explicitRenderDistance_)&&!graphicsPolicy().legacy?4096.f:graphicsPolicy().farClip;
    if(camera_.getFarClip()!=std::min(requested,limit))camera_.setFarClip(std::min(requested,limit));
    const float followRadius=environmentOwner_.empty()?0.f:float(environment_.shadowFollowRadius);
    if(sunShadow_&&ceilingLight_){
#ifndef NC_DORIAX_LEGACY
        // Cloud projection reads a single shadow map. Outdoor maps without it
        // can use Doriax's camera-fitted, blended cascades.
        const bool cascade=followRadius>0&&!environment_.clouds&&!graphicsPolicy().legacy;
        const unsigned count=cascade?3u:1u;
        if(ceilingLight_->getNumCascades()!=count){
            ceilingLight_->setNumCascades(count);
            ceilingLight_->setCascadeBlend(cascade);
            if(!cascade)
                ceilingLight_->setShadowCameraNearFar(.05f,std::min(160.f,std::max({roomHalfWidth*2,roomHalfDepth*2,roomHeight*2,40.f})));
            std::cout<<"[DORIAX_SHADOW] cascades="<<count<<" blend="<<cascade<<'\n';
        }
        if(cascade){
            const float distance=std::min(followRadius,camera_.getFarClip());
            if(ceilingLight_->getComponent<doriax::LightComponent>().shadowCameraNearFar.y!=distance)
                ceilingLight_->setShadowCameraNearFar(.05f,distance);
        }else
#endif
        sunShadow_->follow(p,followRadius);
    }
    // Room-sized volumetric/contact post effects cannot represent this mobile
    // near-field shadow volume. Keep ordinary shadow mapping, omit those effects.
    if(sunShafts_){
        sunShafts_->setEnabled(environmentOwner_.empty()||(environment_.sky&&environment_.shadowFollowRadius==0));
        sunShafts_->setCloudOrigin({float(coordinateOrigin_.x),float(coordinateOrigin_.y),float(coordinateOrigin_.z)});
    }
    const auto cameraChunk = chunkAt({p.x, p.y, p.z});
    const bool showRoom = chunks_.visible(chunksOverlapping({-roomHalfWidth+.0001,0,-roomHalfDepth+.0001},{roomHalfWidth-.0001,0,roomHalfDepth-.0001}), cameraChunk);
    if (showRoom != roomVisible_) {
        for (auto& shape : room_) shape->setVisible(showRoom);
        for (auto& shape : lightFixture_) shape->setVisible(showRoom);
        roomVisible_ = showRoom;
    }
    visibleEntities_ = 0;
    for (auto& pair : entityChunks_) {
        const bool show = chunks_.visible(pair.second.range, cameraChunk);
        if (show != pair.second.visible) {
            for (auto& shape : objects_.at(pair.first)) shape->setVisible(show);
            const auto model=worldModels_.find(pair.first);if(model!=worldModels_.end())model->second->setVisible(show);
            pair.second.visible = show;
        }
        if (show) ++visibleEntities_;
    }
}
bool WorldView::ready() {
    if(std::getenv("NC_WORKSPACE_DIAGNOSTIC")){static unsigned n=0;if(++n<10||n%120==0)std::cout<<"[WORLD_READY] world="<<scene_.getSystem<doriax::RenderSystem>()->isAllLoaded()<<" view="<<(!viewLayerReady_||viewScene_.getSystem<doriax::RenderSystem>()->isAllLoaded())<<" missing="<<doriax::ShaderPool::getMissingShaders().size()<<'\n';}
    return doriax::ShaderPool::getMissingShaders().empty()
        && scene_.getSystem<doriax::RenderSystem>()->isAllLoaded()
        && (!viewLayerReady_||viewScene_.getSystem<doriax::RenderSystem>()->isAllLoaded())
        && (!workspaceView_||workspaceView_->ready()) && scenarioMedia_->ready();
}
}
