#pragma once
#include "mods/ModRegistry.h"
#include "server/World.h"
#include "server/ChunkGrid.h"
#include "DoriaxPhysics.h"
#include "Scene.h"
#include "Camera.h"
#include "Object.h"
#include "object/physics/Body3D.h"
#include "Shape.h"
#include "Light.h"
#include "math/Vector3.h"
#include <memory>
#include <vector>
#include "client/EventHub.h"
#include <functional>
#include "client/GameplayHost.h"
#include "client/Workspace.h"
#include "object/ui/Text.h"
#include "object/ui/Image.h"
#include "object/Model.h"
#include "action/Animation.h"
#include "object/sound/Sound.h"
#include "session/SessionStore.h"
#include "gi/WorldGI.h"
#include "minecraft/BridgeSession.h"
#include "object/environment/Fog.h"
#include "object/environment/SkyBox.h"
#include "DirectionalShadowVolume.h"
#include "SunShafts.h"

namespace nc {
class TemporalAA;
class HdrPipeline;
class ShaderSDK;
class MaterialRenderer;
class PlayerAvatar;
class WorldGIRender;
class WorkspaceView;
class BrowserWorkspace;
class ScenarioMediaView;
class Workspace;
class WorldView {
public:
    WorldView(const ModRegistry& mods, World& world, RoomOptions room = {}, double sensitivity = 1);
    ~WorldView();
    void updatePlayer(float dt);
    void configureTAA(bool);
    void configureGI(gi::Config config);
    void setInternalResolution(unsigned width,unsigned height,bool enabled){scene_.setFixedResolutionSize(width,height);scene_.setFixedResolutionEnabled(enabled);}
    void setScaledResolution(unsigned width,unsigned height){
        scene_.setFixedResolutionFilter(doriax::TextureFilter::LINEAR);
        setInternalResolution(width,height,true);
    }
    void fixedUpdatePlayer(float dt);
    bool jump();
    void setCrouched(bool crouched);
    void look(float mouseX, float mouseY);
    void resetMouseLook();
    void sync(const World& world);
    bool ready();
    bool isGrounded() const { return grounded_; }
    bool isCrouched() const { return crouched_; }
    float playerMass() const;
    float playerColliderHeight() const;
    float playerVerticalSpeed() const;
    std::size_t visibleEntities() const { return visibleEntities_; }
    void setRenderDistanceChunks(int radius);
    int renderDistanceChunks() const { return chunks_.radius(); }
    void setPlayerEventSink(std::function<void(const std::string&,EventData)> sink) { playerEventSink_=std::move(sink); }
    EntityId interactionTarget(float distance = 3.0f);
    PlayerSave savePlayer() const;
    void restorePlayer(const PlayerSave& player);
    PlayerContext playerContext() const;
    AimHit raycast(double distance);
    AimHit raycastDirection(Position direction,double distance);
    AimHit raycastFrom(Position origin,Position direction,double distance,EntityId ignore=0);
    bool showBeam(const std::string& owner,const BeamEffect& beam);
    void impulsePlayer(Position impulse);
    void enableHud();
    void notify(const std::string& text);
    bool configureMotion(const std::string& owner,double speed,double ground,double air);
    bool setPlayerVelocity(const std::string& owner,Position velocity);
    bool showLabel(const std::string& owner,const OverlayLabel& label);
    void cleanupMod(const std::string& owner);
    bool equipModel(const std::string& owner,const std::string& prefab);
    bool visualEffect(const std::string& owner,const std::string& kind,Position position,Position color);
    bool emitParticles(const std::string&,const ParticleEmission&);
    bool equipSlot(const std::string& owner,const std::string& slot,const std::string& prefab);
    bool animateSlot(const std::string& owner,const std::string& slot,const std::string& clip);
    bool showHud(const std::string& owner,const std::string& path);
    bool updateWidget(const std::string& owner,const HudUpdate& update);
    void updateWorldHud();
    bool configureController(const std::string& owner,double gravity);
    bool playSound(const std::string& owner,const std::string& resource,double volume);
    bool changeHealth(const std::string& owner,double amount);
    bool setZoom(const std::string& owner,double factor);
    GameplayHost gameplayHost();
    bool setCameraMode(const std::string& owner,const CameraMode& mode);
    CameraState cameraState()const;
    bool setAvatarPose(const std::string& owner,const AvatarPose* pose);
    void startModelPoseFrame();
    void blendAnimatedModelPoses();
    bool bodyInputEnabled()const { return cameraOwner_.empty()||cameraMode_.bodyControl; }
    bool cameraDetached()const { return !cameraOwner_.empty()&&cameraMode_.mode!="follow"; }
    bool externalView() const { return cameraDetached()||followDistance_>.23f; }
    bool setWorldLight(const std::string& owner,const std::string& id,Position,Position,double,double);
    bool removeWorldLight(const std::string& owner,const std::string& id);
    void updateLogicalLights(float dt);
    void cleanupLogicalLights(const std::string& owner);
    void restoreLighting(const lighting::LightingSave&,const std::string& authority);
    lighting::LightingSave saveLighting()const;
    bool setLightingProfile(const std::string&,const lighting::Profile*);
    void applyLightingProfile();
    void captureLightingBaseline();
    AimHit spherecastFrom(Position origin,Position direction,double distance,double radius,EntityId ignore=0);
    bool showProjectile(const std::string& owner,const std::string& id,const std::string& prefab,Position,Position);
    bool emitModelSmoke(const std::string& owner,const std::string& slot,const std::string& node,const std::string& texture,Position color);
    void setCursorFree(bool free){cursorFree_=free;}
    void attachWorkspace(Workspace& workspace);
    void updateWorkspaceCarryLook(float dt);
    void updateWorkspace();
    const BrowserWorkspace* browser() const;
    CursorRay cursorRay(double x,double y)const;
    void updateMinecraft(minecraft::BridgeSession& bridge);
    void presentMinecraft(minecraft::BridgeSession& bridge);
    bool minecraftAttached()const{return minecraftState_.attached;}
    bool setRegion(const std::string& owner,const StaticRegion& region);
    bool removeRegion(const std::string& owner,const std::string& id);
    bool setEnvironment(const std::string& owner,const WorldEnvironment* environment);
    bool teleportPlayer(const std::string& owner,Position feet);
    bool anchorPlayer(const std::string& owner,EntityId target,Position offset,double eye,
                      std::optional<double> yawDegrees=std::nullopt);
    bool shiftOrigin(const std::string& owner,Position delta);
private:
    void syncMaterials(const World&,bool before);
    bool prepareProjectileBatch(const std::string& owner,const std::string& prefab);
    void refreshProjectileBatches();
    void prepareImpactBatches();
    void refreshImpactBatches();
    void refreshGenericParticles();
    void prepareSlideBatches();
    void refreshSlideBatches();
    friend void verifyPhysics(WorldView& view);
    friend void verifyWorkspacePhysics(WorldView& view,Workspace& workspace);
    friend void verifyWorkspaceCleanup(WorldView& view);
    friend void spawnPhysicsRenderFixtures(WorldView& view);
    friend void verifyPhysicsRendering(WorldView& view);
    friend void verifyRoomGraphics(WorldView& view);
    friend void prepareGICapture(WorldView& view);
    friend void turnGICamera(WorldView& view);
    friend void verifyGICapture(WorldView& view,bool enabled);
    friend void verifyLightRegistry(WorldView&,bool);
    friend void verifyLightingPersistence(WorldView&);
    friend void verifyHdrPipeline(WorldView&);
    friend void verifySurfaceSDK(WorldView&,bool);
    friend void verifyPlayerAvatar(WorldView&);
    friend void preparePlayerAvatarCapture(WorldView&,const std::string&);
    friend void verifyFixedCameraInput(WorldView&,class ClientBridge&);
    friend void verifyCameraAnimationMods(WorldView&,class ClientBridge&,int);
    friend void verifyMaterials(WorldView&,class ClientBridge&,int);
    friend void verifyCustomGICapture(WorldView&);
    friend void verifyContactEvents(WorldView& view);
    friend void verifySandbox(WorldView& view);
    friend void verifyUltrakill(WorldView& view);
    friend void verifySessionWorld(WorldView& view,RoomOptions room,double sensitivity);
    friend void verifyShadowStability(WorldView&,int);
    friend void prepareGraphicsCapture(WorldView& view);
    friend void prepareLightingCapture(WorldView& view,bool shadows,double bias);
    friend void updateLightingCaptureCamera(WorldView& view);
    void createRoom();
    void createCeilingLight();
    void createOutdoorSky(int sunPreset=-1);
    void createPlayer();
    void rebuildPlayerCollider(bool crouched, doriax::Vector3 position,
                               doriax::Vector3 velocity);
    void updateCamera();
    void updateCameraLean(float dt, float lateral, float forward);
    void updateDetachedCamera(float dt);
    void pauseBody(bool paused);
    ChunkRange visualChunks(const EntityMetadata& entity, const PrefabVisual& visual) const;
    void updateChunkVisibility();
    void updatePresentation(float dt);
    void preparePresentation();

    const ModRegistry& mods_;
    World& world_;
    RoomOptions roomOptions_;
    float roomHalfWidth, roomHalfDepth, roomHeight, mouseSensitivity;
    // Destruction is reverse declaration order: owned Shapes -> camera -> Scene.
    // No raw Doriax handles cross into World or Lua; unique_ptr also avoids copying owners.
    doriax::Scene scene_;
    doriax::Scene hudScene_;
    doriax::Scene viewScene_;
    doriax::Scene minecraftScene_;
    std::unique_ptr<doriax::Image> minecraftImage_;
    doriax::TextureRender* minecraftTexture_=nullptr;
    minecraft::Snapshot minecraftState_;
    bool minecraftLayer_=false;
    unsigned minecraftWidth_=0,minecraftHeight_=0;
    doriax::Camera viewCamera_;
    doriax::Camera camera_;
    DoriaxPhysics physics_;
    std::unique_ptr<TemporalAA> temporalAA_;
    std::unique_ptr<HdrPipeline> hdrPipeline_;
    std::unique_ptr<ShaderSDK> shaderSDK_;
    std::unique_ptr<MaterialRenderer> materialRenderer_;
    std::unique_ptr<WorldGIRender> worldGI_;
    Workspace* workspace_=nullptr;
    bool workspaceCarryWalk() const;
    std::unique_ptr<WorkspaceView> workspaceView_;
    std::unique_ptr<ScenarioMediaView> scenarioMedia_;
    std::unique_ptr<PlayerAvatar> playerAvatar_;
    std::vector<std::unique_ptr<doriax::Shape>> room_;
    struct RegionRender {std::string owner;std::unique_ptr<doriax::Shape> batch,terrain,scatter,scatterCasters;std::vector<std::unique_ptr<doriax::Object>> colliders;};
    std::map<std::string,RegionRender> regions_;
    std::string environmentOwner_;
    WorldEnvironment environment_;
    Position coordinateOrigin_;
    bool environmentSkyPending_=false;
    bool environmentGIPending_=false;
    PlayerSave environmentPlayer_;
    std::unique_ptr<doriax::Fog> worldFog_;
    gi::Config requestedGI_;
    std::string anchorOwner_;EntityId anchorTarget_=0;Position anchorOffset_;float anchorEye_=.95f;Position anchorSafeFeet_;
    void updateAnchor();bool releaseAnchor(const std::string& owner,bool force=false);bool canStand(Position feet);
    std::unique_ptr<doriax::Light> ceilingLight_;
    std::unique_ptr<DirectionalShadowVolume> sunShadow_;
    std::unique_ptr<SunShafts> sunShafts_;
    std::array<std::vector<unsigned char>,6> skyPixels_;
    std::unique_ptr<doriax::SkyBox> sky_;
    std::vector<std::unique_ptr<doriax::Shape>> lightFixture_;
    std::map<EntityId, std::vector<std::unique_ptr<doriax::Shape>>> objects_;
    std::map<EntityId, std::unique_ptr<doriax::Model>> worldModels_;
    struct ModelPlayback {
        VisualState state;
        doriax::Quaternion localRotation{1,0,0,0};
        std::optional<doriax::Animation> animation;
        bool dirty = true;
    };
    std::map<EntityId,ModelPlayback> playback_;
    void installWorldModel(const EntityMetadata&,const std::string& prefab);
    void syncWorldPose(const EntityMetadata&,ModelPlayback&,doriax::Model&);
    const char* worldVisual(EntityId,const VisualCommand&,VisualState&);
    struct ModelPoseDefaults {
        std::map<std::string,float> morphs;
        std::map<std::string,doriax::Quaternion> rotations;
        std::map<std::string,doriax::Vector3> translations;
    };
    std::map<EntityId,ModelPoseDefaults> modelPoseDefaults_;
    struct AnimatedModelPose {
        ModelPoseKind kind{};
        Position value{};
        bool applied=false;
        float weight=0;
        doriax::Quaternion rotation;
        doriax::Vector3 position;
    };
    std::map<EntityId,std::map<std::pair<ModelPoseKind,std::string>,AnimatedModelPose>> animatedModelPoses_;
    const char* setModelPose(EntityId,ModelPoseKind,const std::string&,std::optional<Position>);
    std::map<EntityId, EntityMetadata> renderedEntities_;
    struct ChunkVisibility { ChunkRange range; bool visible = true; };
    std::map<EntityId, ChunkVisibility> entityChunks_;
    ChunkGrid chunks_;
    bool explicitRenderDistance_=false;
    std::size_t visibleEntities_ = 0;
    bool roomVisible_ = true;
    std::unique_ptr<doriax::Object> playerBodyObject_;
    std::unique_ptr<doriax::Body3D> playerBody_;
    float yaw_ = 3.14159265f;
    float pitch_ = 0.0f;
    std::string cameraOwner_,avatarOwner_;
    CameraMode cameraMode_;
    float followDistance_=0;
    doriax::Vector3 detachedPosition_,detachedUp_{0,1,0},bodyEye_,bodyForward_{0,0,-1},pausedVelocity_;
    float detachedYaw_=0,detachedPitch_=0,pausedGravity_=1,pausedMass_=72;
    doriax::BodyType pausedType_=doriax::BodyType::DYNAMIC;
    bool bodyPaused_=false;
    float lastMouseX_ = 0.0f;
    float lastMouseY_ = 0.0f;
    float gaitPhase_ = 0.0f;
    float gaitBlend_ = 0.0f;
    float gaitSprintBlend_ = 0.0f;
    float cameraRoll_ = 0.0f;
    float crouchCameraOffset_ = 0.0f;
    float crouchCameraVelocity_ = 0.0f;
    float cameraImpulseOffset_ = 0.0f;
    float cameraImpulseVelocity_ = 0.0f;
    bool hasMouse_ = false;
    bool crouched_ = false;
    bool grounded_ = true;
    std::function<void(const std::string&,EventData)> playerEventSink_;
    bool wasMoving_ = false;
    std::unique_ptr<doriax::Text> noticeText_;
    float noticeTime_=0;
    std::string noticeSource_;
    std::uint64_t translationRevision_=0;
    bool hudReady_=false,cursorFree_=false;
    std::string motionOwner_;
    float modSpeed_=0,modGround_=12,modAir_=3;
    bool manualController_=false;
    float controllerGravity_=24;
    struct Label {std::string owner,source;std::unique_ptr<doriax::Image> background,track,fill;std::unique_ptr<doriax::Text> text;std::string style;std::vector<std::unique_ptr<doriax::Image>> segments;float time=0,hold=0,fade=0;};
    std::map<std::string,Label> labels_;
    std::string modelOwner_,modelPrefab_;
    std::vector<std::unique_ptr<doriax::Shape>> weaponModel_;
    struct Particle {unsigned generic=0;float gravity=0,drag=0,expansion=1;std::string owner;std::unique_ptr<doriax::Shape> shape;doriax::Vector3 position,velocity,cameraOffset,size{1,1,1};doriax::Quaternion rotation;float life=0,total=0,opacity=1,renderAlpha=1,blur=0,lineLength=0;Position color;bool dust=false,slide=false,haze=false,viewSmoke=false,impactSpark=false,impactSmoke=false;};
    struct ProjectileVisual {std::string owner,prefab;std::unique_ptr<doriax::Model> model;doriax::Vector3 position;doriax::Quaternion rotation;bool batched=false;float life=.15f;};
    std::map<std::string,ProjectileVisual> projectiles_;
    struct ProjectileBatch {std::string owner;std::unique_ptr<doriax::Model> model;};
    std::map<std::string,ProjectileBatch> projectileBatches_;
    std::unique_ptr<doriax::Shape> impactSparkBatch_,impactSmokeBatch_,gritBatch_,rippleBatch_,bubbleBatch_;
    std::array<std::unique_ptr<doriax::Shape>,5> slideLineBatches_;
    std::unique_ptr<doriax::Shape> slideDustBatch_;
    struct Flash {std::unique_ptr<doriax::Light> light;float life=0,intensity=150;};
    std::vector<Particle> particles_;
    std::map<std::string,Flash> flashes_;
    std::map<std::string,std::unique_ptr<doriax::Light>> modLights_;
    lighting::LightRegistry lightRegistry_;
    lighting::LightSelector lightSelector_;
    std::map<std::uint64_t,std::unique_ptr<doriax::Light>> logicalLightObjects_;
    std::map<std::uint64_t,lighting::LightAllocation> lightAllocations_;
    std::vector<gi::Light> logicalGILights_;
    lighting::LightLimits lightLimits_;
    double lightClock_=0;
    std::string lightingAuthority_;
    std::optional<lighting::OwnedProfile> lightingProfile_;
    bool lightingProfileDirty_=false;
    float profileBaseAmbient_=.08f,profileBaseSunIntensity_=0;
    doriax::Vector3 profileBaseAmbientColor_{.8f,.86f,.94f},profileBaseSunColor_{1,1,1};
    doriax::Vector4 profileBaseBackground_{.035f,.038f,.042f,1};
    float weaponKick_=0;
    unsigned particleSeed_=1;
    struct ModelSlot {std::string owner,prefab,clip;std::shared_ptr<doriax::Model> model;double remaining=0;bool transient=false;};
    std::map<std::string,ModelSlot> modelSlots_;
    std::map<std::string,std::shared_ptr<doriax::Model>> modelPool_;
    struct HudWidget {std::shared_ptr<doriax::Image> group;double fillValue=1,alpha=1,entrance=0;std::array<float,3> color{1,1,1};HudElement layout;std::unique_ptr<doriax::Image> clip,image;std::unique_ptr<doriax::Text> text;};
    std::map<std::string,std::vector<HudWidget>> modHuds_;
    std::map<std::string,std::vector<HudWidget>> cachedHuds_;
    std::map<std::string,std::string> hudPaths_;
    std::filesystem::path modelCache_;
    std::map<const ViewModelResource*,std::filesystem::path> worldModelFiles_;
    bool ensurePresentationCache();
    std::vector<std::filesystem::path> cachedModels_;
    bool viewLayerReady_=false;
    struct Beam {std::string owner;std::unique_ptr<doriax::Shape> shape;float remaining=0,total=0;};
    std::vector<Beam> beams_;
    std::map<std::string,std::unique_ptr<doriax::Sound>> sounds_;
    float health_=100,hardDamage_=0,hardDamageDelay_=0;
    float zoom_=1,zoomTarget_=1;
};
}
