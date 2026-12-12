#include "session/SessionStore.h"
#include "WorldGIRender.h"
#include "diagnostics/Diagnostics.h"
#include "WorldGIBridge.h"
#include "component/MeshComponent.h"
#include "component/LightComponent.h"
#include "component/Transform.h"
#include "shader/ShaderData.h"
#include "render/ObjectRender.h"
#include "texture/TextureData.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <iostream>
#include <cstdlib>

namespace nc {
static std::map<doriax::Scene*,WorldGIRender*> views;
static gi::Vec vec(doriax::Vector3 v){return{v.x,v.y,v.z};}
using ProfileClock=std::chrono::steady_clock;
static double elapsedMs(ProfileClock::time_point start){
    return std::chrono::duration<double,std::milli>(ProfileClock::now()-start).count();
}
WorldGIRender::WorldGIRender(doriax::Scene&s,gi::Config c,gi::Bounds b):scene_(s),config_(c),transport_(c,b){
    volume_=b;reducedSampling_=c.quality==gi::Quality::low;
    config_.validate();views[&s]=this;
    if(c.quality==gi::Quality::off){
        // GI-off bindings need only initialized zero texels, no float images,
        // worker, per-frame uploads or screen geometry/filter targets.
        unsigned char zero[4]{};void* data[6]{zero};std::size_t sizes[6]{sizeof zero};
        atlas_.createTexture("GI off",1,1,doriax::ColorFormat::RGBA,doriax::TextureType::TEXTURE_2D,1,data,sizes,doriax::TextureFilter::NEAREST,doriax::TextureFilter::NEAREST,doriax::TextureWrap::CLAMP_TO_EDGE,doriax::TextureWrap::CLAMP_TO_EDGE);
    }else atlas_.createDynamicTexture("World GI empty",gi::atlasWidth,1);
    height_=1;
    gi::bridge::bind=[](doriax::Scene*scene,doriax::ObjectRender&render,doriax::ShaderData&sd){auto it=views.find(scene);
        if(it!=views.end())it->second->bind(render,sd);
        else if(!views.empty())views.begin()->second->bind(render,sd,false); // shared lit shaders in the separate viewmodel scene
    };
    // Probe-space filtering needs no camera G-buffer or per-frame reprojection.
    gi::bridge::needsGBuffer=[](doriax::Scene*){return false;};
    gi::bridge::prepare=nullptr;
    // One active gameplay world; measure the complete stacked render frame,
    // including shadows, viewmodel, UI and the final composite, without nested queries.
    gi::bridge::frame=[](doriax::Scene*scene,bool begin){if(!scene&&!views.empty())views.begin()->second->frame(begin);};
    scene_.setGlobalIllumination(c.quality==gi::Quality::off?0.08f:0.f,doriax::Vector3(.80f,.86f,.94f));
    if(const char* profiling=std::getenv("NC_GI_PROFILE");profiling&&std::string(profiling)=="1"){
        metrics_.open(SessionStore::logPath("world-gi-metrics.csv"));
        if(metrics_){
            profiler_=std::make_unique<WorldGIProfiler>();
            if(c.quality!=gi::Quality::off&&c.smoothing)filterProfiler_=std::make_unique<WorldGIProfiler>();
            metrics_<<"frame,backend,quality,frame_gpu_ms,frame_ms,local_video_bytes,revision,job,probes,total_probes,rays,trace_cpu_ms,bvh_cpu_ms,atlas_bytes,bvh_bytes,irradiance_r,irradiance_g,irradiance_b,time_sec,initialized_probes,refined_probes,filter_passes,filter_width,filter_height,transport_device,light_rays,scene_updates,invalidated_probes,preserved_probes,pending_probes,pending_audits,dependency_bytes,converged_probes,capture_cpu_ms,upload_cpu_ms,filter_gpu_ms,detail_regions\n";
        }
    }
    if(!profiler_&&diagnostics::debugging())profiler_=std::make_unique<WorldGIProfiler>();
}
WorldGIRender::~WorldGIRender(){views.erase(&scene_);atlas_.destroyTexture();}
std::shared_ptr<const gi::Snapshot> WorldGIRender::capture(const std::vector<doriax::Shape*>& shapes,const std::vector<doriax::Entity>& meshes,
                                                          const std::vector<doriax::Entity>& immutableMeshes){
    std::vector<doriax::Entity> roots=meshes;for(auto*shape:shapes)roots.push_back(shape->getEntity());
    roots.insert(roots.end(),immutableMeshes.begin(),immutableMeshes.end());
    textures_.begin();
    auto visual=visualScene_.capture(scene_,roots,[this](doriax::Texture&t,bool srgb,doriax::Entity owner){return textures_.read(scene_,owner,t,srgb);},immutableMeshes);
    textures_.end();
    std::vector<gi::Light> lights;
    auto native=scene_.getComponentArray<doriax::LightComponent>();
    for(std::size_t i=0;i<native->size();++i){
        auto entity=native->getEntity(i);
        if(std::find(transientLights_.begin(),transientLights_.end(),unsigned(entity))!=transientLights_.end())continue;
        auto&l=native->getComponentFromIndex(i);
        auto matrix=worldTransform(scene_,entity);
        if(!matrix)throw std::runtime_error("GI light transform: "+matrix.diagnostic);
        gi::Light out;out.type=l.type==doriax::LightType::DIRECTIONAL?gi::LightType::directional:l.type==doriax::LightType::SPOT?gi::LightType::spot:gi::LightType::point;
        out.position=matrix.transform.point({});
        // Existing legacy lights are unparented. Public nested light bindings
        // require their own renderer-matched rotation adapter in the next stage.
        auto&t=scene_.getComponent<doriax::Transform>(entity);
        out.direction=vec(t.rotation*l.direction).unit();out.color=vec(l.color);out.intensity=l.intensity;out.range=l.range;out.inner=l.innerConeCos;out.outer=l.outerConeCos;
        lights.push_back(out);
    }
    for(const auto&light:logicalLights_)if(lights.size()<32)lights.push_back(light);
    auto&transport=legacyTransport_.capture(visual,lights);
    std::string issues;std::size_t issueCount=0;
    auto appendIssue=[&](std::string text){if(issueCount++<16)issues+=text+";";};
    for(const auto&i:visualScene_.issues())appendIssue(std::to_string(i.entity)+":"+std::to_string(i.submesh)+":"+i.code);
    for(const auto&i:transport.diagnostics)appendIssue(std::to_string(i.instance.id)+":"+i.code);
    if(issueCount>16)issues+="total="+std::to_string(issueCount);
    if(issues!=reportedSceneIssues_){reportedSceneIssues_=issues;std::cout<<"[LIGHTING_SCENE] diagnostics="<<(issues.empty()?"none":issues)<<'\n';}
    if(visual.snapshot->revision!=visualRevision_){visualRevision_=visual.snapshot->revision;
        if(std::getenv("NC_LIGHTING_SCENE_DIAGNOSTIC"))std::cout<<"[LIGHTING_SCENE] experimental=0 revision="<<visualRevision_<<" instances="<<visual.snapshot->instances.size()<<" changes="<<visual.changes.size()<<'\n';}
    return transport.scene;
}
void WorldGIRender::update(float dt,const std::vector<doriax::Shape*>& shapes,const doriax::Camera& camera,const std::vector<unsigned>& transientLights,const std::vector<doriax::Entity>& meshes,const std::vector<gi::Light>& logicalLights,const std::vector<doriax::Entity>& immutableMeshes){
    elapsed_+=dt;
    // Keep the fallback initialized across the backend's stream-image ring,
    // including GI Off, where no worker ever replaces it with a probe atlas.
    if(height_==1&&config_.quality!=gi::Quality::off){std::array<gi::Texel,gi::atlasWidth> empty{};atlas_.updateTexture(empty.data(),sizeof(empty));}
    if(config_.quality==gi::Quality::off)return;snapshotTime_-=dt;requestTime_-=dt;logTime_+=dt;
    if(snapshotTime_<=0){
        transientLights_=transientLights;
        logicalLights_=logicalLights;
        const auto started=profiler_?ProfileClock::now():ProfileClock::time_point{};
        try{snapshot_=capture(shapes,meshes,immutableMeshes);}catch(const std::exception&e){std::cerr<<"[GI] disabled: "<<e.what()<<'\n';snapshot_.reset();field_.reset();config_.quality=gi::Quality::off;scene_.setGlobalIllumination(.08f,doriax::Vector3(.80f,.86f,.94f));return;}
        if(profiler_)captureMs_+=elapsedMs(started);
        snapshotTime_=.1f;
    }
    if(auto ready=transport_.take()){if(snapshot_&&ready->metrics.revision==snapshot_->revision&&(!field_||ready->metrics.revision!=field_->metrics.revision||ready->metrics.probes)){if(!ready->error.empty()){std::cerr<<"[GI] worker fallback: "<<ready->error<<'\n';field_.reset();config_.quality=gi::Quality::off;scene_.setGlobalIllumination(.08f,doriax::Vector3(.80f,.86f,.94f));return;}if(reportedTracing_!=ready->metrics.tracing+ready->metrics.fallback){reportedTracing_=ready->metrics.tracing+ready->metrics.fallback;std::cout<<"[GI_TRANSPORT] mode="<<ready->metrics.tracing<<" light_rays="<<ready->metrics.lightRays<<" device="<<ready->metrics.device<<" fallback="<<ready->metrics.fallback<<'\n';}
        const auto started=profiler_?ProfileClock::now():ProfileClock::time_point{};
        field_=ready;
        if(height_!=int(ready->metrics.totalProbes)){atlas_.destroyTexture();height_=int(ready->metrics.totalProbes);atlas_.createDynamicTexture("World GI probes",gi::atlasWidth,height_);}
        atlas_.updateTexture(ready->atlas.data(),ready->atlas.size()*sizeof(gi::Texel));
        if(profiler_)uploadMs_+=elapsedMs(started);
        float params[68]{};parameters(params);
        if(filterProfiler_)filterProfiler_->begin();
        filterReady_=filter_.prepare(atlas_,params,config_.smoothing);
        if(filterProfiler_){filterProfiler_->end();submittedFilter_=filterReady_;}
    }}
    if(requestTime_<=0&&snapshot_){auto p=camera.getPosition();auto direction=camera.getTarget()-p;transport_.request(snapshot_,vec(p),vec(direction));const bool cold=!field_||field_->metrics.revision!=snapshot_->revision||field_->metrics.refinedProbes<field_->metrics.totalProbes;
        // Ultra's dense field otherwise leaves its worker idle between expensive
        // two-bounce jobs. Requests coalesce: never queue stale camera snapshots.
        requestTime_=cold&&config_.quality==gi::Quality::ultra?0.f:1/(cold?60.f:config_.updateHz);}
}
void WorldGIRender::bind(doriax::ObjectRender& render,doriax::ShaderData& sd,bool enabled){
    int slot=-1,ts=-1,ss=-1;for(auto&st:sd.stages)if(st.type==doriax::ShaderStageType::FRAGMENT){for(auto&ub:st.uniformblocks)if(ub.name=="u_fs_worldGI")slot=int(ub.slot);for(auto&t:st.textures)if(t.name=="u_worldGI")ts=int(t.slot);for(auto&s:st.samplers)if(s.name=="u_worldGI_smp")ss=int(s.slot);}
    if(slot<0)return;if(enabled)++boundDraws_;float params[68]{};parameters(params);if(!enabled)params[3]=0;
    render.addTexture({ts,ss},doriax::ShaderStageType::FRAGMENT,&atlas_);
    const std::pair<const char*,const char*> filteredBindings[]{
        {"u_giDepth","u_giDepth_smp"},{"u_giNormal","u_giNormal_smp"},{"u_giFiltered","u_giFiltered_smp"}
    };
    for(const auto& [texture,sampler]:filteredBindings){
        int t=-1,s=-1;
        for(const auto& stage:sd.stages){
            for(const auto& entry:stage.textures)if(entry.name==texture)t=int(entry.slot);
            for(const auto& entry:stage.samplers)if(entry.name==sampler)s=int(entry.slot);
        }
        if(t>=0&&s>=0)render.addTexture({t,s},doriax::ShaderStageType::FRAGMENT,&atlas_);
    }
    if(filterReady_&&params[3]>.5f&&config_.smoothing>0)filter_.bind(render,sd,params);render.applyUniformBlock(slot,sizeof(params),params);
}
void WorldGIRender::parameters(float* params)const{
    // The atlas remains usable while a newer scene revision is being traced.
    // Never alternate between indirect light and black during moving bodies.
    if(field_&&snapshot_){auto&f=*field_;params[0]=f.origin.x;params[1]=f.origin.y;params[2]=f.origin.z;params[3]=1;params[4]=f.step.x;params[5]=f.step.y;params[6]=f.step.z;params[7]=float(height_);params[8]=float(f.counts[0]);params[9]=float(f.counts[1]);params[10]=float(f.counts[2]);}params[11]=reducedSampling_?1.f:0.f;
}

void WorldGIRender::frame(bool begin){
    if(!profiler_)return;
    if(begin){profiler_->begin();return;}profiler_->end();++frameCount_;
    if(diagnostics::debugging()&&frameCount_%120==0)
        diagnostics::log(diagnostics::Level::debug,"PERF","renderer_sample",
            "gpu_frame_ms="+(profiler_->gpuMs()<0?std::string("unavailable"):std::to_string(profiler_->gpuMs()))+
            " frame_interval_ms="+std::to_string(profiler_->frameMs())+" video_usage_bytes="+std::to_string(profiler_->videoBytes()));
    if(!metrics_.is_open())return;
    // Keep SH order fixed by the quality preset: view-dependent GPU timing
    // must not toggle the displayed lighting while the camera moves.
    gi::Metrics m;if(field_)m=field_->metrics;const bool fresh=m.serial!=lastJob_;lastJob_=m.serial;
    auto irradiance=field_?field_->irradiance({0,.01f,0},{0,1,0}):gi::Vec{};
    metrics_<<frameCount_<<','<<profiler_->backend()<<','<<int(config_.quality)<<','<<profiler_->gpuMs()<<','<<profiler_->frameMs()<<','<<profiler_->videoBytes()<<','<<m.revision<<','<<m.serial<<','<<(fresh?m.probes:0)<<','<<m.totalProbes<<','<<(fresh?m.rays:0)<<','<<(fresh?m.traceMs:0)<<','<<(fresh?m.bvhMs:0)<<','<<m.atlasBytes<<','<<m.bvhBytes<<','<<irradiance.x<<','<<irradiance.y<<','<<irradiance.z<<','<<elapsed_<<','<<m.initializedProbes<<','<<m.refinedProbes<<','<<filterPasses()<<','<<filter_.width()<<','<<filter_.height()<<','<<m.tracing<<','<<m.lightRays<<','<<m.sceneUpdates<<','<<m.invalidatedProbes<<','<<m.preservedProbes<<','<<m.pendingProbes<<','<<m.pendingAudits<<','<<m.dependencyBytes<<','<<m.convergedProbes
        <<','<<captureMs_<<','<<uploadMs_<<','<<(submittedFilter_?filterProfiler_->gpuMs():-1)<<','<<(snapshot_?snapshot_->details.size():0)<<'\n';
    captureMs_=uploadMs_=0;submittedFilter_=false;
    if(frameCount_%120==0)metrics_.flush();
}
}
