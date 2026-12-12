#include "platform/GLPlatform.h"
#include "SunShafts.h"
#include "component/InstancedMeshComponent.h"
#include "AtmosphereBridge.h"
#include "HdrBridge.h"
#include "ShadowSizeBridge.h"
#include "component/LightComponent.h"
#include "component/MeshComponent.h"
#include "component/Transform.h"
#include "json.hpp"
#include "shader/ShaderDataSerializer.h"
#include "pool/ShaderPool.h"
#include "Engine.h"
#include "stb_image_write.h"
#include <map>
#include <array>
#include <cstring>
#include <cstdlib>
#include <cmath>
#include <vector>
#include <iostream>
#include <stdexcept>
#include <fstream>
#include <algorithm>
#include "LightingStyle.h"
namespace nc {
using namespace doriax;
namespace {std::map<Scene*,SunShafts*> atmospheres;}
SunShafts::SunShafts(Scene& scene,Entity light,Vector3 minimum,Vector3 maximum):scene_(scene),light_(light),fillOrigin_(minimum){
    const auto extent=maximum-minimum;
    auto count=[](float size){return unsigned(std::clamp(int(std::ceil(size/3.f))+1,2,32));};
    fillX_=count(extent.x);fillY_=count(extent.y);fillZ_=count(extent.z);
    fillStep_={extent.x/(fillX_-1),extent.y/(fillY_-1),extent.z/(fillZ_-1)};
    try{
        std::ifstream file("assets/rendering/shadow_style.json");if(file){nlohmann::json j;file>>j;
            const float strength=j.value("small_object_neutrality",1.f),small=j.value("fully_neutral_size_m",.5f),large=j.value("normal_shadow_size_m",3.f);
            const unsigned resolution=j.value("mask_resolution",2048u);
            if(!std::isfinite(strength)||strength<0||strength>1||!std::isfinite(small)||!std::isfinite(large)||small<=0||large<=small||large>1000||(resolution!=512&&resolution!=1024&&resolution!=2048))throw std::runtime_error("invalid shadow style");
            neutrality_=strength;smallSize_=small;largeSize_=large;maskResolution_=resolution;
        }
    }catch(const std::exception& e){std::cerr<<"[SHADOW_SIZE] defaults: "<<e.what()<<'\n';}
    if(std::getenv("NC_SHADOW_SIZE_OFF"))neutrality_=0;
    try{
        std::ifstream file("assets/rendering/light_falloff.json");if(file){nlohmann::json j;file>>j;
            const float strength=j.value("sun_fill_strength",1.f),reference=j.value("sun_bounce_reference_irradiance",.12f),minimum=j.value("minimum_sky_fill",.18f);
            if(!std::isfinite(strength)||strength<0||strength>1||!std::isfinite(reference)||reference<.005f||reference>4||!std::isfinite(minimum)||minimum<0||minimum>1)throw std::runtime_error("invalid light falloff");
            fillFalloff_=strength;fillReference_=reference;minimumFill_=minimum;
            const auto sky=j.value("balanced_sky_fill",.34f);
            if(balancedLighting()&&std::isfinite(sky)&&sky>=0&&sky<=1)minimumFill_=sky;
        }
    }catch(const std::exception& e){std::cerr<<"[LIGHT_FALLOFF] defaults: "<<e.what()<<'\n';}
    defaultMinimumFill_=minimumFill_;
    if(std::getenv("NC_LIGHT_FALLOFF_OFF"))fillFalloff_=0;
    atmospheres[&scene]=this;
    shadow_size::bridge::begin=[](Scene*s,LightComponent& light){auto i=atmospheres.find(s);return i!=atmospheres.end()&&i->second->beginSizeMask(light);};
    shadow_size::bridge::beginIds=[](Scene*s,unsigned w,unsigned h,bool light){
        auto it=atmospheres.find(s);return it!=atmospheres.end()&&it->second->beginIds(w,h,light);
    };
    shadow_size::bridge::endIds=[](Scene*s){auto it=atmospheres.find(s);if(it!=atmospheres.end())it->second->endIds();};
    shadow_size::bridge::end=[](Scene*s){auto i=atmospheres.find(s);if(i!=atmospheres.end())i->second->endSizeMask();};
    shadow_size::bridge::parameters=[](Scene*s,const MeshComponent& mesh,float* p){auto i=atmospheres.find(s);if(i!=atmospheres.end())i->second->casterParameters(mesh,p);};
    atmosphere::bridge::active=[](Scene*s){auto i=atmospheres.find(s);return i!=atmospheres.end()&&i->second->available();};
    atmosphere::bridge::resolve=[](Scene*s,CameraComponent&c,TextureRender&color,TextureRender&depth,TextureRender*shadow,const Vector4*rects,unsigned slots,unsigned w,unsigned h)->TextureRender*{
        auto i=atmospheres.find(s);return i==atmospheres.end()?&color:i->second->resolve(c,color,depth,shadow,rects,slots,w,h);
    };
}
SunShafts::~SunShafts(){auto i=atmospheres.find(&scene_);if(i!=atmospheres.end()&&i->second==this)atmospheres.erase(i);destroyTargets();lightReach_.destroyFramebuffer();sizeMask_.destroyFramebuffer();lightIds_.destroyFramebuffer();receiverIds_.destroyFramebuffer();if(pipeline_.id)sg_destroy_pipeline(pipeline_);if(hdrPipeline_.id)sg_destroy_pipeline(hdrPipeline_);shader_.destroyShader();hdrShader_.destroyShader();if(cloudPipeline_.id)sg_destroy_pipeline(cloudPipeline_);cloudShader_.destroyShader();std::cout<<"[SUN_SHAFTS] frames="<<frames_<<'\n';}
bool SunShafts::beginSizeMask(LightComponent& light){
    if(&light!=&scene_.getComponent<LightComponent>(light_))return false;
    sizeReady_=lightIdsReady_=receiverIdsReady_=false;
    if(!enabled_||cloudProjection_||(neutrality_<=0&&fillFalloff_<=0)||!available())return false;
    if(!sizeMask_.isCreated()){
        if(!sizeMask_.createFramebuffer(TextureType::TEXTURE_2D,maskResolution_,maskResolution_,TextureFilter::LINEAR,TextureFilter::LINEAR,TextureWrap::CLAMP_TO_EDGE,TextureWrap::CLAMP_TO_EDGE,false))return false;
        std::cout<<"[SHADOW_SIZE] mask="<<maskResolution_<<" neutral_below_m="<<smallSize_<<" original_above_m="<<largeSize_<<" strength="<<neutrality_<<'\n';
    }
    // Component pointers are used only during this render pass, never across
    // registry mutations or frames. Persistent overrides are keyed by Entity.
    frameSizes_.clear();auto meshes=scene_.getComponentArray<MeshComponent>();
    for(std::size_t i=0;i<meshes->size();++i){auto& mesh=meshes->getComponentFromIndex(i);const auto entity=meshes->getEntity(i);
        auto found=casterSizes_.find(entity);float size=largeSize_;
        if(found!=casterSizes_.end())size=found->second;
        else if(auto* transform=scene_.findComponent<Transform>(entity)){
            const auto bounds=mesh.aabb.getSize(),scale=transform->worldScale;
            const float x=std::abs(bounds.x*scale.x),y=std::abs(bounds.y*scale.y),z=std::abs(bounds.z*scale.z);
            size=std::max({x,y,z});
        }
        if(!std::isfinite(size)||size<.0001f)size=largeSize_;
        const float t=std::clamp((size-smallSize_)/(largeSize_-smallSize_),0.f,1.f);
        // R8 describes tint only. Every caster uses the same ambient attenuation.
        frameSizes_[&mesh]=1.f-t*t*(3.f-2.f*t);
    }
    sizePass_.setClearColor({0,0,0,0});sizePass_.setClearDepth(1);sizePass_.startRenderPass(&sizeMask_);
    sizePass_.applyViewport({0,0,float(maskResolution_),float(maskResolution_)});sizePass_.applyScissor({0,0,float(maskResolution_),float(maskResolution_)});
    sizeDrawing_=true;return true;
}
void SunShafts::endSizeMask(){sizePass_.endRenderPass();sizeDrawing_=false;sizeReady_=true;frameSizes_.clear();}
void SunShafts::casterParameters(const MeshComponent& mesh,float* p){
    if(idDrawing_){
        auto it=frameIds_.find(&mesh);
        if(it!=frameIds_.end()){
            const auto id=it->second;
            for(unsigned byte=0;byte<3;++byte)p[byte]=float((id>>(8*byte))&255u)/255.f;
        }
        p[3]=3;
        return;
    }
    if(!sizeDrawing_)return;auto it=frameSizes_.find(&mesh);p[0]=it==frameSizes_.end()?0:it->second;p[3]=2; // R: neutrality, GB: packed light depth, A: geometry.
}
bool SunShafts::beginIds(unsigned width,unsigned height,bool light){
    if(!sizeReady_)return false;
    auto& target=light?lightIds_:receiverIds_;
    if(light)width=height=maskResolution_;
    if(!light&&target.isCreated()&&(receiverWidth_!=width||receiverHeight_!=height))
        target.destroyFramebuffer();
    if(!target.isCreated()&&!target.createFramebuffer(TextureType::TEXTURE_2D,width,height,
        TextureFilter::NEAREST,TextureFilter::NEAREST,TextureWrap::CLAMP_TO_EDGE,TextureWrap::CLAMP_TO_EDGE,false))return false;
    if(light){
        frameIds_.clear();
        std::unordered_map<Entity,std::uint32_t> ids;
        auto meshes=scene_.getComponentArray<MeshComponent>();
        for(std::size_t i=0;i<meshes->size();++i){
            const auto entity=meshes->getEntity(i);
            if(scene_.findComponent<InstancedMeshComponent>(entity))continue;
            const auto group=shadowOwners_.find(entity);
            const auto owner=group==shadowOwners_.end()?entity:group->second;
            const auto id=ids.try_emplace(owner,std::uint32_t(ids.size()+1)).first->second;
            // The high bit tags thin scatter in both ID passes. Keep the low 23 bits for identity.
            if(id<=0x7fffffu)frameIds_[&meshes->getComponentFromIndex(i)]=id|(grass_.count(entity)?0x800000u:0u);
        }
    }
    if(!light){receiverWidth_=width;receiverHeight_=height;}
    sizePass_.setClearColor({0,0,0,0});
    sizePass_.setClearDepth(1);
    sizePass_.startRenderPass(&target);
    sizePass_.applyViewport({0,0,float(width),float(height)});
    sizePass_.applyScissor({0,0,float(width),float(height)});
    idDrawing_=true;
    (light?lightIdsReady_:receiverIdsReady_)=true;
    return true;
}
void SunShafts::endIds(){sizePass_.endRenderPass();idDrawing_=false;}
void SunShafts::setEnabled(bool enabled){
    if(enabled_==enabled)return;enabled_=enabled;
    // Changing offscreen participation changes the GL projection convention.
    auto cameras=scene_.getComponentArray<CameraComponent>();for(std::size_t i=0;i<cameras->size();++i)cameras->getComponentFromIndex(i).needUpdate=true;
}
void SunShafts::destroyTargets(){scattering_.destroyFramebuffer();composite_.destroyFramebuffer();width_=height_=0;}
bool SunShafts::available(){
    if(cloudProjection_)return loadCloudProjection();
    if(!enabled_||std::getenv("NC_SUN_SHAFTS_OFF"))return false;
    if(loaded_)return true;if(failed_||!Engine::isViewLoaded())return false;
    ShaderData data;std::string error;const auto backend=ShaderPool::getSuggestedCliBackend()=="vulkan"?"spirv10":"glsl410";
    if(!ShaderDataSerializer::readFromFile(std::string("shader://sun_shafts_")+backend+".sdat",0x4e435358ull,data,&error)||!shader_.createShader(data)){
        failed_=true;std::cerr<<"[SUN_SHAFTS] disabled: "<<error<<'\n';return false;
    }
    sg_pipeline_desc p{};p.shader=shader_.backend.get();p.primitive_type=SG_PRIMITIVETYPE_TRIANGLES;p.sample_count=1;p.color_count=1;
    p.depth.pixel_format=SG_PIXELFORMAT_DEPTH;p.depth.compare=SG_COMPAREFUNC_ALWAYS;p.colors[0].pixel_format=SG_PIXELFORMAT_RGBA8;p.colors[0].write_mask=SG_COLORMASK_RGBA;
    pipeline_=sg_make_pipeline(p);loaded_=sg_query_pipeline_state(pipeline_)==SG_RESOURCESTATE_VALID;failed_=!loaded_;
    if(loaded_){std::cout<<"[SUN_SHAFTS] enabled half_resolution steps=64 shadow_occlusion=1\n";
        std::cout<<"[LIGHT_FALLOFF] strength="<<fillFalloff_<<" reference_irradiance="<<fillReference_<<" minimum_fill="<<minimumFill_<<" fixed_sources=1024 world_anchored=1\n";}return loaded_;
}
bool SunShafts::loadCloudProjection(){
    if(cloudPipeline_.id&&!cloudFailed_)return true;
    if(cloudFailed_||!Engine::isViewLoaded())return false;
    ShaderData data;
    std::string error;
    const auto backend=ShaderPool::getSuggestedCliBackend()=="vulkan"?"spirv10":"glsl410";
    if(!ShaderDataSerializer::readFromFile(std::string("shader://cloud_projection_")+backend+".sdat",
                                         0x4e43434cull,data,&error)||!cloudShader_.createShader(data)){
        cloudFailed_=true;
        std::cerr<<"[CLOUDS] shader unavailable: "<<error<<'\n';
        return false;
    }
    sg_pipeline_desc desc{};
    desc.shader=cloudShader_.backend.get();
    desc.primitive_type=SG_PRIMITIVETYPE_TRIANGLES;
    desc.sample_count=1;
    desc.color_count=1;
    desc.depth.pixel_format=SG_PIXELFORMAT_DEPTH;
    desc.depth.compare=SG_COMPAREFUNC_ALWAYS;
    desc.colors[0].pixel_format=SG_PIXELFORMAT_RGBA8;
    desc.colors[0].write_mask=SG_COLORMASK_RGBA;
    cloudPipeline_=sg_make_pipeline(desc);
    cloudFailed_=sg_query_pipeline_state(cloudPipeline_)!=SG_RESOURCESTATE_VALID;
    if(!cloudFailed_)std::cout<<"[CLOUDS] projected landscape shadows enabled\n";
    return !cloudFailed_;
}
TextureRender* SunShafts::projectClouds(CameraComponent& camera,TextureRender& color,TextureRender& depth,
    TextureRender& shadow,const Vector4& rect,const LightComponent& light,unsigned w,unsigned h){
    if(hdr::bridge::enabled(&scene_))return &color;
    if(w!=width_||h!=height_){
        destroyTargets();
        if(!composite_.createFramebuffer(TextureType::TEXTURE_2D,w,h,TextureFilter::LINEAR,TextureFilter::LINEAR,
                                         TextureWrap::CLAMP_TO_EDGE,TextureWrap::CLAMP_TO_EDGE,false)){
            cloudFailed_=true;
            camera.needUpdate=true;
            return &color;
        }
        width_=w;height_=h;
    }
    std::array<float,48> params{};
    const auto inverse=camera.viewProjectionMatrix.inverse(),invView=camera.viewMatrix.inverse();
    std::memcpy(params.data(),static_cast<const float*>(inverse),64);
    std::memcpy(params.data()+16,static_cast<const float*>(light.cameras[0].lightViewProjectionMatrix),64);
    params[32]=invView[3][0];params[33]=invView[3][1];params[34]=invView[3][2];params[35]=std::max(100.f,camera.farClip);
    params[36]=-light.worldDirection.x;params[37]=-light.worldDirection.y;params[38]=-light.worldDirection.z;
    params[40]=cloudOrigin_.x;params[41]=cloudOrigin_.y;params[42]=cloudOrigin_.z;params[43]=145.f;
    params[44]=rect.x;params[45]=rect.y;params[46]=rect.z;params[47]=rect.w;
    pass_.setClearColor({0,0,0,0});
    pass_.setClearDepth();
    pass_.startRenderPass(&composite_);
    sg_apply_pipeline(cloudPipeline_);
    TextureRender* textures[]{&color,&depth,&shadow};
    sg_bindings bindings{};
    for(int i=0;i<3;++i){
        bindings.views[i]=textures[i]->backend.getView();
        bindings.samplers[i]=textures[i]->backend.getSampler();
    }
    sg_apply_bindings(bindings);
    sg_apply_uniforms(0,{params.data(),sizeof(params)});
    sg_draw(0,3,1);
    pass_.endRenderPass();
    return &composite_.getColorTexture();
}
TextureRender* SunShafts::resolve(CameraComponent& camera,TextureRender& color,TextureRender& depth,TextureRender* shadow,const Vector4* rects,unsigned slots,unsigned w,unsigned h){
    if(!available()||!shadow||!w||!h)return &color;
    const auto& light=scene_.getComponent<LightComponent>(light_);
    if(light.type!=LightType::DIRECTIONAL||!light.shadows||light.shadowMapIndex<0||unsigned(light.shadowMapIndex)>=slots)return &color;
    if(cloudProjection_)return projectClouds(camera,color,depth,*shadow,rects[light.shadowMapIndex],light,w,h);
    const bool hdr=hdr::bridge::enabled(&scene_);
    if(hdr&&!hdrLoaded_){
        ShaderData data;std::string error;const auto backend=ShaderPool::getSuggestedCliBackend()=="vulkan"?"spirv10":"glsl410";
        if(!ShaderDataSerializer::readFromFile(std::string("shader://sun_shafts_hdr_")+backend+".sdat",0x4e435358ull,data,&error)||!hdrShader_.createShader(data)){std::cerr<<"[SUN_SHAFTS] HDR shader unavailable: "<<error<<'\n';return &color;}
        sg_pipeline_desc desc{};desc.shader=hdrShader_.backend.get();desc.primitive_type=SG_PRIMITIVETYPE_TRIANGLES;desc.sample_count=1;desc.color_count=1;desc.depth.pixel_format=SG_PIXELFORMAT_DEPTH;desc.depth.compare=SG_COMPAREFUNC_ALWAYS;desc.colors[0].pixel_format=SG_PIXELFORMAT_RGBA16F;desc.colors[0].write_mask=SG_COLORMASK_RGBA;
        hdrPipeline_=sg_make_pipeline(desc);hdrLoaded_=sg_query_pipeline_state(hdrPipeline_)==SG_RESOURCESTATE_VALID;if(!hdrLoaded_)return &color;
        std::cout<<"[SUN_SHAFTS] HDR composite enabled\n";
    }
    if(w!=width_||h!=height_||hdr!=hdrTarget_){
        destroyTargets();hdrTarget_=hdr;
        auto make=[](FramebufferRender& f,unsigned x,unsigned y){return f.createFramebuffer(TextureType::TEXTURE_2D,x,y,TextureFilter::LINEAR,TextureFilter::LINEAR,TextureWrap::CLAMP_TO_EDGE,TextureWrap::CLAMP_TO_EDGE,false);};
        // The volume is depth-aware upsampled. Keep its ray budget tied to the display.
        const auto viewport = Engine::getViewRect();
        const unsigned sw = viewport.getWidth() >= 1 ? std::min(w, unsigned(viewport.getWidth())) : w;
        const unsigned sh = viewport.getHeight() >= 1 ? std::min(h, unsigned(viewport.getHeight())) : h;
        if(!make(scattering_,(sw+1)/2,(sh+1)/2)){failed_=true;destroyTargets();camera.needUpdate=true;return &color;}
        hdr::bridge::Allocation hdrAllocation(hdr);
        if(!make(composite_,w,h)){failed_=true;destroyTargets();camera.needUpdate=true;return &color;}
        width_=w;height_=h;std::cout<<"[SUN_SHAFTS] target_size="<<w<<'x'<<h<<'\n';
    }
    if(useFillFalloff_&&fillFalloff_>0&&!lightReach_.isCreated()&&!lightReach_.createFramebuffer(TextureType::TEXTURE_2D,fillX_*fillZ_,fillY_,TextureFilter::NEAREST,TextureFilter::NEAREST,TextureWrap::CLAMP_TO_EDGE,TextureWrap::CLAMP_TO_EDGE,false)){
        fillFalloff_=0;std::cerr<<"[LIGHT_FALLOFF] allocation fallback: keeping existing sunlight\n";
    }
    std::array<float,88> p{};auto inverse=camera.viewProjectionMatrix.inverse();auto invView=camera.viewMatrix.inverse();
    std::memcpy(p.data(),static_cast<const float*>(inverse),64);std::memcpy(p.data()+16,static_cast<const float*>(light.cameras[0].lightViewProjectionMatrix),64);
    p[32]=invView[3][0];p[33]=invView[3][1];p[34]=invView[3][2];p[35]=64;
    p[36]=-light.worldDirection.x;p[37]=-light.worldDirection.y;p[38]=-light.worldDirection.z;p[39]=.012f;
    p[40]=1;p[41]=.89f;p[42]=.72f;p[43]=light.intensity*.45f;
    const auto& rect=rects[light.shadowMapIndex];p[44]=rect.x;p[45]=rect.y;p[46]=rect.z;p[47]=rect.w;
    p[48]=float(w);p[49]=float(h);p[50]=camera.nearClip;p[51]=camera.farClip;
    p[53]=64;p[54]=neutrality_;p[55]=lightIdsReady_&&receiverIdsReady_?2.f:(sizeReady_?1.f:0.f);
    const auto inverseLight=light.cameras[0].lightViewProjectionMatrix.inverse();std::memcpy(p.data()+56,static_cast<const float*>(inverseLight),64);
    p[72]=useFillFalloff_?fillFalloff_:0.f;p[73]=fillReference_;p[74]=minimumFill_;p[75]=scene_.getGlobalIlluminationIntensity();
    p[76]=fillOrigin_.x;p[77]=fillOrigin_.y;p[78]=fillOrigin_.z;p[79]=light.intensity;
    p[80]=fillStep_.x;p[81]=fillStep_.y;p[82]=fillStep_.z;p[83]=light.shadowNormalBias;
    p[84]=float(fillX_);p[85]=float(fillY_);p[86]=float(fillZ_);p[87]=light.shadowBias;
    for(unsigned mode:{2u,0u,1u}){
        if(mode==2&&p[72]<=0)continue;
        p[52]=float(mode);auto& target=mode==2?lightReach_:mode==1?composite_:scattering_;
        pass_.setClearColor(Vector4(0,0,0,0));pass_.setClearDepth();pass_.startRenderPass(&target);sg_apply_pipeline(mode==1&&hdr?hdrPipeline_:pipeline_);
        TextureRender* textures[]{&color,&depth,shadow,mode==1?&scattering_.getColorTexture():&color,
            sizeReady_?&sizeMask_.getColorTexture():&color,mode!=2&&lightReach_.isCreated()?&lightReach_.getColorTexture():&color,
            lightIdsReady_?&lightIds_.getColorTexture():&color,receiverIdsReady_?&receiverIds_.getColorTexture():&color};
        sg_bindings bindings{};
        for(int i=0;i<8;++i){bindings.views[i]=textures[i]->backend.getView();bindings.samplers[i]=textures[i]->backend.getSampler();}
        sg_apply_bindings(bindings);sg_apply_uniforms(0,{p.data(),sizeof(p)});sg_draw(0,3,1);pass_.endRenderPass();
    }
    ++frames_;if(frames_==100&&(std::getenv("NC_SHAFTS_CAPTURE")||std::getenv("NC_SHADOW_SIZE_CAPTURE")))capture();return &composite_.getColorTexture();
}
void SunShafts::capture(){
#ifdef SOKOL_GLCORE
    if(sizeReady_&&std::getenv("NC_SHADOW_SIZE_CAPTURE")){
        auto& texture=sizeMask_.getColorTexture();std::vector<unsigned char> pixels(std::size_t(maskResolution_)*maskResolution_*4);
        GLint previous=0;glGetIntegerv(GL_TEXTURE_BINDING_2D,&previous);glBindTexture(GL_TEXTURE_2D,texture.backend.getGLHandler());glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());glBindTexture(GL_TEXTURE_2D,GLuint(previous));
        unsigned small=0,large=0;for(std::size_t i=0;i<pixels.size();i+=4){small+=(pixels[i]&1)&&pixels[i+3]>128;large+=!(pixels[i]&1)&&pixels[i+3]>128;}
        stbi_write_png("shadow-size-mask.png",maskResolution_,maskResolution_,4,pixels.data(),maskResolution_*4);
        std::cout<<"[SHADOW_SIZE_CHECK] small_pixels="<<small<<" large_pixels="<<large<<'\n';
    }
    if(!std::getenv("NC_SHAFTS_CAPTURE"))return;
    auto& texture=scattering_.getColorTexture();const auto desc = sg_query_image_desc(texture.backend.get());
    const unsigned w = desc.width, h = desc.height;
    std::vector<unsigned char> pixels(std::size_t(w)*h*4);
    GLint previous=0;glGetIntegerv(GL_TEXTURE_BINDING_2D,&previous);glBindTexture(GL_TEXTURE_2D,texture.backend.getGLHandler());glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());glBindTexture(GL_TEXTURE_2D,GLuint(previous));
    double energy=0;unsigned visible=0;for(std::size_t i=0;i<pixels.size();i+=4){energy+=std::pow(pixels[i]/255.,2);visible+=pixels[i]>5;pixels[i+3]=255;}
    stbi_write_png("sun-shafts-volume.png",w,h,4,pixels.data(),w*4);
    std::cout<<"[SUN_SHAFTS_CHECK] visible_pixels="<<visible<<" mean_energy="<<energy/(w*h)<<'\n';
    if(!visible)throw std::runtime_error("Sun scattering GPU pass returned no energy");
#endif
}
}
