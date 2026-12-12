#pragma once
#include "server/Spawn.h"
#include "ScenarioMedia.h"
#include "WorldExtension.h"
#include "lighting/LightingProfile.h"
#include "PlayerPresentation.h"
#include <functional>
#include <optional>
namespace nc {
struct SessionContext {std::string id,worldType="standard",worldPreset;bool restored=false;int renderDistanceChunks=-1;};
struct PlayerContext {Position eye,direction,position,velocity;double mass=72;bool crouched=false;
    bool grounded=false,jump=false,sprint=false,primary=false,secondary=false,cursor=false;Position wish;Position bounds{8,5,8};Position wallNormal,feet;double health=100,hardDamage=0;Position worldFeet;};
struct OverlayLabel {std::string id,text,anchor;double hold=0,fade=0;bool panel=false;double value=0;Position color{.1,.8,1};std::string style;};
struct AimHit {bool hit=false;EntityId entity=0;Position position;double distance=0;Position normal;};
struct BeamEffect {Position from,to,color;double width=.02,life=.08;};
struct HudUpdate {std::string id,text;double value=1,alpha=1;Position color{1,1,1};};
struct ParticleEmission {std::string kind="dust";Position position,velocity,spread,color{.7,.7,.7};
    unsigned count=12,seed=0;double size=.2,life=1,opacity=.4,drag=1,gravity=0,expansion=1;};
enum class ModelPoseKind { morph, morphOffset, boneRotation, boneTranslation };
enum class VisualOperation { state, transform, play, variant };
struct VisualCommand {
    VisualOperation operation = VisualOperation::state;
    std::string name;
    Position offset{}, degrees{};
    double scale = 1, fade = 0;
    bool loop = true;
};
struct VisualState {
    std::string prefab, clip;
    Position offset{}, degrees{}, position{};
    std::array<double,4> rotation{1,0,0,0};
    double scale = 1, time = 0, weight = 0;
    bool loop = true, playing = false;
};
struct GameplayHost {
    std::function<PlayerContext()> player;
    std::function<AimHit(double)> raycast;
    std::function<void(Position)> playerImpulse;
    std::function<void(const std::string&)> notify;
    std::function<bool(const std::string&,double,double,double)> motion;
    std::function<bool(const std::string&,Position)> velocity;
    std::function<bool(const std::string&,const OverlayLabel&)> label;
    std::function<void(const std::string&)> cleanup;
    std::function<bool(const std::string&,const std::string&)> equip;
    std::function<AimHit(Position,double)> aimRay;
    std::function<bool(const std::string&,const std::string&,Position,Position)> effect;
    std::function<bool(const std::string&,const ParticleEmission&)> particles;
    std::function<bool(const std::string&,const std::string&,const std::string&)> slot;
    std::function<bool(const std::string&,const std::string&,const std::string&)> animation;
    std::function<bool(const std::string&,const std::string&)> hud;
    std::function<bool(const std::string&,const HudUpdate&)> widget;
    std::function<bool(const std::string&,double)> controller;
    std::function<AimHit(Position,Position,double,EntityId)> rayFrom;
    std::function<bool(const std::string&,const BeamEffect&)> beam;
    std::function<bool(const std::string&,const std::string&,double)> sound;
    std::function<bool(const std::string&,double)> health;
    std::function<AimHit(Position,Position,double,double,EntityId)> sphereFrom;
    std::function<bool(const std::string&,const std::string&,const std::string&,Position,Position)> projectile;
    std::function<bool(const std::string&,const std::string&,const std::string&,const std::string&,Position)> smoke;
    std::function<bool(const std::string&,double)> zoom;
    std::function<bool(const std::string&,const std::string&,Position,Position,double,double)> light;
    std::function<bool(const std::string&,const std::string&)> removeLight;
    std::function<lighting::LightResult(const std::string&,const std::string&,const lighting::LightDesc&)> lightCreate;
    std::function<bool(const std::string&,lighting::LightHandle,const lighting::LightDesc&)> lightUpdate;
    std::function<bool(const std::string&,lighting::LightHandle)> lightRemove;
    std::function<std::optional<lighting::LightStatus>(const std::string&,lighting::LightHandle)> lightGet;
    std::function<lighting::LightLimits(const std::string&)> lightLimits;
    std::function<std::vector<lighting::LogicalLight>(const std::string&)> lightList;
    std::function<bool(const std::string&,const lighting::Profile*)> lightProfile;
    std::function<lighting::ProfileStatus()> lightProfileGet;
    std::function<bool(const std::string&,const StaticRegion&)> region;
    std::function<bool(const std::string&,const std::string&)> removeRegion;
    std::function<bool(const std::string&,const WorldEnvironment*)> environment;
    std::function<bool(const std::string&,Position)> teleport;
    std::function<bool(const std::string&,EntityId,Position,double,std::optional<double>)> anchor;
    std::function<bool(const std::string&,Position)> shiftOrigin;
    std::function<bool(const std::string&,const CameraMode&)> cameraSet;
    std::function<CameraState()> cameraGet;
    std::function<bool(const std::string&,const AvatarPose*)> avatarPose;
    ScenarioMediaHost scenarioMedia;
    std::function<const char*(EntityId,const VisualCommand&,VisualState&)> worldVisual;
    std::function<const char*(EntityId,ModelPoseKind,const std::string&,std::optional<Position>)> modelPose;
};
}
