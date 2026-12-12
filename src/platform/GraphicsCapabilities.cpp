#include "GraphicsCapabilities.h"
#include "diagnostics/Diagnostics.h"
#include "GLPlatform.h"
#include "sokol_gfx.h"
#include "json.hpp"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>
#ifdef SOKOL_VULKAN
#include <vulkan/vulkan.h>
extern "C" void* ncGIGetVkPhysicalDevice();
#endif
namespace nc {
namespace { GraphicsCapabilities caps;GraphicsPolicy policy; }
#ifdef SOKOL_GLCORE
static bool framebufferWorks(){
    using Gen=void(APIENTRY*)(GLsizei,GLuint*);using Bind=void(APIENTRY*)(GLenum,GLuint);
    using Attach=void(APIENTRY*)(GLenum,GLenum,GLenum,GLuint,GLint);using Status=GLenum(APIENTRY*)(GLenum);using Del=void(APIENTRY*)(GLsizei,const GLuint*);
    auto gen=reinterpret_cast<Gen>(glProc("glGenFramebuffers"));auto bind=reinterpret_cast<Bind>(glProc("glBindFramebuffer"));auto attach=reinterpret_cast<Attach>(glProc("glFramebufferTexture2D"));auto status=reinterpret_cast<Status>(glProc("glCheckFramebufferStatus"));auto del=reinterpret_cast<Del>(glProc("glDeleteFramebuffers"));
    if(!gen||!bind||!attach||!status||!del)return false;
    GLint draw=0,read=0,texture=0;glGetIntegerv(0x8CA6,&draw);glGetIntegerv(0x8CAA,&read);glGetIntegerv(GL_TEXTURE_BINDING_2D,&texture);
    GLuint fbo=0,textures[2]{};gen(1,&fbo);glGenTextures(2,textures);bind(0x8D40,fbo);
    glBindTexture(GL_TEXTURE_2D,textures[0]);glTexImage2D(GL_TEXTURE_2D,0,0x8058,16,16,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);attach(0x8D40,0x8CE0,GL_TEXTURE_2D,textures[0],0);
    glBindTexture(GL_TEXTURE_2D,textures[1]);glTexImage2D(GL_TEXTURE_2D,0,0x81A6,16,16,0,GL_DEPTH_COMPONENT,GL_UNSIGNED_INT,nullptr);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);attach(0x8D40,0x8D00,GL_TEXTURE_2D,textures[1],0);
    const bool ok=status(0x8D40)==0x8CD5;
    bind(0x8CA9,GLuint(draw));bind(0x8CA8,GLuint(read));glBindTexture(GL_TEXTURE_2D,GLuint(texture));del(1,&fbo);glDeleteTextures(2,textures);return ok;
}
#endif
const GraphicsPolicy& graphicsPolicy(){return policy;}
const GraphicsCapabilities& graphicsCapabilities(){return caps;}
void configureGraphics(GameSettings& settings,bool forceLegacy,std::optional<ReflectionQuality> reflectionOverride){
    caps={};policy={};
#ifdef SOKOL_GLCORE
    caps.gl=true;auto str=[](unsigned name){auto p=glGetString(name);return p?std::string(reinterpret_cast<const char*>(p)):std::string{};};
    caps.vendor=str(GL_VENDOR);caps.renderer=str(GL_RENDERER);caps.version=str(GL_VERSION);
    diagnostics::environment("gpu",caps.renderer);
    diagnostics::environment("driver",caps.version);
    glGetIntegerv(0x821B,&caps.major);glGetIntegerv(0x821C,&caps.minor);
    if(caps.major<4||(caps.major==4&&caps.minor<1))throw std::runtime_error("NoContent needs an OpenGL 4.1 core context. Update the graphics driver or use a compatible GL stack; Vulkan/compute are not required.");
    glGetIntegerv(GL_MAX_TEXTURE_SIZE,&caps.maxTexture);glGetIntegerv(0x8872,&caps.maxUnits);glGetIntegerv(0x8824,&caps.maxDrawBuffers);glGetIntegerv(0x8A30,&caps.maxUniformBlock);
    using GetStringI=const GLubyte*(APIENTRY*)(GLenum,GLuint);auto getStringI=reinterpret_cast<GetStringI>(glProc("glGetStringi"));int count=0;glGetIntegerv(0x821D,&count);
    if(getStringI)for(int i=0;i<count;++i)caps.extensions.emplace_back(reinterpret_cast<const char*>(getStringI(0x1F03,unsigned(i))));
    auto ext=[](const char* name){return std::find(caps.extensions.begin(),caps.extensions.end(),name)!=caps.extensions.end();};
    caps.compute=(caps.major>4||(caps.major==4&&caps.minor>=3)||ext("GL_ARB_compute_shader"))&&glProc("glDispatchCompute");
    caps.timer=glProc("glGetQueryObjectui64v")!=nullptr;
    const auto rgba=sg_query_pixelformat(SG_PIXELFORMAT_RGBA8),depth=sg_query_pixelformat(SG_PIXELFORMAT_DEPTH),fp=sg_query_pixelformat(SG_PIXELFORMAT_RGBA32F);
    const bool framebuffer=framebufferWorks();caps.rgba8=rgba.render&&rgba.sample&&framebuffer;caps.depth=depth.depth&&depth.render&&framebuffer;caps.floatSample=fp.sample;caps.floatFilter=fp.filter;
    if(!caps.rgba8||!caps.depth||caps.maxTexture<1024||caps.maxUnits<8||caps.maxUniformBlock<16384)throw std::runtime_error("OpenGL driver lacks required RGBA8/depth framebuffer or minimum texture/uniform limits. See graphics-capabilities.json.");
    // Compute is not a GI prerequisite. Use measured limits and optional memory
    // information to pick defaults, never a GPU-name blacklist.
    int videoKB=0;if(ext("GL_NVX_gpu_memory_info"))glGetIntegerv(0x9047,&videoKB);
    if(videoKB>0)diagnostics::environment("video_memory_bytes",std::to_string(std::uint64_t(videoKB)*1024));
    const auto cpus=std::thread::hardware_concurrency();
    const bool restricted=!caps.floatSample||!caps.floatFilter||caps.maxTexture<8192||caps.maxUnits<16||caps.maxDrawBuffers<3||(videoKB>0&&videoKB<=1024*1024)||(cpus>0&&cpus<=2);
    policy.legacy=forceLegacy||settings.graphicsPreset=="legacy"||(settings.graphicsPreset=="auto"&&restricted);
    if(restricted&&settings.graphicsPreset=="auto")caps.reason="Auto selected safe lighting for driver limits, reported VRAM or CPU worker budget";
    if(caps.maxDrawBuffers<3)settings.giSmoothing=0;
    policy.shadowSize=std::min(4096u,unsigned(std::max(1024,caps.maxTexture))/2);
#else
    policy.legacy=forceLegacy||settings.graphicsPreset=="legacy";
    caps.renderer="Vulkan";caps.reason="OpenGL capabilities are queried only by the OpenGL executable";
#ifdef SOKOL_VULKAN
    if(const auto device=reinterpret_cast<VkPhysicalDevice>(ncGIGetVkPhysicalDevice())){
        VkPhysicalDeviceProperties p{};
        VkPhysicalDeviceMemoryProperties memory{};
        vkGetPhysicalDeviceProperties(device,&p);
        vkGetPhysicalDeviceMemoryProperties(device,&memory);
        diagnostics::environment("gpu",p.deviceName);
        diagnostics::environment("driver",std::to_string(p.driverVersion)+" (Vulkan vendor encoding)");
        diagnostics::environment("graphics_api_version",std::to_string(VK_VERSION_MAJOR(p.apiVersion))+"."+
            std::to_string(VK_VERSION_MINOR(p.apiVersion))+"."+std::to_string(VK_VERSION_PATCH(p.apiVersion)));
        std::uint64_t bytes=0;
        for(unsigned i=0;i<memory.memoryHeapCount;++i)
            if(memory.memoryHeaps[i].flags&VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)bytes+=memory.memoryHeaps[i].size;
        if(bytes)diagnostics::environment("video_memory_bytes",std::to_string(bytes));
    }
#endif
#endif
    const int selected=graphicsPresetIndex(settings.graphicsPreset);
    const auto hardwareShadowSize=policy.shadowSize;
    if(selected>=0)policy.shadowSize=std::min(policy.shadowSize,graphicsPresets[selected].shadows);
    if(settings.performance.shadowResolution)policy.shadowSize=std::min(hardwareShadowSize,unsigned(settings.performance.shadowResolution));
    if(policy.legacy){policy.shadowSize=512;policy.dynamicLights=2;policy.farClip=64;settings.worldGI=0;settings.giSmoothing=0;}
#ifndef _WIN32
    if(policy.legacy&&settings.graphicsPreset=="auto"){
        const double scale=std::min({1.,1280./settings.width,720./settings.height});
        settings.width=std::max(640,int(settings.width*scale));settings.height=std::max(360,int(settings.height*scale));
    }
#endif
    if(!caps.floatSample&&caps.gl){settings.worldGI=0;settings.giSmoothing=0;}
    const auto& preset=settings.graphicsPreset;
    if(!reflectionOverride&&settings.performance.reflections>=0)reflectionOverride=static_cast<ReflectionQuality>(settings.performance.reflections);
    policy.reflections=reflectionOverride.value_or(preset=="low"?ReflectionQuality::low:preset=="high"?ReflectionQuality::high:
        preset=="ultra"?ReflectionQuality::ultra:ReflectionQuality::medium);
    if(policy.legacy||(caps.gl&&caps.maxDrawBuffers<3))policy.reflections=ReflectionQuality::off;
    std::cout<<"[GRAPHICS] "<<caps.vendor<<" / "<<caps.renderer<<" / "<<caps.version<<" lighting="<<(policy.legacy?"legacy-direct":"modern")<<" GI="<<settings.worldGI<<" compute="<<caps.compute<<" shadows="<<policy.shadowSize<<" reflections="<<int(policy.reflections)<<'\n';
    nlohmann::json j={{"vendor",caps.vendor},{"renderer",caps.renderer},{"version",caps.version},{"max_texture",caps.maxTexture},{"texture_units",caps.maxUnits},{"draw_buffers",caps.maxDrawBuffers},{"uniform_block_bytes",caps.maxUniformBlock},{"rgba8_framebuffer",caps.rgba8},{"depth_framebuffer",caps.depth},{"rgba32f_sample",caps.floatSample},{"rgba32f_filter",caps.floatFilter},{"compute",caps.compute},{"extensions",caps.extensions},{"legacy",policy.legacy},{"reason",caps.reason},{"world_gi",settings.worldGI},{"shadow_size",policy.shadowSize},{"vram_usage_bytes",nullptr}};
    std::ofstream(SessionStore::logPath("graphics-capabilities.json"))<<j.dump(2);
}
}
