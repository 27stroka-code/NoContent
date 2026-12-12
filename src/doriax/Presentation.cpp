#include "color/Color.h"
#include "ModelMeshes.h"
#include "WorldView.h"
#include "ScenarioMediaView.h"
#include "platform/GraphicsCapabilities.h"
#include "platform/Launcher.h"
#include "platform/ModLocalization.h"
#include "Engine.h"
#include "util/Angle.h"
#include "texture/TextureData.h"
#include "component/ModelComponent.h"
#include "component/UIComponent.h"
#include "subsystem/MeshSystem.h"
#include "subsystem/ActionSystem.h"
#include "subsystem/RenderSystem.h"
#include "component/SkinComponent.h"
#include "WorldGIRender.h"
#include "HdrPipeline.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <cstdlib>
#include <iostream>

namespace nc {
bool WorldView::ensurePresentationCache(){
    if(!modelCache_.empty())return true;
    const auto base=std::filesystem::temp_directory_path();const auto nonce=std::chrono::steady_clock::now().time_since_epoch().count();
    for(unsigned i=0;i<100;++i){auto p=base/("nocontent-viewmodels-"+std::to_string(nonce)+"-"+std::to_string(i));if(std::filesystem::create_directory(p)){modelCache_=p;return true;}}
    return false;
}
void WorldView::preparePresentation(){
    prepareImpactBatches();
    prepareSlideBatches();
    for(const auto& mod:mods_.ordered){
        for(const auto& id:mod.content){const auto it=mods_.visuals.find(id);if(it!=mods_.visuals.end()&&it->second.viewModel){std::cout<<"[PRESENTATION] loading "<<id<<std::endl;if(it->second.viewModel->batchableProjectile){if(!prepareProjectileBatch(mod.id,id))throw std::runtime_error("projectile_batch_load_failed: "+id);}else{if(!equipSlot(mod.id,"right",id))throw std::runtime_error("view_model_load_failed: "+id);equipSlot(mod.id,"right","");}}}
        if(mod.files->exists("ui/hud.json")){showHud(mod.id,"ui/hud.json");showHud(mod.id,"");}
        unsigned count=0;
        for(const auto& name:mod.files->files())if(presentationPath(name,"audio/")&&name.size()>4&&name.substr(name.size()-4)==".wav"&&count++<16){
            const auto bytes=mod.files->readBytes(name);if(bytes.size()<44||bytes.size()>2*1024*1024||std::string(bytes.begin(),bytes.begin()+4)!="RIFF")continue;
            if(!ensurePresentationCache())throw std::runtime_error("audio_cache_unavailable");
            const auto path=modelCache_/(mod.id+"-audio-"+std::to_string(count)+".wav");std::ofstream file(path,std::ios::binary);file.write(reinterpret_cast<const char*>(bytes.data()),bytes.size());file.close();cachedModels_.push_back(path);
            std::cout<<"[PRESENTATION] audio "<<name<<std::endl;auto sound=std::make_unique<doriax::Sound>(&viewScene_,false);
            // Doriax AudioSystem reports bool success; Sound returns 0 when the
            // view is not loaded yet and the filename is queued for later load.
            const auto loaded=sound->loadSound(path.generic_string());
            if(!doriax::Engine::isViewLoaded()||loaded!=0)sounds_[mod.id+":"+name]=std::move(sound);
        }
    }
}
bool WorldView::setWorldLight(const std::string& owner,const std::string& id,Position p,Position c,double intensity,double range){
    const auto key=owner+":"+id;auto it=modLights_.find(key);
    if(it==modLights_.end()){
        std::size_t owned=0;for(auto& l:modLights_)if(l.first.rfind(owner+":",0)==0)++owned;
        if(owned>=2||modLights_.size()>=graphicsPolicy().dynamicLights)return false;
        // Existing set_light retains its admission behaviour even if new logical sources borrowed slots.
        while(scene_.getComponentArray<doriax::LightComponent>()->size()>=6&&!logicalLightObjects_.empty())logicalLightObjects_.erase(logicalLightObjects_.begin());
        if(scene_.getComponentArray<doriax::LightComponent>()->size()>=6)return false;
        auto light=std::make_unique<doriax::Light>(&scene_);light->setType(doriax::LightType::POINT);light->setShadows(!graphicsPolicy().legacy);light->setShadowMapSize(512);light->setShadowCameraNearFar(.1f,float(range));
        it=modLights_.emplace(key,std::move(light)).first;
    }
    it->second->setPosition(float(p.x),float(p.y),float(p.z));it->second->setColor(float(c.x),float(c.y),float(c.z));it->second->setIntensity(float(intensity));it->second->setRange(float(range));it->second->setShadowCameraNearFar(.1f,float(range));return true;
}
bool WorldView::removeWorldLight(const std::string& owner,const std::string& id){return modLights_.erase(owner+":"+id)>0;}
void WorldView::cleanupLogicalLights(const std::string&owner){
    if(lightingProfile_&&lightingProfile_->owner==owner){lightingProfile_.reset();lightingProfileDirty_=true;}
    lightRegistry_.cleanup(owner);
    for(auto i=logicalLightObjects_.begin();i!=logicalLightObjects_.end();)if(!lightRegistry_.lights().count(i->first)){lightAllocations_.erase(i->first);i=logicalLightObjects_.erase(i);}else ++i;
    for(auto i=lightAllocations_.begin();i!=lightAllocations_.end();)if(!lightRegistry_.lights().count(i->first))i=lightAllocations_.erase(i);else ++i;
}
void WorldView::updateLogicalLights(float dt){
    lightClock_+=std::clamp(double(dt),0.,.1);
    lightRegistry_.resolve([this](const std::string&owner,std::uint64_t id)->std::optional<gi::Vec>{auto e=world_.get(id,owner);if(!e)return{};return gi::Vec{float(e->position.x),float(e->position.y),float(e->position.z)};});
    auto native=scene_.getComponentArray<doriax::LightComponent>();
    const unsigned system=unsigned(native->size()-logicalLightObjects_.size());
    // One slot is reserved for short presentation effects. The old six-light shader stays bounded.
    const unsigned remainingPolicy=graphicsPolicy().dynamicLights>modLights_.size()?graphicsPolicy().dynamicLights-unsigned(modLights_.size()):0;
    lightLimits_.direct=std::min(remainingPolicy,system<5?5-system:0u);
    lightLimits_.shadow=graphicsPolicy().legacy?0:std::min(2u,lightLimits_.direct);
    const unsigned fixedGI=system>=flashes_.size()?system-unsigned(flashes_.size()):system;
    lightLimits_.transport=worldGI_&&requestedGI_.quality!=gi::Quality::off&&fixedGI<32?32-fixedGI:0;
    lightLimits_.registered=unsigned(lightRegistry_.lights().size());
    auto p=camera_.getPosition(),f=camera_.getTarget()-p;
    lighting::LightQuery query{{p.x,p.y,p.z},{f.x,f.y,f.z},graphicsPolicy().farClip};
    query.photometric=hdrPipeline_&&hdrPipeline_->active();
    auto direct=lightSelector_.select(lightRegistry_,lighting::LightPass::direct,query,lightLimits_.direct,lightClock_);
    auto shadow=lightSelector_.select(lightRegistry_,lighting::LightPass::shadow,query,lightLimits_.shadow,lightClock_,&direct);
    lighting::LightQuery volume=query;
    if(worldGI_){auto b=worldGI_->volume();volume.center=(b.min+b.max)*.5f;volume.radius=(b.max-b.min).length()*.5f;}
    auto transport=lightSelector_.select(lightRegistry_,lighting::LightPass::transport,volume,lightLimits_.transport,lightClock_);
    auto contains=[](const std::vector<std::uint64_t>&ids,std::uint64_t id){return std::binary_search(ids.begin(),ids.end(),id);};
    for(auto i=logicalLightObjects_.begin();i!=logicalLightObjects_.end();)if(!contains(direct,i->first))i=logicalLightObjects_.erase(i);else ++i;
    lightAllocations_.clear();logicalGILights_.clear();
    for(const auto&entry:lightRegistry_.lights()){
        const auto&l=entry.second;const auto&d=l.desc;auto&a=lightAllocations_[entry.first];
        a.direct=contains(direct,entry.first);a.shadow=contains(shadow,entry.first);a.transport=contains(transport,entry.first);
        const char*inactive=!d.enabled?"disabled":!l.parentAvailable?"parent_unavailable":d.candela&&!query.photometric?"hdr_required":d.intensity<=0||d.color.length()==0?"zero_power":nullptr;
        a.directReason=a.direct?"active":inactive?inactive:(l.worldPosition-query.center).length()>d.range+query.radius?"outside_influence":"direct_budget";
        a.shadowReason=a.shadow?"active":!d.shadows?"not_requested":!a.direct?a.directReason:graphicsPolicy().legacy?"backend_unsupported":"shadow_budget";
        a.giReason=a.transport?"active":!d.gi?"not_requested":inactive?inactive:!lightLimits_.transport?"gi_disabled":(l.worldPosition-volume.center).length()>d.range+volume.radius?"outside_influence":"gi_budget";
        if(a.direct){auto&object=logicalLightObjects_[entry.first];if(!object){object=std::make_unique<doriax::Light>(&scene_);object->setShadowMapSize(512);}
            using Type=gi::LightType;
            object->setType(d.kind==Type::spot?doriax::LightType::SPOT:
                            d.kind==Type::directional?doriax::LightType::DIRECTIONAL:doriax::LightType::POINT);
            if(d.kind!=Type::point) object->setDirection(d.direction.x,d.direction.y,d.direction.z);
            if(d.kind==Type::spot) object->setConeAngle(doriax::Angle::radToDefault(2*d.innerCone),doriax::Angle::radToDefault(2*d.outerCone));
            object->setPosition(l.worldPosition.x,l.worldPosition.y,l.worldPosition.z);object->setColor(d.color.x,d.color.y,d.color.z);object->setIntensity(d.intensity);object->setRange(d.range);object->setShadows(a.shadow);object->setShadowCameraNearFar(.1f,d.range);
            if(d.candela||d.linearColor)object->getComponent<doriax::LightComponent>().color={d.color.x,d.color.y,d.color.z};
            else object->getComponent<doriax::LightComponent>().color={float(color::decodeSRGB(d.color.x)),float(color::decodeSRGB(d.color.y)),float(color::decodeSRGB(d.color.z))};
        }
        if(a.transport){gi::Light out;out.type=d.kind;out.direction=d.direction;out.inner=std::cos(d.innerCone);out.outer=std::cos(d.outerCone);out.position=l.worldPosition;out.color=d.color;if(query.photometric&&!d.candela&&!d.linearColor)out.color={float(color::decodeSRGB(d.color.x)),float(color::decodeSRGB(d.color.y)),float(color::decodeSRGB(d.color.z))};out.intensity=d.intensity;out.range=d.range;logicalGILights_.push_back(out);}
    }
}
const char* WorldView::worldVisual(EntityId id,const VisualCommand& command,VisualState& result){
    const auto entity=world_.entities().find(id);
    if(entity==world_.entities().end())return "entity_removed";
    const auto& body=entity->second;
    if(!playback_.count(id))return "world_model_not_ready";
    auto& playback=playback_.at(id);
    auto& state=playback.state;
    auto& model=*worldModels_.at(id);
    switch(command.operation){
    case VisualOperation::variant: {
        if(state.prefab==command.name)return nullptr;
        const auto variant=mods_.visuals.find(command.name);
        if(variant==mods_.visuals.end() || !variant->second.worldModel ||
           command.name.rfind(body.owner+".",0)!=0)return "owned_world_model_required";
        if(variant->second.waterSurface || mods_.visuals.at(body.prefabId).waterSurface)
            return "water_variant_unsupported";
        try {installWorldModel(body,command.name);}
        catch(const std::exception&){return "world_model_load_failed";}
        return nullptr;
    }
    case VisualOperation::transform: {
        const auto& r=command.degrees;
        const auto bounded=[](Position v,double limit){
            return std::abs(v.x)<=limit && std::abs(v.y)<=limit && std::abs(v.z)<=limit;
        };
        if(!bounded(command.offset,16) || !bounded(r,360) || !(command.scale>=.01 && command.scale<=16))
            return "expected offset +/-16 m, rotation +/-360 deg, scale 0.01..16";
        state.offset=command.offset;
        state.degrees=r;
        state.scale=command.scale;
        playback.localRotation=doriax::Quaternion(float(r.x),float(r.y),float(r.z));
        playback.dirty=true;
        return nullptr;
    }
    case VisualOperation::play: {
        if(!(command.fade>=0 && command.fade<=10))return "fade_seconds_out_of_range_0_to_10";
        if(state.clip==command.name && state.loop==command.loop)return nullptr;
        const auto& resource=*mods_.visuals.at(state.prefab).worldModel;
        if(!resource.clips.count(command.name))return "animation_clip_not_found";
        auto animation=model.findAnimation(command.name);
        animation.setLoop(command.loop);
        if(state.clip!=command.name)model.playAnimation(command.name,playback.animation?float(command.fade):0.f);
        playback.animation.emplace(animation);
        state.loop=command.loop;
        state.clip=command.name;
        return nullptr;
    }
    case VisualOperation::state: {
        result=state;
        const auto p=model.getPosition();
        const auto q=model.getRotation();
        result.position={p.x,p.y,p.z};
        result.rotation={q.w,q.x,q.y,q.z};
        if(playback.animation){
            result.playing=playback.animation->isRunning();
            result.time=playback.animation->getTimeCount();
#ifndef NC_DORIAX_LEGACY
            result.weight=playback.animation->getBlendWeight();
#endif
        }
        return nullptr;
    }
    }
    return "unknown_visual_operation";
}

const char* WorldView::setModelPose(EntityId id,ModelPoseKind kind,const std::string& name,std::optional<Position> value){
    const auto found=worldModels_.find(id);
    if(found==worldModels_.end())return "visual_model_unavailable";
    auto& model=*found->second;
    auto& data=model.getComponent<doriax::ModelComponent>();
    const bool morph=kind==ModelPoseKind::morph||kind==ModelPoseKind::morphOffset;
    if(morph&&!data.morphNameMapping.count(name))return "model_morph_not_found";
    if(!morph&&!data.bonesNameMapping.count(name))return "model_bone_not_found";
    if(playback_.at(id).animation){
#ifdef NC_DORIAX_LEGACY
        return "visual_model_clip_active";
#else
        const auto key=std::make_pair(kind,name);
        if(value){
            auto& channel=animatedModelPoses_[id][key];
            channel.kind=kind;
            channel.value=*value;
        }else if(auto entry=animatedModelPoses_.find(id);entry!=animatedModelPoses_.end()){
            entry->second.erase(key);
            if(entry->second.empty())animatedModelPoses_.erase(entry);
        }
        return nullptr;
#endif
    }
    auto& defaults=modelPoseDefaults_[id];
    if(morph) {
        auto saved=defaults.morphs.find(name);
        if(saved==defaults.morphs.end())saved=defaults.morphs.emplace(name,model.getMorphWeight(name)).first;
        const auto initial=saved->second;
        model.setMorphWeight(name,value?std::clamp(float(value->x)+(kind==ModelPoseKind::morphOffset?initial:0.f),0.f,1.f):initial);
    } else {
        auto bone=model.getBone(name);
        auto rotation=defaults.rotations.find(name);
        if(rotation==defaults.rotations.end())rotation=defaults.rotations.emplace(name,bone.getRotation()).first;
        const auto initial=rotation->second;
        if(kind==ModelPoseKind::boneRotation) {
            bone.setRotation(value?initial*doriax::Quaternion(float(value->x),float(value->y),float(value->z)):initial);
        } else {
            const auto offset=defaults.translations.try_emplace(name,bone.getPosition()).first->second;
            bone.setPosition(value?offset+initial*doriax::Vector3(float(value->x),float(value->y),float(value->z)):offset);
        }
    }
    return nullptr;
}

void WorldView::startModelPoseFrame(){
#ifndef NC_DORIAX_LEGACY
    for(auto& [id,channels]:animatedModelPoses_){
        auto& model=*worldModels_.at(id);
        for(auto& [key,pose]:channels){
            if(!pose.applied)continue;
            const auto& name=key.second;
            if(pose.kind==ModelPoseKind::morph||pose.kind==ModelPoseKind::morphOffset)model.setMorphWeight(name,pose.weight);
            else if(pose.kind==ModelPoseKind::boneRotation)model.getBone(name).setRotation(pose.rotation);
            else model.getBone(name).setPosition(pose.position);
            pose.applied=false;
        }
    }
#endif
}

void WorldView::blendAnimatedModelPoses(){
#ifndef NC_DORIAX_LEGACY
    for(auto& [id,channels]:animatedModelPoses_){
        auto& model=*worldModels_.at(id);
        bool bones=false;
        // Read every clip channel before writing overlays so a translation uses the clip's rotation.
        for(auto& [key,pose]:channels){
            if(pose.kind==ModelPoseKind::morph||pose.kind==ModelPoseKind::morphOffset)pose.weight=model.getMorphWeight(key.second);
            else {
                auto bone=model.getBone(key.second);
                pose.rotation=bone.getRotation();
                pose.position=bone.getPosition();
                bones=true;
            }
        }
        for(auto& [key,pose]:channels){
            const auto& name=key.second;
            const auto v=pose.value;
            if(pose.kind==ModelPoseKind::morph||pose.kind==ModelPoseKind::morphOffset)
                model.setMorphWeight(name,std::clamp(float(v.x)+(pose.kind==ModelPoseKind::morphOffset?pose.weight:0.f),0.f,1.f));
            else if(pose.kind==ModelPoseKind::boneRotation)
                model.getBone(name).setRotation(pose.rotation*doriax::Quaternion(float(v.x),float(v.y),float(v.z)));
            else model.getBone(name).setPosition(pose.position+pose.rotation*doriax::Vector3(float(v.x),float(v.y),float(v.z)));
            pose.applied=true;
        }
        if(!bones)continue;
        // The SDK updates the ordinary skin palettes before onPostUpdate. Refresh only
        // the skinned mesh nodes touched by the late visual layer.
        auto render=scene_.getSystem<doriax::RenderSystem>();
        std::set<doriax::Entity> updated;
        auto refresh=[&](auto&& self,doriax::Entity entity)->void{
            auto* transform=scene_.findComponent<doriax::Transform>(entity);
            if(!transform||!updated.insert(entity).second)return;
            if(transform->parent)self(self,transform->parent);
            render->updateTransform(*transform,entity);
        };
        for(const auto& binding:model.getComponent<doriax::ModelComponent>().skinBindings){
            auto* skin=scene_.findComponent<doriax::SkinComponent>(binding.mesh);
            auto* meshTransform=scene_.findComponent<doriax::Transform>(binding.mesh);
            auto* mesh=scene_.findComponent<doriax::MeshComponent>(binding.mesh);
            if(!skin||!meshTransform||!mesh)continue;
            refresh(refresh,binding.mesh);
            const auto inverse=meshTransform->modelMatrix.inverse();
            if(!inverse.isValid())continue;
            const auto count=std::min(binding.joints.size(),binding.inverseBindMatrices.size());
            for(size_t i=0;i<count&&skin->bonesMatrix.validIndex(static_cast<int>(i));++i){
                refresh(refresh,binding.joints[i]);
                if(const auto* joint=scene_.findComponent<doriax::Transform>(binding.joints[i]))
                    skin->bonesMatrix[i]=inverse*joint->modelMatrix*binding.inverseBindMatrices[i];
            }
            skin->needUpdateBones=true;
            mesh->needUpdateAABB=true;
        }
    }
#endif
}

GameplayHost WorldView::gameplayHost(){
    GameplayHost h;
    h.scenarioMedia=scenarioMedia_->host();
    h.cameraSet=[this](const std::string&o,const CameraMode&m){return setCameraMode(o,m);};
    h.cameraGet=[this]{return cameraState();};
    h.avatarPose=[this](const std::string&o,const AvatarPose*p){return setAvatarPose(o,p);};
    h.worldVisual=[this](EntityId id,const VisualCommand& command,VisualState& state){
        return worldVisual(id,command,state);
    };
    h.modelPose=[this](EntityId id,ModelPoseKind kind,const std::string& name,std::optional<Position> value){
        return setModelPose(id,kind,name,value);
    };
    h.region=[this](const std::string&o,const StaticRegion&r){return setRegion(o,r);};h.removeRegion=[this](const std::string&o,const std::string&id){return removeRegion(o,id);};
    h.environment=[this](const std::string&o,const WorldEnvironment*e){return setEnvironment(o,e);};h.teleport=[this](const std::string&o,Position p){return teleportPlayer(o,p);};
    h.anchor=[this](const std::string& owner,EntityId id,Position offset,double eye,std::optional<double> yawDegrees){
        return anchorPlayer(owner,id,offset,eye,yawDegrees);
    };
    h.shiftOrigin=[this](const std::string&o,Position p){return shiftOrigin(o,p);};
    h.light=[this](const std::string&o,const std::string&id,Position p,Position c,double i,double r){return setWorldLight(o,id,p,c,i,r);};h.removeLight=[this](const std::string&o,const std::string&id){return removeWorldLight(o,id);};
    h.lightCreate=[this](const std::string&o,const std::string&name,const lighting::LightDesc&d){return lightRegistry_.create(o,name,d);};
    h.lightUpdate=[this](const std::string&o,lighting::LightHandle h,const lighting::LightDesc&d){return lightRegistry_.update(o,h,d);};
    h.lightRemove=[this](const std::string&o,lighting::LightHandle h){if(!lightRegistry_.remove(o,h))return false;logicalLightObjects_.erase(h.id);lightAllocations_.erase(h.id);return true;};
    h.lightGet=[this](const std::string&o,lighting::LightHandle h)->std::optional<lighting::LightStatus>{auto l=lightRegistry_.get(o,h);if(!l)return{};auto i=lightAllocations_.find(h.id);lighting::LightAllocation a;if(i!=lightAllocations_.end())a=i->second;else a.directReason=a.shadowReason=a.giReason="pending";return lighting::LightStatus{*l,a};};
    h.lightLimits=[this](const std::string&o){auto limits=lightLimits_;limits.registered=unsigned(lightRegistry_.lights().size());limits.owned=0;for(const auto&x:lightRegistry_.lights())if(x.second.owner==o)++limits.owned;return limits;};
    h.lightList=[this](const std::string&o){std::vector<lighting::LogicalLight> result;for(const auto&x:lightRegistry_.lights())if(x.second.owner==o)result.push_back(x.second);return result;};
    h.lightProfile=[this](const std::string&o,const lighting::Profile*p){return setLightingProfile(o,p);};
    h.lightProfileGet=[this]{return lighting::ProfileStatus{lightingAuthority_,lightingProfile_,hdrPipeline_&&hdrPipeline_->active()};};
    h.player=[this]{return playerContext();};h.raycast=[this](double d){return raycast(d);};h.playerImpulse=[this](Position p){impulsePlayer(p);};h.notify=[this](const std::string& s){notify(s);};
    h.motion=[this](const std::string&o,double s,double g,double a){return configureMotion(o,s,g,a);};h.velocity=[this](const std::string&o,Position v){return setPlayerVelocity(o,v);};
    h.label=[this](const std::string&o,const OverlayLabel& l){return showLabel(o,l);};h.cleanup=[this](const std::string&o){cleanupMod(o);};h.equip=[this](const std::string&o,const std::string&p){return equipModel(o,p);};
    h.particles=[this](const std::string&o,const ParticleEmission&e){return emitParticles(o,e);};
    h.aimRay=[this](Position p,double d){return raycastDirection(p,d);};h.effect=[this](const std::string&o,const std::string&k,Position p,Position c){return visualEffect(o,k,p,c);};
    h.slot=[this](const std::string&o,const std::string&s,const std::string&p){return equipSlot(o,s,p);};h.animation=[this](const std::string&o,const std::string&s,const std::string&c){return animateSlot(o,s,c);};
    h.hud=[this](const std::string&o,const std::string&p){return showHud(o,p);};h.widget=[this](const std::string&o,const HudUpdate&u){return updateWidget(o,u);};h.controller=[this](const std::string&o,double g){return configureController(o,g);};
    h.smoke=[this](const std::string&o,const std::string&s,const std::string&n,const std::string&t,Position c){return emitModelSmoke(o,s,n,t,c);};
    h.sphereFrom=[this](Position o,Position d,double r,double radius,EntityId i){return spherecastFrom(o,d,r,radius,i);};
    h.projectile=[this](const std::string&o,const std::string&id,const std::string&p,Position pos,Position d){return showProjectile(o,id,p,pos,d);};
    h.rayFrom=[this](Position o,Position d,double r,EntityId i){return raycastFrom(o,d,r,i);};h.beam=[this](const std::string&o,const BeamEffect&b){return showBeam(o,b);};
    h.sound=[this](const std::string&o,const std::string&p,double v){return playSound(o,p,v);};h.health=[this](const std::string&o,double v){return changeHealth(o,v);};h.zoom=[this](const std::string&o,double v){return setZoom(o,v);};return h;
}
bool WorldView::emitModelSmoke(const std::string& owner,const std::string& slot,const std::string& node,const std::string& texture,Position color){
    const auto found=modelSlots_.find(slot);if(found==modelSlots_.end()||found->second.owner!=owner)return false;
    if(!presentationPath(texture,"textures/"))return false;
    const auto mod=std::find_if(mods_.ordered.begin(),mods_.ordered.end(),[&](const auto&m){return m.id==owner;});if(mod==mods_.ordered.end()||!mod->files->exists(texture))return false;
    auto bytes=mod->files->readBytes(texture);if(bytes.size()<24||bytes.size()>1024*1024||std::string(bytes.begin(),bytes.begin()+8)!=std::string("\x89PNG\r\n\x1a\n",8))return false;
    auto dimension=[&](int at){return (unsigned(bytes[at])<<24)|(unsigned(bytes[at+1])<<16)|(unsigned(bytes[at+2])<<8)|unsigned(bytes[at+3]);};
    if(dimension(16)<1||dimension(16)>256||dimension(20)<1||dimension(20)>256)return false;
    unsigned anchor=0;for(const auto& entry:found->second.model->getComponent<doriax::ModelComponent>().nodesIdMapping){doriax::Object object(&viewScene_,entry.second);if(object.getName()==node){anchor=entry.second;break;}}if(!anchor)return false;
    std::vector<unsigned> chain;for(unsigned entity=anchor;entity;entity=viewScene_.getComponent<doriax::Transform>(entity).parent)chain.push_back(entity);
    for(auto it=chain.rbegin();it!=chain.rend();++it){doriax::Object object(&viewScene_,*it);object.updateTransform();}
    doriax::Object emitter(&viewScene_,anchor);auto origin=emitter.getWorldPosition();auto towardCamera=-origin;if(towardCamera.squaredLength()>.001f){towardCamera.normalize();origin+=towardCamera*.08f;}
    const auto count=std::count_if(particles_.begin(),particles_.end(),[&](const auto&p){return p.owner==owner&&p.viewSmoke;});if(count>=64)return true;
    doriax::TextureData image(bytes.data(),unsigned(bytes.size()));
    auto random=[&]{particleSeed_=1664525*particleSeed_+1013904223;return float((particleSeed_>>8)&0xffff)/65535.f;};
    for(int i=0;i<4&&count+i<64&&particles_.size()<256;++i){Particle p;p.owner=owner;p.viewSmoke=true;p.color=color;
        p.position=origin+doriax::Vector3((random()-.5f)*.075f,(random()-.5f)*.04f,(random()-.5f)*.06f);p.velocity={(random()-.5f)*.22f,.45f+random()*.5f,(random()-.5f)*.16f};
        p.total=p.life=.35f+random()*.30f;p.opacity=.45f+random()*.25f;p.cameraOffset.x=random()*6.2831853f;
        p.shape=std::make_unique<doriax::Shape>(&viewScene_);const float size=.08f+random()*.12f;p.shape->createPlane(size,size);p.shape->setTexture(owner+":"+texture,image);
        auto& mesh=p.shape->getComponent<doriax::MeshComponent>();mesh.submeshes[0].material.alphaMode=doriax::MaterialAlphaMode::BLEND;mesh.submeshes[0].material.baseColorTexture.setMinFilter(doriax::TextureFilter::NEAREST);mesh.submeshes[0].material.baseColorTexture.setMagFilter(doriax::TextureFilter::NEAREST);mesh.needReload=true;
        p.shape->setFaceCulling(false);p.shape->setReceiveLights(false);p.shape->setCastShadows(false);p.shape->setReceiveShadows(false);p.shape->setTransparent(true);p.shape->setColor(float(color.x),float(color.y),float(color.z),0);p.shape->setPosition(p.position);particles_.push_back(std::move(p));
    }return true;
}
bool WorldView::prepareProjectileBatch(const std::string& owner,const std::string& prefab){
    if(projectileBatches_.count(prefab))return projectileBatches_.at(prefab).owner==owner;
    const auto visual=mods_.visuals.find(prefab);if(prefab.rfind(owner+".",0)!=0||visual==mods_.visuals.end()||!visual->second.viewModel||!visual->second.viewModel->batchableProjectile)return false;
    if(!ensurePresentationCache())return false;const auto path=modelCache_/(prefab+".glb");
    if(std::find(cachedModels_.begin(),cachedModels_.end(),path)==cachedModels_.end()){const auto& bytes=visual->second.viewModel->bytes;std::ofstream file(path,std::ios::binary);file.write(reinterpret_cast<const char*>(bytes.data()),bytes.size());if(!file)return false;file.close();cachedModels_.push_back(path);}
    ProjectileBatch batch;batch.owner=owner;batch.model=std::make_unique<doriax::Model>(&scene_);
    batch.model->getComponent<doriax::ModelComponent>().mergeStaticMeshes=true;
    if(!scene_.getSystem<doriax::MeshSystem>()->loadGLTF(batch.model->getEntity(),path.generic_string()))return false;
    if(!scene_.findComponent<doriax::MeshComponent>(batch.model->getEntity()))return false;
    batch.model->setCastShadows(false);batch.model->setReceiveShadows(false);batch.model->setReceiveLights(false);batch.model->createInstancedMesh();batch.model->setMaxInstances(128);batch.model->getComponent<doriax::MeshComponent>().needReload=true;
    projectileBatches_[prefab]=std::move(batch);return true;
}
void WorldView::refreshProjectileBatches(){
    for(auto& batch:projectileBatches_)if(batch.second.model->getNumInstances())batch.second.model->clearInstances();
    for(const auto& projectile:projectiles_)if(projectile.second.batched){const auto& p=projectile.second;projectileBatches_.at(p.prefab).model->addInstance(p.position,p.rotation,{1,1,1});}
}
void WorldView::prepareImpactBatches(){
    if(impactSparkBatch_)return;
    auto make=[&](const char* texture){auto shape=std::make_unique<doriax::Shape>(&scene_);shape->createPlane(1,1);shape->setTexture(texture);shape->setTransparent(true);shape->setFaceCulling(false);shape->setCastShadows(false);shape->setReceiveShadows(false);shape->setReceiveLights(false);shape->createInstancedMesh();shape->setMaxInstances(256);auto& mesh=shape->getComponent<doriax::MeshComponent>();mesh.submeshes[0].material.alphaMode=doriax::MaterialAlphaMode::BLEND;mesh.needReload=true;return shape;};
    impactSparkBatch_=make("asset://textures/impact-spark.png");impactSmokeBatch_=make("asset://textures/slide-dust.png");
}
void WorldView::prepareSlideBatches(){
    if(slideDustBatch_)return;
    auto make=[&](const std::string& texture){auto shape=std::make_unique<doriax::Shape>(&scene_);shape->createPlane(1,1);shape->setTexture(texture);shape->setTransparent(true);shape->setFaceCulling(false);shape->setCastShadows(false);shape->setReceiveShadows(false);shape->setReceiveLights(false);shape->createInstancedMesh();shape->setMaxInstances(128);auto& mesh=shape->getComponent<doriax::MeshComponent>();mesh.submeshes[0].material.alphaMode=doriax::MaterialAlphaMode::BLEND;mesh.needReload=true;return shape;};
    slideLineBatches_[0]=make("asset://textures/slide-line-sharp.png");
    for(unsigned i=1;i<slideLineBatches_.size();++i)slideLineBatches_[i]=make("asset://textures/slide-line-blur-"+std::to_string(5+i*5)+".png");
    slideDustBatch_=make("asset://textures/slide-dust.png");slideDustBatch_->setMaxInstances(256);
}
void WorldView::refreshSlideBatches(){
    if(!slideDustBatch_)return;
    for(auto& batch:slideLineBatches_)if(batch->getNumInstances())batch->clearInstances();
    if(slideDustBatch_->getNumInstances())slideDustBatch_->clearInstances();
    for(auto& p:particles_)if(p.slide){
        float scale=1;
        if(p.dust){auto normal=camera_.getPosition()-p.position;if(normal.squaredLength()<.001f)normal={0,0,1};normal.normalize();auto right=doriax::Vector3(0,1,0).crossProduct(normal);if(right.squaredLength()<.001f)right={1,0,0};right.normalize();p.rotation=doriax::Quaternion(right,normal,right.crossProduct(normal));const float a=p.life/p.total;scale=1+(1-a)*2;p.renderAlpha=p.opacity*a*std::min(1.f,(1-a)*8);}
        auto& batch=p.dust?slideDustBatch_:slideLineBatches_[p.blur>0?std::clamp(int(std::round(p.blur*100))/5-1,1,4):0];
        if(p.renderAlpha>.001f)batch->addInstance(p.position,p.rotation,p.size*scale,{std::pow(float(p.color.x),2.2f),std::pow(float(p.color.y),2.2f),std::pow(float(p.color.z),2.2f),p.renderAlpha});
    }
}
void WorldView::refreshImpactBatches(){
    if(!impactSparkBatch_)return;
    if(impactSparkBatch_->getNumInstances())impactSparkBatch_->clearInstances();if(impactSmokeBatch_->getNumInstances())impactSmokeBatch_->clearInstances();
    for(const auto& p:particles_)if(!p.generic&&(p.impactSpark||p.impactSmoke)){const float a=p.life/p.total,age=p.total-p.life;auto n=camera_.getPosition()-p.position;if(n.squaredLength()<.001f)n={0,0,1};n.normalize();doriax::Quaternion rotation;float scale,alpha;
        if(p.impactSpark){auto axis=p.velocity;if(axis.squaredLength()<.001f)axis={0,1,0};axis.normalize();auto across=n.crossProduct(axis);if(across.squaredLength()<.001f)across=camera_.getUp().crossProduct(axis);if(across.squaredLength()<.001f)across=doriax::Vector3(1,0,0).crossProduct(axis);across.normalize();rotation=doriax::Quaternion(across,axis.crossProduct(across),axis);scale=.55f+.45f*a;alpha=p.opacity*std::min(1.f,a*3);
        }else{auto right=camera_.getUp().crossProduct(n);if(right.squaredLength()<.001f)right={1,0,0};right.normalize();const auto z=right.crossProduct(n),x=right*std::cos(p.cameraOffset.x)+z*std::sin(p.cameraOffset.x);rotation=doriax::Quaternion(x,n,x.crossProduct(n));scale=1+age*2.5f;alpha=p.opacity*a*std::min(1.f,age/.04f);}
        auto& batch=p.impactSpark?impactSparkBatch_:impactSmokeBatch_;batch->addInstance(p.position,rotation,p.size*scale,{std::pow(float(p.color.x),2.2f),std::pow(float(p.color.y),2.2f),std::pow(float(p.color.z),2.2f),alpha});
    }
}
bool WorldView::showProjectile(const std::string& owner,const std::string& id,const std::string& prefab,Position position,Position direction){
    const auto key=owner+":"+id;
    if(prefab.empty()){projectiles_.erase(key);return true;}
    if(prefab.rfind(owner+".",0)!=0)return false;
    const auto visual=mods_.visuals.find(prefab);if(visual==mods_.visuals.end()||!visual->second.viewModel)return false;
    auto found=projectiles_.find(key);
    if(found==projectiles_.end()||found->second.prefab!=prefab){
        const auto count=std::count_if(projectiles_.begin(),projectiles_.end(),[&](const auto& p){return p.second.owner==owner;});
        if(found==projectiles_.end()&&(projectiles_.size()>=128||count>=48))return false;
        ProjectileVisual value;value.owner=owner;value.prefab=prefab;
        if(visual->second.viewModel->batchableProjectile){if(!prepareProjectileBatch(owner,prefab))return false;value.batched=true;}
        else{
        if(!ensurePresentationCache())return false;const auto path=modelCache_/(prefab+".glb");
        if(std::find(cachedModels_.begin(),cachedModels_.end(),path)==cachedModels_.end()){const auto& bytes=visual->second.viewModel->bytes;std::ofstream file(path,std::ios::binary);file.write(reinterpret_cast<const char*>(bytes.data()),bytes.size());if(!file)return false;file.close();cachedModels_.push_back(path);}
        value.model=std::make_unique<doriax::Model>(&scene_);
        if(!scene_.getSystem<doriax::MeshSystem>()->loadGLTF(value.model->getEntity(),path.generic_string()))return false;
        forEachModelMesh(scene_,*value.model,[](doriax::Mesh& mesh){
            mesh.setCastShadows(false);mesh.setReceiveLights(false);mesh.setReceiveShadows(false);
            mesh.getComponent<doriax::MeshComponent>().needReload=true;
        });
        }
        projectiles_[key]=std::move(value);found=projectiles_.find(key);
    }
    auto& projectile=found->second;projectile.life=.15f;projectile.position={float(position.x),float(position.y),float(position.z)};
    doriax::Vector3 z(float(direction.x),float(direction.y),float(direction.z));z.normalize();auto x=doriax::Vector3(0,1,0).crossProduct(z);if(x.squaredLength()<.001f)x={1,0,0};x.normalize();projectile.rotation=doriax::Quaternion(x,z.crossProduct(x),z);if(projectile.model){projectile.model->setPosition(projectile.position);projectile.model->setRotation(projectile.rotation);}return true;
}
bool WorldView::setZoom(const std::string& owner,double factor){if(motionOwner_!=owner||factor<.4||factor>1||!std::isfinite(factor))return false;zoomTarget_=float(factor);return true;}
bool WorldView::playSound(const std::string& owner,const std::string& resource,double volume){auto it=sounds_.find(owner+":"+resource);if(it==sounds_.end())return false;it->second->setVolume(volume);it->second->play();return true;}
bool WorldView::changeHealth(const std::string& owner,double amount){if((motionOwner_!=owner&&environmentOwner_!=owner)||!std::isfinite(amount)||std::abs(amount)>100)return false;if(amount<0){health_=std::max(0.f,health_+float(amount));hardDamage_=std::min(99.f,hardDamage_-float(amount)*.35f);hardDamageDelay_=5;}else health_=std::min(100-hardDamage_,health_+float(amount));return true;}
bool WorldView::configureController(const std::string& owner,double gravity){if(motionOwner_!=owner||!std::isfinite(gravity)||gravity<0||gravity>80)return false;manualController_=true;controllerGravity_=float(gravity);return true;}
bool WorldView::equipSlot(const std::string& owner,const std::string& slot,const std::string& prefab){
    if(slot!="left"&&slot!="right")return false;auto existing=modelSlots_.find(slot);
    if(existing!=modelSlots_.end()&&existing->second.owner!=owner)return false;
    if(prefab.empty()){if(existing!=modelSlots_.end()){existing->second.model->stopAnimations(0);existing->second.model->setVisible(false);modelSlots_.erase(existing);}return true;}
    if(prefab.rfind(owner+".",0)!=0)return false;
    auto it=mods_.visuals.find(prefab);if(it==mods_.visuals.end()||!it->second.viewModel)return false;
    if(existing!=modelSlots_.end()&&existing->second.prefab==prefab)return true;
    if(existing!=modelSlots_.end()){existing->second.model->stopAnimations(0);existing->second.model->setVisible(false);}
    auto pooled=modelPool_.find(prefab);
    if(pooled!=modelPool_.end()){
        ModelSlot value;value.owner=owner;value.prefab=prefab;value.model=pooled->second;value.model->resetToBindPose();value.model->setVisible(true);modelSlots_[slot]=std::move(value);
        if(it->second.viewModel->clips.count("equip"))animateSlot(owner,slot,"equip");else if(it->second.viewModel->clips.count("idle"))animateSlot(owner,slot,"idle");return true;
    }
    if(!viewLayerReady_){
        viewScene_.setLightState(doriax::LightState::OFF);viewScene_.setBackgroundColor(0,0,0,0);
        viewCamera_.setPerspective(doriax::Angle::degToDefault(90),960.f/540,.025f,20.f);viewCamera_.setAutoResize(true);viewCamera_.setPosition(0,0,0);viewCamera_.setTarget(0,0,1);viewCamera_.activate();
        // Weapon layer has independent depth and projection, beneath all HUD.
        doriax::Engine::removeScene(&hudScene_);doriax::Engine::addSceneLayer(&viewScene_);if(hudReady_)doriax::Engine::addSceneLayer(&hudScene_);viewLayerReady_=true;
    }
    if(!ensurePresentationCache())return false;
    const auto path=modelCache_/(prefab+".glb");
    if(std::find(cachedModels_.begin(),cachedModels_.end(),path)==cachedModels_.end()){
        std::ofstream file(path,std::ios::binary);const auto& bytes=it->second.viewModel->bytes;file.write(reinterpret_cast<const char*>(bytes.data()),bytes.size());if(!file)return false;file.close();cachedModels_.push_back(path);
    }
    ModelSlot value;value.owner=owner;value.prefab=prefab;value.model=std::make_shared<doriax::Model>(&viewScene_);
    if(!value.model->loadGLTF(path.generic_string()))return false;
    // Unlit material in the authored resource preserves its painted colours.
    forEachModelMesh(viewScene_,*value.model,[](doriax::Mesh& mesh){
        mesh.setCastShadows(false);mesh.setReceiveLights(false);mesh.setReceiveShadows(false);
        mesh.getComponent<doriax::MeshComponent>().needReload=true;
    });
    modelPool_[prefab]=value.model;modelSlots_[slot]=std::move(value);
    if(it->second.viewModel->clips.count("equip"))animateSlot(owner,slot,"equip");else if(it->second.viewModel->clips.count("idle"))animateSlot(owner,slot,"idle");
    return true;
}
bool WorldView::animateSlot(const std::string& owner,const std::string& slot,const std::string& clip){
    auto it=modelSlots_.find(slot);if(it==modelSlots_.end()||it->second.owner!=owner)return false;
    auto& value=it->second;const auto& clips=mods_.visuals.at(value.prefab).viewModel->clips;auto found=clips.find(clip);if(found==clips.end())return false;
    auto animation=value.model->findAnimation(clip);
    // stop() is deferred; fadeIn() on an already running clip cancels that stop.
    // Reset this clip and its child tracks now so every shot starts at frame zero.
    viewScene_.getSystem<doriax::ActionSystem>()->actionStop(animation.getEntity());
    if(slot=="right"&&(clip=="fire"||clip=="alternate"))weaponKick_=1;
    animation.setLoop(clip=="idle");value.model->playAnimation(clip,clip=="idle"?.025f:0.f);value.clip=clip;value.remaining=found->second;value.transient=slot=="left"&&clip=="punch";return true;
}
bool WorldView::showHud(const std::string& owner,const std::string& path){
    if(path.empty()){auto it=modHuds_.find(owner);if(it!=modHuds_.end()){for(auto&w:it->second){if(w.image)w.image->setVisible(false);if(w.text)w.text->setVisible(false);}cachedHuds_[owner]=std::move(it->second);modHuds_.erase(it);}return true;}
    auto cached=cachedHuds_.find(owner);
    if(cached!=cachedHuds_.end()&&hudPaths_[owner]==path){for(auto&w:cached->second){if(w.image)w.image->setVisible(true);if(w.text)w.text->setVisible(true);}modHuds_[owner]=std::move(cached->second);cachedHuds_.erase(cached);return true;}
    const auto mod=std::find_if(mods_.ordered.begin(),mods_.ordered.end(),[&](const auto&m){return m.id==owner;});if(mod==mods_.ordered.end()||modHuds_.size()>=8&&!modHuds_.count(owner))return false;
    const auto layout=readHudLayout(*mod->files,path);enableHud();std::vector<HudWidget> widgets;
    std::shared_ptr<doriax::Image> group;
    if(owner=="ultrakill"){
        group=std::make_shared<doriax::Image>(&hudScene_);group->setSize(1,1);group->createImage();group->setColor(1,1,1,0);
        group->setAnchorPreset(doriax::AnchorPreset::BOTTOM_LEFT);group->setPositionOffset({46,-14});
        group->setScale(doriax::Vector3(1.18f/1.2f,1.f/1.2f,1));group->setRotation(0,0,doriax::Angle::degToDefault(-4.f));
    }
    for(const auto& element:layout){HudWidget w;w.layout=element;w.alpha=element.color[3];w.color={element.color[0],element.color[1],element.color[2]};w.entrance=element.color[3]>0?1:0;const auto anchor=element.worldPosition?doriax::AnchorPreset::TOP_LEFT:element.anchor=="stretch"?doriax::AnchorPreset::FULL_LAYOUT:element.anchor=="bottom_left"?doriax::AnchorPreset::BOTTOM_LEFT:element.anchor=="top_right"?doriax::AnchorPreset::TOP_RIGHT:doriax::AnchorPreset::CENTER;
        if(element.type=="image"){
            if(element.fill){w.clip=std::make_unique<doriax::Image>(&hudScene_);w.clip->setSize(unsigned(element.width),unsigned(element.height));w.clip->createImage();w.clip->setColor(1,1,1,0);w.clip->setAnchorPreset(anchor);w.clip->setPositionOffset({float(element.x),float(element.y)});}
            w.image=std::make_unique<doriax::Image>(&hudScene_);w.image->setSize(unsigned(element.width),unsigned(element.height));w.image->createImage();
            if(!element.texture.empty()){auto bytes=mod->files->readBytes(element.texture);if(bytes.size()>4*1024*1024)return false;doriax::TextureData texture(bytes.data(),unsigned(bytes.size()));w.image->setTexture(owner+":"+element.texture,texture);}
            auto& uiTexture=w.image->getComponent<doriax::UIComponent>().texture;uiTexture.setWrapU(doriax::TextureWrap::CLAMP_TO_EDGE);uiTexture.setWrapV(doriax::TextureWrap::CLAMP_TO_EDGE);
            w.image->setColor(element.color[0],element.color[1],element.color[2],element.color[3]);w.image->setAnchorPreset(w.clip?doriax::AnchorPreset::TOP_LEFT:anchor);w.image->setPositionOffset(w.clip?doriax::Vector2(0,0):doriax::Vector2(float(element.x),float(element.y)));if(w.clip)w.clip->addChild(w.image.get());
        }else{
            w.text=std::make_unique<doriax::Text>(&hudScene_);w.text->setFont(nc::hudFont(true));w.text->setFontSize(unsigned(element.fontSize));w.text->setMaxTextSize(512);w.text->setText(modLocalization::display(element.text));w.text->setColor(element.color[0],element.color[1],element.color[2],element.color[3]);w.text->setAnchorPreset(anchor);w.text->setPositionOffset({float(element.x),float(element.y)});w.text->setRotation(0,0,doriax::Angle::degToDefault(float(element.rotation)));
        }
        if(group&&element.anchor=="bottom_left"){
            w.group=group;
            auto* root=w.clip?w.clip.get():w.image.get();
            if(root){root->setAnchorPreset(doriax::AnchorPreset::TOP_LEFT);root->setPositionOffset({float(element.x-14),float(element.y+14-element.height)});root->getComponent<doriax::UILayoutComponent>().ignoreScissor=true;group->addChild(root);}
            if(w.text){w.text->setAnchorPreset(doriax::AnchorPreset::BOTTOM_LEFT);w.text->setPositionOffset({float(element.x-14),float(element.y+14)});w.text->getComponent<doriax::UILayoutComponent>().ignoreScissor=true;group->addChild(w.text.get());}
        }
        widgets.push_back(std::move(w));
    }hudPaths_[owner]=path;modHuds_[owner]=std::move(widgets);return true;
}
bool WorldView::updateWidget(const std::string& owner,const HudUpdate& update){
    auto hud=modHuds_.find(owner);if(hud==modHuds_.end())return false;
    for(auto& w:hud->second)if(w.layout.id==update.id){
        w.fillValue=update.value;w.alpha=update.alpha;w.color={float(update.color.x),float(update.color.y),float(update.color.z)};
        if(w.text){w.layout.text=update.text;w.text->setText(modLocalization::display(w.layout.text));w.text->setColor(float(update.color.x),float(update.color.y),float(update.color.z),float(update.alpha));}
        if(w.image){w.image->setColor(float(update.color.x),float(update.color.y),float(update.color.z),float(update.alpha)*(w.layout.fill&&update.value<=0?0.f:1.f));if(w.clip){if(w.layout.fillDirection=="bottom_up"){unsigned height=std::max(1u,unsigned(w.layout.height*update.value));w.clip->setHeight(height);w.image->setPositionYOffset(float(height)-float(w.layout.height));}else w.clip->setWidth(std::max(1u,unsigned(w.layout.width*update.value)));}}return true;
    }return false;
}
void WorldView::updateWorldHud(){
    if(modHuds_.empty())return;
    // Project from the logical camera, independent of render jitter and the player's eye.
    const auto eye=camera_.getPosition();auto forward=camera_.getTarget()-eye;
    if(forward.squaredLength()<1e-8f)return;forward.normalize();
    auto right=forward.crossProduct(camera_.getUp());if(right.squaredLength()<1e-8f)return;right.normalize();const auto up=right.crossProduct(forward);
    const float half=std::tan(doriax::Angle::defaultToRad(camera_.getYFov())*.5f),aspect=camera_.getAspect();
    const float width=float(doriax::Engine::getCanvasWidth()),height=float(doriax::Engine::getCanvasHeight());
    if(half<=0||aspect<=0||width<=0||height<=0)return;
    std::map<std::array<double,3>,bool> visibility;
    for(auto& hud:modHuds_)for(auto& w:hud.second){
        if(!w.layout.worldPosition)continue;
        const auto& point=*w.layout.worldPosition;const doriax::Vector3 target{float(point[0]),float(point[1]),float(point[2])};const auto delta=target-eye;
        const float z=delta.dotProduct(forward);float x=-1,y=-1;bool visible=w.alpha>0&&!minecraftState_.attached;
        if(visible){const auto& camera=camera_.getComponent<doriax::CameraComponent>();visible=z>camera.nearClip&&z<camera.farClip;}
        if(visible){x=(.5f+.5f*delta.dotProduct(right)/(z*half*aspect))*width;y=(.5f-.5f*delta.dotProduct(up)/(z*half))*height;visible=x>=0&&y>=0&&x<=width&&y<=height;const double t=w.entrance*w.entrance*(3-2*w.entrance);x+=float(w.layout.x+w.layout.worldEntranceX*(1-t));y+=float(w.layout.y+w.layout.worldEntranceY*(1-t));}
        const bool inView=visible;double obstruction=-1;
        if(visible&&w.layout.worldOcclusion){
            auto found=visibility.find(point);
            if(found==visibility.end()){const float distance=delta.length();const auto direction=delta/distance;const auto hit=raycastFrom({eye.x,eye.y,eye.z},{direction.x,direction.y,direction.z},distance);obstruction=hit.hit?hit.distance:-1;found=visibility.emplace(point,!hit.hit||hit.distance>=distance-.12f).first;}
            visible=found->second;
        }
        if(std::getenv("NC_WORLD_HUD_QA")&&w.alpha>0){static std::set<std::string> reported;if(reported.insert(hud.first+":"+w.layout.id).second)std::cout<<"[WORLD_HUD] id="<<w.layout.id<<" alpha="<<w.alpha<<" canvas="<<width<<","<<height<<" xy="<<x<<","<<y<<" z="<<z<<" clip="<<inView<<" visible="<<visible<<" obstruction="<<obstruction<<'\n';}
        auto* root=w.clip?w.clip.get():w.image.get();if(root){root->setVisible(visible);if(visible)root->setPositionOffset({x,y});}
        if(w.text){w.text->setVisible(visible);if(visible)w.text->setPositionOffset({x,y});}
    }
}
void WorldView::updatePresentation(float dt){
    // Optional world-label entrance animation. Geometry stays anchored to the active camera.
    for(auto& hud:modHuds_)for(auto& w:hud.second)if(w.layout.worldPosition&&w.layout.worldEntranceDuration>0){
        w.entrance=w.alpha>0?std::min(1.0,w.entrance+std::max(0.f,dt)/w.layout.worldEntranceDuration):0;
        const float opacity=float(w.alpha*w.entrance*w.entrance*(3-2*w.entrance));
        if(w.image)w.image->setColor(w.color[0],w.color[1],w.color[2],opacity);
        if(w.text)w.text->setColor(w.color[0],w.color[1],w.color[2],opacity);
    }
    // Crop rotated fills in their local geometry/UVs. Screen-space scissor
    // rectangles cannot represent the tilted edge of a HUD charge bar.
    for(auto& hud:modHuds_)for(auto& w:hud.second)if(w.group&&w.clip&&w.image){
        w.image->getComponent<doriax::UILayoutComponent>().ignoreScissor=true;
        w.image->setPositionOffset({0,0});
        auto& ui=w.image->getComponent<doriax::UIComponent>();
        if(ui.buffer.getCount()!=16)continue;
        const int xs[16]={0,1,1,0,0,1,1,0,0,0,1,1,1,1,0,0};
        const int ys[16]={0,0,1,1,0,0,1,1,0,0,0,0,1,1,1,1};
        auto* pos=ui.buffer.getAttribute(doriax::AttributeType::POSITION);auto* uv=ui.buffer.getAttribute(doriax::AttributeType::TEXCOORD1);
        for(unsigned i=0;i<16;++i){float x=float(xs[i]),y=float(ys[i]);if(w.layout.fillDirection=="bottom_up")y=std::max(y,1.f-float(w.fillValue));else x=std::min(x,float(w.fillValue));ui.buffer.setVector3(i,pos,{x*float(w.layout.width),y*float(w.layout.height),0});ui.buffer.setVector2(i,uv,{x,y});}
        ui.needUpdateBuffer=true;
    }
    if(motionOwner_.empty())zoomTarget_=1;zoom_+=(zoomTarget_-zoom_)*(1-std::exp(-18*dt));camera_.setYFov(doriax::Angle::degToDefault(70*zoom_));viewCamera_.setYFov(doriax::Angle::degToDefault(90*zoom_));
    hardDamageDelay_=std::max(0.f,hardDamageDelay_-dt);if(hardDamageDelay_<=0)hardDamage_=std::max(0.f,hardDamage_-dt*10);
    for(auto it=projectiles_.begin();it!=projectiles_.end();){it->second.life-=dt;if(it->second.life<=0)it=projectiles_.erase(it);else ++it;}
    refreshProjectileBatches();
    for(auto it=beams_.begin();it!=beams_.end();){it->remaining-=dt;if(it->remaining<=0)it=beams_.erase(it);else{it->shape->setAlpha(it->remaining/it->total);++it;}}
    for(auto it=modelSlots_.begin();it!=modelSlots_.end();){auto& slot=it->second;
        slot.model->setVisible(!externalView());
        if(slot.clip!="idle"&&!slot.clip.empty()){slot.remaining-=dt;if(slot.remaining<=0){if(slot.transient){slot.model->stopAnimations(0);slot.model->setVisible(false);it=modelSlots_.erase(it);continue;}if(mods_.visuals.at(slot.prefab).viewModel->clips.count("idle"))animateSlot(slot.owner,it->first,"idle");else slot.clip.clear();}}
        // Finish a temporary punch by lowering the whole arm out of view,
        // then retire it. Keep the authored strike and right-hand weapon intact.
        const float exit=slot.transient?std::clamp(1.f-float(slot.remaining)/.28f,0.f,1.f):0.f;
        const float lowering=3.5f*exit*exit*(3-2*exit);
        slot.model->setPosition(0,-weaponKick_*.012f-lowering,-weaponKick_*.045f);++it;
    }

}
bool WorldView::showBeam(const std::string& owner,const BeamEffect& beam){
    if(beams_.size()>=256||std::count_if(beams_.begin(),beams_.end(),[&](const auto& b){return b.owner==owner;})>=128)return false;
    const doriax::Vector3 from(float(beam.from.x),float(beam.from.y),float(beam.from.z)),to(float(beam.to.x),float(beam.to.y),float(beam.to.z));auto z=to-from;const float length=z.length();if(length<.001f||length>256)return false;z.normalize();
    auto x=(std::abs(z.y)>.95f?doriax::Vector3(1,0,0):doriax::Vector3(0,1,0)).crossProduct(z);x.normalize();const auto y=z.crossProduct(x);
    Beam value;value.owner=owner;value.total=value.remaining=float(beam.life);value.shape=std::make_unique<doriax::Shape>(&scene_);value.shape->createBox(float(beam.width),float(beam.width),length);value.shape->setPosition((from+to)*.5f);value.shape->setRotation(doriax::Quaternion(x,y,z));value.shape->setReceiveLights(false);value.shape->setCastShadows(false);value.shape->setColor(float(beam.color.x),float(beam.color.y),float(beam.color.z),1);beams_.push_back(std::move(value));return true;
}
}
