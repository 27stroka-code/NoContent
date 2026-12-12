#include "doriax/TemporalAA.h"
#include "doriax/HdrPipeline.h"
#include "GIChecks.h"
#include "LightingSceneChecks.h"
#include "doriax/WorldView.h"
#include "doriax/WorldGIRender.h"
#include <iostream>
#include <fstream>
#include <stdexcept>
#include <cstdlib>
#include <cmath>
#include <algorithm>
namespace nc {
void verifyHdrPipeline(WorldView&v){
    if(!std::getenv("NC_HDR_CHECK"))return;
    if(!v.lightingProfile_||!v.lightingProfile_->properties.hdr)
        throw std::runtime_error("Legacy HDR profile was not loaded");
    if(v.hdrPipeline_->active())
        throw std::runtime_error("Legacy profile enabled HDR rendering");
    std::cout<<"[HDR_SMOKE] legacy_profile_renders_sdr=PASS\n";
}
void verifyLightingPersistence(WorldView&v){
    const char*mode=std::getenv("NC_LIGHTING_SAVE_CHECK");if(!mode)return;
    auto require=[](bool ok,const char*m){if(!ok)throw std::runtime_error(m);};
    if(std::string(mode)=="disabled"){
        require(v.lightRegistry_.lights().empty()&&!v.lightingProfile_&&v.lightingAuthority_.empty()&&!v.worldFog_,"Disabled owner lighting restored");
        std::cout<<"[LIGHTING_SESSION_SMOKE] disabled_owner_excluded=PASS\n";return;
    }
    const bool seed=std::string(mode)=="seed";
    auto light=v.lightRegistry_.find("lighting_api_v0","lamp_1");require(light&&v.lightRegistry_.lights().size()==3,"Persistent source missing or duplicated");
    auto handle=light->handle;auto desc=light->desc;
    require(v.lightingAuthority_=="lighting_api_v0"&&v.lightingProfile_.has_value(),"Profile authority/restore missing");
    if(seed){desc.intensity=187;desc.position.x=1.5f;require(v.lightRegistry_.update("lighting_api_v0",handle,desc),"Native persistent update failed");
        auto p=v.lightingProfile_->properties;p.ambient=.17f;p.sunIntensity=.6f;p.sunColor={1,.95f,.9f};p.fog=true;p.fogStart=100;p.fogEnd=200;require(v.setLightingProfile("lighting_api_v0",&p),"Native profile set failed");}
    else require(light->restored&&desc.intensity==187&&desc.position.x==1.5f,"Startup defaults replaced saved source");
    require(v.lightingProfile_->properties.ambient==.17f&&v.lightingProfile_->properties.sunIntensity==.6f,"Saved profile replaced by defaults");
    auto&native=v.ceilingLight_->getComponent<doriax::LightComponent>();auto direction=native.direction;
    for(int i=0;i<4;++i){v.lightingProfileDirty_=true;v.applyLightingProfile();}
    require(std::abs(v.scene_.getGlobalIlluminationIntensity()-.17f)<.00001f&&v.worldFog_!=nullptr,"Profile not applied to actual scene");
    require(native.type==doriax::LightType::DIRECTIONAL&&std::abs(native.intensity-v.profileBaseSunIntensity_*.6f)<.00001f,"Sun intensity compounded or did not apply");
    require(std::abs(native.color.z-v.profileBaseSunColor_.z*.9f)<.00001f&&native.direction==direction,"Profile changed fixed sun angle or compounded color");
    require(!v.room_.empty(),"Lighting profile removed world geometry");
    const auto saved=v.lightingProfile_->properties;
    require(v.setLightingProfile("lighting_api_v0",nullptr),"Profile reset rejected");v.applyLightingProfile();
    require(!v.worldFog_&&v.scene_.getGlobalIlluminationIntensity()==v.profileBaseAmbient_&&native.intensity==v.profileBaseSunIntensity_,"Profile reset did not restore map base");
    require(v.setLightingProfile("lighting_api_v0",&saved),"Profile reapply rejected");v.applyLightingProfile();
    std::cout<<"[LIGHTING_SESSION_SMOKE] mode="<<mode<<" sources=3 intensity=187 generation="<<handle.generation<<" atomic_session_restore_profile_native=PASS\n";
}
void verifyLightRegistry(WorldView&v,bool finish){
    if(!std::getenv("NC_LIGHT_REGISTRY_CHECK"))return;
    auto require=[](bool ok,const char*message){if(!ok)throw std::runtime_error(message);};
    if(!finish){
        auto host=v.gameplayHost();lighting::LightDesc d;d.intensity=8;d.range=16;
        for(unsigned i=0;i<200;++i){d.position={float(int(i%20)-10)*.5f,2,float(int(i/20)-5)*.5f};d.color={i%2?.8f:.3f,.5f,i%2?.3f:.8f};
            require(bool(host.lightCreate("lighting_qa","lamp"+std::to_string(i),d)),"Logical native light admission failed");}
        return;
    }
    require(v.lightRegistry_.lights().size()==200,"Native logical registry lost sources");
    require(v.scene_.getComponentArray<doriax::LightComponent>()->size()<=6,"Native raster light budget exceeded");
    unsigned direct=0,shadow=0,transport=0,indirectOnly=0;
    for(const auto&x:v.lightAllocations_){direct+=x.second.direct;shadow+=x.second.shadow;transport+=x.second.transport;indirectOnly+=x.second.transport&&!x.second.direct;}
    require(direct>0&&direct<=v.lightLimits_.direct&&shadow<=v.lightLimits_.shadow,"Native direct/shadow selection invalid");
    require(transport>direct&&transport<=v.lightLimits_.transport&&indirectOnly>0,"GI still tied to direct selection");
    require(v.worldGI_&&v.worldGI_->snapshot_&&v.worldGI_->snapshot_->lights.size()<=32,"GI budget exceeded");
    require(v.worldGI_->snapshot_->lights.size()>=transport,"Logical GI sources not captured");
    std::cout<<"[LIGHT_REGISTRY_SMOKE] registered=200 direct="<<direct<<" shadow="<<shadow<<" gi="<<transport<<" indirect_only="<<indirectOnly<<" ownership_budgets_native_transport=PASS\n";
}
void verifyCustomGICapture(WorldView&v){
    auto require=[](bool ok,const char*message){if(!ok)throw std::runtime_error(message);};
    require(!v.environmentOwner_.empty()&&v.environment_.replaceRoom&&v.environment_.worldGI,"Custom GI opt-in missing");
    require(v.room_.empty(),"Provisional concrete room leaked into custom GI");
    require(v.worldGI_&&v.worldGI_->field(),"Custom world GI field not published");
    const auto&field=*v.worldGI_->field();const auto snapshot=v.worldGI_->snapshot_;
    require(snapshot&&field.metrics.revision==snapshot->revision,"Custom GI scene revision not current");
    require(field.metrics.triangles>14000&&field.metrics.initializedProbes>0,"Custom visual GLB geometry not traced");
    require(std::abs(field.origin.y-float(v.environment_.giMin.y)-.12f)<.001f,"GI still uses provisional room bounds");
    require(std::abs(field.origin.y+field.step.y*(field.counts[1]-1)-float(v.environment_.giMax.y)+.12f)<.001f,"Custom GI volume height mismatch");
    require(std::any_of(snapshot->materials.begin(),snapshot->materials.end(),[](const gi::Material&m){return bool(m.texture);}),"GLB texture missing from transport after upload");
    require(v.worldGI_->boundDraws()>0,"Custom GI shader bindings missing");
    float energy=0;for(unsigned i=0;i<field.metrics.totalProbes;++i){const auto&c=field.atlas[i*gi::atlasWidth];energy+=std::abs(c.r)+std::abs(c.g)+std::abs(c.b);}
    require(energy>0,"Custom GI contains no indirect light");
    std::cout<<"[CUSTOM_GI_SMOKE] actual_glb_textures_bounds_transport=PASS triangles="<<field.metrics.triangles<<" initialized="<<field.metrics.initializedProbes<<" probes="<<field.metrics.totalProbes<<" energy="<<energy<<'\n';
    const auto eye=v.camera_.getPosition(),forward=(v.camera_.getTarget()-eye).normalized(),up=v.camera_.getUp();
    std::cout<<"[CUSTOM_GI_CAMERA] eye="<<eye.x<<','<<eye.y<<','<<eye.z
             <<" forward="<<forward.x<<','<<forward.y<<','<<forward.z
             <<" up="<<up.x<<','<<up.y<<','<<up.z<<" vfov="<<v.camera_.getYFov()<<'\n';
}
void turnGICamera(WorldView&v){auto p=v.camera_.getPosition();float offset=0;if(std::getenv("NC_TAA_MOTION")){static float phase=0;phase+=.01f;offset=3*std::sin(phase);}v.camera_.setTarget(p.x+offset,1.5f,p.z+10);}
void prepareGICapture(WorldView& v){
    verifyLightingSceneCapture(v.scene_);
    verifyLightRegistry(v,false);
    for(auto&s:v.room_)s->setColor(.95f,.95f,.95f);v.ceilingLight_->setColor(1,1,1);
    const float x=v.roomHalfWidth*.65f,z=v.roomHalfDepth*.72f;v.playerBody_->setPosition({x,.95f,z});v.playerBody_->setLinearVelocity({0,0,0});
}
void verifyGICapture(WorldView& v,bool enabled){
    verifyLightRegistry(v,true);
    if(std::getenv("NC_TAA_CHECK")&&(!v.temporalAA_||v.temporalAA_->frames()<8))throw std::runtime_error("TAA failed to accumulate native frames");
    if(std::getenv("NC_TAA_CHECK"))v.temporalAA_->validate();
    if(!v.worldGI_)throw std::runtime_error("GI native subsystem missing");auto*f=v.worldGI_->field();
    if(enabled&&(!f||f->atlas.empty()))throw std::runtime_error("GI worker did not publish field");
    if(!enabled&&f)throw std::runtime_error("Off GI still traces");
    if(!v.worldGI_->boundDraws())throw std::runtime_error("GI shader resources not bound by renderer");
    const unsigned strength=v.worldGI_->smoothing(),passes=v.worldGI_->filterPasses();
    if(std::getenv("NC_GI_CAPTURE_FILTER"))v.worldGI_->captureFilter();
    if(enabled&&strength&&passes!=strength)throw std::runtime_error("GPU GI filtering passes missing");
    if((!enabled||!strength)&&passes)throw std::runtime_error("Disabled GPU GI filter still renders");
    std::ofstream evidence("world-gi-evidence.json");evidence<<"{\"enabled\":"<<(enabled?"true":"false");
    if(f){unsigned valid=0;for(unsigned i=0;i<f->metrics.totalProbes;++i)if(f->atlas[i*gi::atlasWidth+gi::dataOffset].a>.5)++valid;
        auto e=f->irradiance({-v.roomHalfWidth+2.7f,.01f,.8f},{0,1,0});auto ceiling=f->irradiance({2,v.roomHeight-.01f,2},{0,-1,0});
        if(valid<f->metrics.totalProbes*.5)throw std::runtime_error("GI field insufficient coverage: valid="+std::to_string(valid)+" total="+std::to_string(f->metrics.totalProbes)+" initialized="+std::to_string(f->metrics.initializedProbes)+" refined="+std::to_string(f->metrics.refinedProbes));
        if(e.x<=0||ceiling.x<=0)throw std::runtime_error("GI no transported light");
        evidence<<",\"revision\":"<<f->metrics.revision<<",\"probes\":"<<f->metrics.totalProbes<<",\"valid\":"<<valid<<",\"triangles\":"<<f->metrics.triangles<<",\"floor_rgb\":["<<e.x<<','<<e.y<<','<<e.z<<"],\"ceiling_rgb\":["<<ceiling.x<<','<<ceiling.y<<','<<ceiling.z<<"]";
        // Save the actual atlas so interpolation/history can be inspected offline.
        std::ofstream raw("world-gi-atlas.bin",std::ios::binary);raw.write(reinterpret_cast<const char*>(f->atlas.data()),std::streamsize(f->atlas.size()*sizeof(gi::Texel)));
        std::cout<<"[GI] probes="<<valid<<'/'<<f->metrics.totalProbes<<" red_floor="<<e.x<<','<<e.y<<','<<e.z<<'\n';
    }evidence<<",\"filter_strength\":"<<strength<<",\"filter_passes\":"<<passes<<"}";std::cout<<"[GI_SMOKE] native_world_transport=ok gpu_filter_passes="<<passes<<"\n";
}
}
