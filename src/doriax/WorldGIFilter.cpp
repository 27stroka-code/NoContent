#include "platform/GLPlatform.h"
#include "WorldGIFilter.h"
#include "shader/ShaderDataSerializer.h"
#include "pool/ShaderPool.h"
#include "stb_image_write.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <fstream>
#include <vector>
namespace nc {
using namespace doriax;
WorldGIFilter::~WorldGIFilter(){if(pipeline_.id)sg_destroy_pipeline(pipeline_);shader_.destroyShader();destroyTargets();}
void WorldGIFilter::destroyTargets(){for(auto&t:targets_)t.destroyFramebuffer();width_=height_=0;output_=nullptr;}
bool WorldGIFilter::load(){
    if(loaded_)return true;if(failed_)return false;ShaderData sd;std::string error;
    auto backend=ShaderPool::getSuggestedCliBackend()=="vulkan"?"spirv10":"glsl410";
    if(!ShaderDataSerializer::readFromFile(std::string("shader://gi_filter_")+backend+".sdat",0x4e434702ull,sd,&error)||!shader_.createShader(sd)){std::cerr<<"[GI_FILTER] fallback: "<<error<<'\n';failed_=true;return false;}
    sg_pipeline_desc desc{};desc.shader=shader_.backend.get();desc.primitive_type=SG_PRIMITIVETYPE_TRIANGLES;desc.sample_count=1;desc.color_count=1;desc.depth.pixel_format=SG_PIXELFORMAT_DEPTH;desc.depth.compare=SG_COMPAREFUNC_ALWAYS;desc.colors[0].pixel_format=SG_PIXELFORMAT_RGBA8;desc.colors[0].write_mask=SG_COLORMASK_RGBA;
    pipeline_=sg_make_pipeline(desc);loaded_=sg_query_pipeline_state(pipeline_)==SG_RESOURCESTATE_VALID;failed_=!loaded_;return loaded_;
}
bool WorldGIFilter::prepare(TextureRender& atlas,const float* field,unsigned strength){
    passes_=0;output_=nullptr;strength=std::min(strength,3u);if(!strength||field[3]<.5f||!load())return false;
    unsigned h=unsigned(field[7]);if(!h)return false;
    if(width_!=9||height_!=h){destroyTargets();for(auto&t:targets_)if(!t.createFramebuffer(TextureType::TEXTURE_2D,9,h,TextureFilter::NEAREST,TextureFilter::NEAREST,TextureWrap::CLAMP_TO_EDGE,TextureWrap::CLAMP_TO_EDGE,false)){failed_=true;destroyTargets();return false;}width_=9;height_=h;}
    atlas_=&atlas;params_.fill(0);std::copy_n(field,12,params_.begin());params_[66]=float(strength);
    for(unsigned i=0;i<strength;++i){unsigned target=i%2;TextureRender* input=i?&targets_[1-target].getColorTexture():&atlas;params_[67]=i?1.f:0.f;
        pass_.setClearColor(Vector4(0,0,0,0));pass_.setClearDepth();pass_.startRenderPass(&targets_[target]);sg_apply_pipeline(pipeline_);
        sg_bindings bindings{};TextureRender* textures[4]{&atlas,&atlas,&atlas,input};for(int slot=0;slot<4;++slot){bindings.views[slot]=textures[slot]->backend.getView();bindings.samplers[slot]=textures[slot]->backend.getSampler();}sg_apply_bindings(bindings);sg_apply_uniforms(0,{params_.data(),sizeof(params_)});sg_draw(0,3,1);++passes_;pass_.endRenderPass();output_=&targets_[target].getColorTexture();
    }return true;
}
void WorldGIFilter::bind(ObjectRender& render,ShaderData& sd,float* params){
    if(!output_)return;params[62]=1;
    int t=-1,s=-1;for(auto&stage:sd.stages){for(auto&x:stage.textures)if(x.name=="u_giFiltered")t=int(x.slot);for(auto&x:stage.samplers)if(x.name=="u_giFiltered_smp")s=int(x.slot);}if(t>=0&&s>=0)render.addTexture({t,s},ShaderStageType::FRAGMENT,output_);
}
void WorldGIFilter::capture()const{
#ifdef SOKOL_GLCORE
    if(!output_)return;GLint previous=0;glGetIntegerv(GL_TEXTURE_BINDING_2D,&previous);auto&backend=output_->backend;auto info=sg_query_image_desc(backend.get());std::vector<unsigned char> pixels(std::size_t(info.width)*info.height*4);glBindTexture(GL_TEXTURE_2D,backend.getGLHandler());glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());std::ofstream raw("gi-filter-world.bin",std::ios::binary);raw.write(reinterpret_cast<const char*>(pixels.data()),std::streamsize(pixels.size()));double energy=0;for(std::size_t i=0;i<pixels.size();i+=4){for(int c=0;c<3;++c){float value=(pixels[i+c]/255.f*2-1)*std::exp2(float(pixels[i+3])-64);energy+=std::abs(value);pixels[i+c]=static_cast<unsigned char>(std::pow(std::abs(value)/(1+std::abs(value)),1.f/2.2f)*255);}pixels[i+3]=255;}if(energy<=0)throw std::runtime_error("World GI GPU filter returned no coefficients");stbi_write_png("gi-filter-world.png",info.width,info.height,4,pixels.data(),info.width*4);glBindTexture(GL_TEXTURE_2D,GLuint(previous));std::cout<<"[GI_FILTER_CAPTURE] world_coefficients energy="<<energy<<'\n';
#endif
}
}
