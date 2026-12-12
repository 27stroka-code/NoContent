#include "WorldView.h"
#include "component/LightComponent.h"
#include <algorithm>
#include <iostream>
#include <stdexcept>

namespace nc {
namespace {doriax::Vector3 vector(gi::Vec v){return{v.x,v.y,v.z};}}
void WorldView::restoreLighting(const lighting::LightingSave&saved,const std::string&authority){
    if(!lighting::validLightingSave(saved))throw std::invalid_argument("Invalid lighting state");
    auto capable=[this](const std::string&owner,bool profile){auto i=std::find_if(mods_.ordered.begin(),mods_.ordered.end(),[&](const auto&m){return m.id==owner;});
        return i!=mods_.ordered.end()&&std::find(i->capabilities.begin(),i->capabilities.end(),"world_lighting")!=i->capabilities.end()&&
            (!profile||std::find(i->capabilities.begin(),i->capabilities.end(),"world_geometry")!=i->capabilities.end());};
    lightingAuthority_=capable(authority,true)?authority:std::string();
    for(const auto&l:saved.lights)if(capable(l.owner,false)){auto result=lightRegistry_.restore(l.owner,l.name,l.properties);if(!result)throw std::runtime_error(result.error);}
    if(saved.profile&&saved.profile->owner==lightingAuthority_)lightingProfile_=saved.profile;
    lightingProfileDirty_=lightingProfile_.has_value();
    if(!saved.lights.empty()||saved.profile)std::cout<<"[LIGHTING_SAVE] restored="<<lightRegistry_.lights().size()<<" profile="<<bool(lightingProfile_)<<" authority="<<lightingAuthority_<<'\n';
}
lighting::LightingSave WorldView::saveLighting()const{
    lighting::LightingSave saved;saved.authority=lightingAuthority_;saved.profile=lightingProfile_;
    for(const auto&entry:lightRegistry_.lights()){const auto&l=entry.second;if(l.desc.persistent)saved.lights.push_back({l.owner,l.name,l.desc});}
    return saved;
}
bool WorldView::setLightingProfile(const std::string&owner,const lighting::Profile*p){
    if(lightingAuthority_.empty()||owner!=lightingAuthority_||(p&&!lighting::validProfile(*p)))return false;
    if(p)lightingProfile_=lighting::OwnedProfile{owner,*p};else lightingProfile_.reset();lightingProfileDirty_=true;return true;
}
void WorldView::captureLightingBaseline(){
    profileBaseAmbient_=scene_.getGlobalIlluminationIntensity();profileBaseAmbientColor_=scene_.getGlobalIlluminationColor();profileBaseBackground_=scene_.getBackgroundColor();
    if(lightingProfile_)lightingProfileDirty_=true;
}
void WorldView::applyLightingProfile(){
    if(!lightingProfileDirty_)return;lightingProfileDirty_=false;
    scene_.setGlobalIllumination(profileBaseAmbient_,profileBaseAmbientColor_);scene_.setBackgroundColor(profileBaseBackground_);
    if(ceilingLight_&&ceilingLight_->getType()==doriax::LightType::DIRECTIONAL){auto&l=ceilingLight_->getComponent<doriax::LightComponent>();ceilingLight_->setIntensity(profileBaseSunIntensity_);l.color=profileBaseSunColor_;}
    if(lightingProfile_){const auto&p=lightingProfile_->properties;scene_.setGlobalIllumination(p.ambient,vector(p.ambientColor));
        if(p.fog){if(!worldFog_)worldFog_=std::make_unique<doriax::Fog>(&scene_);worldFog_->setType(doriax::FogType::LINEAR);worldFog_->setColor(vector(p.fogColor));worldFog_->setLinearStartEnd(p.fogStart,p.fogEnd);if(!sky_)scene_.setBackgroundColor(p.fogColor.x,p.fogColor.y,p.fogColor.z);}
        else worldFog_.reset();
        if(ceilingLight_&&ceilingLight_->getType()==doriax::LightType::DIRECTIONAL){auto&l=ceilingLight_->getComponent<doriax::LightComponent>();ceilingLight_->setIntensity(profileBaseSunIntensity_*p.sunIntensity);l.color={profileBaseSunColor_.x*p.sunColor.x,profileBaseSunColor_.y*p.sunColor.y,profileBaseSunColor_.z*p.sunColor.z};}
    }else if(!environmentOwner_.empty()){
        if(!worldFog_)worldFog_=std::make_unique<doriax::Fog>(&scene_);worldFog_->setType(doriax::FogType::LINEAR);worldFog_->setColor(float(environment_.fogColor.x),float(environment_.fogColor.y),float(environment_.fogColor.z));worldFog_->setLinearStartEnd(float(environment_.fogStart),float(environment_.fogEnd));
    }else worldFog_.reset();
}
}
