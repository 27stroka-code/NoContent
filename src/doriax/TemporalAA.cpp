#include "platform/GLPlatform.h"
#include "TemporalAA.h"
#include "TemporalBridge.h"
#include "HdrBridge.h"
#include "shader/ShaderDataSerializer.h"
#include "pool/ShaderPool.h"
#include "Engine.h"
#include <map>
#include <cmath>
#include <cstring>
#include <iostream>
#include <algorithm>
#include <vector>
#include <stdexcept>
#include <cstdlib>
namespace nc {
using namespace doriax;
static std::map<Scene*,TemporalAA*> views;
static float halton(unsigned i,unsigned base){float f=1,r=0;while(i){f/=base;r+=f*(i%base);i/=base;}return r;}
TemporalAA::TemporalAA(Scene&s):scene_(s){views[&s]=this;
    temporal::bridge::active=[](Scene*s){auto it=views.find(s);return it!=views.end()&&it->second->available();};
    temporal::bridge::jitter=[](Scene*s,CameraComponent&c,unsigned w,unsigned h){auto it=views.find(s);if(it!=views.end())it->second->jitter(c,w,h);};
    temporal::bridge::resolve=[](Scene*s,CameraComponent&c,TextureRender&color,TextureRender&depth,unsigned w,unsigned h)->TextureRender*{auto it=views.find(s);return it==views.end()?&color:it->second->resolve(c,color,depth,w,h);};
}
TemporalAA::~TemporalAA(){views.erase(&scene_);resetTargets();if(pipeline_.id)sg_destroy_pipeline(pipeline_);if(hdrPipeline_.id)sg_destroy_pipeline(hdrPipeline_);shader_.destroyShader();std::cout<<"[TAA] frames="<<frames_<<" resets="<<resets_<<'\n';}
void TemporalAA::resetTargets(){for(auto&h:history_)h.destroyFramebuffer();width_=height_=0;valid_=false;phase_=0;}
bool TemporalAA::available(){if(loaded_)return true;if(failed_||!Engine::isViewLoaded())return false;ShaderData sd;std::string error;auto backend=ShaderPool::getSuggestedCliBackend()=="vulkan"?"spirv10":"glsl410";
    if(!ShaderDataSerializer::readFromFile(std::string("shader://taa_")+backend+".sdat",0x4e435441ull,sd,&error)||!shader_.createShader(sd)){failed_=true;std::cerr<<"[TAA] disabled: "<<error<<'\n';return false;}
    sg_pipeline_desc desc{};desc.shader=shader_.backend.get();desc.primitive_type=SG_PRIMITIVETYPE_TRIANGLES;desc.sample_count=1;desc.depth.pixel_format=SG_PIXELFORMAT_DEPTH;desc.depth.compare=SG_COMPAREFUNC_ALWAYS;desc.color_count=2;for(int i=0;i<2;++i){desc.colors[i].pixel_format=SG_PIXELFORMAT_RGBA8;desc.colors[i].write_mask=SG_COLORMASK_RGBA;}pipeline_=sg_make_pipeline(desc);loaded_=sg_query_pipeline_state(pipeline_)==SG_RESOURCESTATE_VALID;failed_=!loaded_;if(sg_query_pixelformat(SG_PIXELFORMAT_RGBA16F).render){for(int i=0;i<2;++i)desc.colors[i].pixel_format=SG_PIXELFORMAT_RGBA16F;hdrPipeline_=sg_make_pipeline(desc);}if(loaded_)std::cout<<"[TAA] enabled (world only)\n";return loaded_;
}
void TemporalAA::jitter(CameraComponent&c,unsigned w,unsigned h){if(!w||!h||c.type!=CameraType::CAMERA_PERSPECTIVE)return;
    if(jittered_)c.projectionMatrix=base_;base_=c.projectionMatrix;
    float x=halton(phase_%8+1,2)-.5f,y=halton(phase_%8+1,3)-.5f;c.projectionMatrix[2][0]-=2*x/w;c.projectionMatrix[2][1]-=2*y/h;c.viewProjectionMatrix=c.projectionMatrix*c.viewMatrix;jittered_=true;
}
TextureRender* TemporalAA::resolve(CameraComponent&c,TextureRender&color,TextureRender&depth,unsigned w,unsigned h){
    auto current=c.viewProjectionMatrix;auto restore=[&]{if(jittered_){c.projectionMatrix=base_;c.viewProjectionMatrix=base_*c.viewMatrix;jittered_=false;}};
    if(!available()||!w||!h){restore();return &color;}
    const bool hdr=sg_query_image_desc(color.backend.get()).pixel_format==SG_PIXELFORMAT_RGBA16F;
    if(hdr&&sg_query_pipeline_state(hdrPipeline_)!=SG_RESOURCESTATE_VALID){restore();return &color;}
    if(w!=width_||h!=height_||hdr!=historyHdr_){resetTargets();hdr::bridge::Allocation allocation(hdr);ColorFormat formats[2]{ColorFormat::RGBA,ColorFormat::RGBA};for(auto&f:history_)if(!f.createFramebufferMRT(w,h,TextureFilter::LINEAR,TextureFilter::LINEAR,TextureWrap::CLAMP_TO_EDGE,TextureWrap::CLAMP_TO_EDGE,2,formats)){failed_=true;resetTargets();restore();c.needUpdate=true;return &color;}width_=w;height_=h;historyHdr_=hdr;++resets_;std::cout<<"[TAA] history_size="<<w<<"x"<<h<<" hdr="<<hdr<<'\n';}
    auto invView=c.viewMatrix.inverse();Vector3 position{invView[3][0],invView[3][1],invView[3][2]},direction{-invView[2][0],-invView[2][1],-invView[2][2]};auto now=std::chrono::steady_clock::now();
    if(valid_&&((position-previousPosition_).length()>2||direction.dotProduct(previousDirection_)<.6f||std::abs(base_[0][0]-projection_[0][0])>.001f||std::abs(base_[1][1]-projection_[1][1])>.001f||std::chrono::duration<double>(now-time_).count()>.25)){valid_=false;++resets_;}
    std::array<float,40> params{};auto inverse=current.inverse();std::memcpy(params.data(),static_cast<const float*>(inverse),64);std::memcpy(params.data()+16,static_cast<const float*>(previous_),64);params[32]=float(w);params[33]=float(h);params[34]=valid_?1:0;params[35]=hdr?1.f:0.f;params[36]=c.nearClip;params[37]=c.farClip;
    if(jittered_){params[38]=(base_[2][0]-c.projectionMatrix[2][0])*.5f;params[39]=(c.projectionMatrix[2][1]-base_[2][1])*.5f;}
    auto&target=history_[index_];auto&old=history_[1-index_];pass_.setClearColor(Vector4(0,0,0,0));pass_.setClearDepth();pass_.startRenderPass(&target);sg_apply_pipeline(hdr?hdrPipeline_:pipeline_);sg_bindings bindings{};TextureRender* textures[4]{&color,&depth,valid_?&old.getColorTexture():&color,valid_?&old.getColorAttachmentTexture(1):&depth};for(int i=0;i<4;++i){bindings.views[i]=textures[i]->backend.getView();bindings.samplers[i]=textures[i]->backend.getSampler();}sg_apply_bindings(bindings);sg_apply_uniforms(0,{params.data(),sizeof(params)});sg_draw(0,3,1);pass_.endRenderPass();
    previous_=jittered_?base_*c.viewMatrix:current;projection_=base_;previousPosition_=position;previousDirection_=direction;time_=now;valid_=true;++frames_;++phase_;index_=1-index_;restore();return &target.getColorTexture();
}
void TemporalAA::validate()const{
    if(frames_<8||!valid_)throw std::runtime_error("TAA did not accumulate native frames");
#ifdef SOKOL_GLCORE
    auto&texture=const_cast<FramebufferRender&>(history_[1-index_]).getColorAttachmentTexture(1);std::vector<unsigned char> pixels(std::size_t(width_)*height_*4);GLint previous=0;glGetIntegerv(GL_TEXTURE_BINDING_2D,&previous);glBindTexture(GL_TEXTURE_2D,texture.backend.getGLHandler());glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());glBindTexture(GL_TEXTURE_2D,GLuint(previous));std::size_t accepted=0;double weight=0;for(std::size_t i=3;i<pixels.size();i+=4){accepted+=pixels[i]>12;weight+=pixels[i]/255.;}std::cout<<"[TAA_CHECK] history_pixels="<<accepted<<" mean_weight="<<weight/(width_*height_)<<'\n';if(accepted<std::size_t(width_)*height_/100)throw std::runtime_error("TAA reprojected history is always rejected");if(std::getenv("NC_TAA_MOTION")&&accepted<std::size_t(width_)*height_/3)throw std::runtime_error("TAA motion reprojection rejected most room pixels");
#endif
}

}
