#include "platform/GLPlatform.h"
#include "HdrPipeline.h"
#include "HdrBridge.h"
#include "Engine.h"
#include "render/ObjectRender.h"
#include "shader/ShaderDataSerializer.h"
#include "pool/ShaderPool.h"
#include <map>
#include <iostream>
namespace nc {
using namespace doriax;
namespace {
std::map<Scene*,HdrPipeline*> views;
}
HdrPipeline::HdrPipeline(Scene&s):scene_(s){views[&s]=this;
    hdr::bridge::displayGrade=[](Scene*s){auto i=views.find(s);return i!=views.end()&&i->second->loadGrade();};
    hdr::bridge::bind=[](Scene*,ObjectRender&render,ShaderData&sd){int slot=-1;for(auto&stage:sd.stages)if(stage.type==ShaderStageType::FRAGMENT)for(auto&ub:stage.uniformblocks)if(ub.name=="u_nc_colorPipeline")slot=int(ub.slot);if(slot<0)return;
        float value[4]{0,0,0,0};render.applyUniformBlock(slot,sizeof(value),value);};
    hdr::bridge::resolve=[](Scene*s,TextureRender&color,unsigned w,unsigned h){auto i=views.find(s);return i==views.end()?&color:i->second->resolve(color,w,h);};
}
HdrPipeline::~HdrPipeline(){
    views.erase(&scene_);
    display_.destroyFramebuffer();
    if(grade_.id)sg_destroy_pipeline(grade_);
    if(glassGrade_.id)sg_destroy_pipeline(glassGrade_);
    glassShader_.destroyShader();
    gradeShader_.destroyShader();
}
bool HdrPipeline::loadGrade(bool glass){
    auto& attempted=glass?glassAttempted_:gradeAttempted_;
    auto& pipeline=glass?glassGrade_:grade_;
    auto& shader=glass?glassShader_:gradeShader_;
    if(attempted)return pipeline.id!=0;
    if(!Engine::isViewLoaded())return false;
    attempted=true;
    ShaderData data;std::string error;
    const auto backend=ShaderPool::getSuggestedCliBackend()=="vulkan"?"spirv10":"glsl410";
    if(!ShaderDataSerializer::readFromFile(std::string(glass?"shader://workspace_glass_":"shader://pine_grade_")+backend+".sdat",glass?0x4e434757ull:0x4e435047ull,data,&error)||
       !shader.createShader(data)){
        std::cerr<<"[PINE_GRADE] shader unavailable: "<<error<<'\n';
        return false;
    }
    sg_pipeline_desc desc{};
    desc.shader=shader.backend.get();
    desc.primitive_type=SG_PRIMITIVETYPE_TRIANGLES;
    desc.sample_count=1;desc.color_count=1;
    desc.depth.pixel_format=SG_PIXELFORMAT_DEPTH;
    desc.depth.compare=SG_COMPAREFUNC_ALWAYS;
    desc.colors[0].pixel_format=SG_PIXELFORMAT_RGBA8;
    desc.colors[0].write_mask=SG_COLORMASK_RGBA;
    pipeline=sg_make_pipeline(desc);
    if(sg_query_pipeline_state(pipeline)==SG_RESOURCESTATE_VALID)return true;
    if(pipeline.id)sg_destroy_pipeline(pipeline);
    pipeline={};
    std::cerr<<"[PINE_GRADE] pipeline unavailable\n";
    return false;
}
TextureRender* HdrPipeline::resolve(TextureRender&color,unsigned w,unsigned h){
    if(!loadGrade())return &color;
    // Resolve supersampled colour at display size before grading and glass.
    const auto viewport = Engine::getViewRect();
    if (viewport.getWidth() >= 1 && viewport.getHeight() >= 1 &&
        viewport.getWidth() < w && viewport.getHeight() < h) {
        w = unsigned(viewport.getWidth());
        h = unsigned(viewport.getHeight());
    }
    if(w!=width_||h!=height_){
        display_.destroyFramebuffer();width_=height_=0;
        hdr::bridge::Allocation allocation(false);
        if(!display_.createFramebuffer(TextureType::TEXTURE_2D,w,h,TextureFilter::LINEAR,TextureFilter::LINEAR,TextureWrap::CLAMP_TO_EDGE,TextureWrap::CLAMP_TO_EDGE,false)){
            return &color;
        }
        width_=w;height_=h;
        std::cout<<"[PINE_GRADE] active "<<w<<'x'<<h<<'\n';
    }
    pass_.setClearColor(Vector4(0,0,0,1));pass_.setClearDepth();pass_.startRenderPass(&display_);
    const bool glass=workspace.data[3]>0 && loadGrade(true);
    sg_apply_pipeline(glass?glassGrade_:grade_);
    sg_bindings bindings{};
    bindings.views[0]=color.backend.getView();bindings.samplers[0]=color.backend.getSampler();
    sg_apply_bindings(bindings);
    if(glass)sg_apply_uniforms(0,{workspace.data.data(),sizeof(workspace.data)});
    sg_draw(0,3,1);pass_.endRenderPass();
    return &display_.getColorTexture();
}
}
