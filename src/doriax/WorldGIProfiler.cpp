#include "WorldGIProfiler.h"
#include "platform/GLPlatform.h"
#ifdef _WIN32
#include <dxgi1_4.h>
#endif
#include <chrono>
#include <array>
#ifdef SOKOL_VULKAN
#include <vulkan/vulkan.h>
extern "C" void* ncGIGetVkCommandBuffer();
extern "C" void* ncGIGetVkDevice();
extern "C" void* ncGIGetVkPhysicalDevice();
#else
#include <GL/gl.h>
#endif
namespace nc {
struct WorldGIProfiler::State {
    static constexpr unsigned count=8;unsigned frame=0,active=0;std::array<bool,count> pending{};bool running=false;
    double gpu=-1,delta=0;std::chrono::steady_clock::time_point previous{};
#ifdef _WIN32
    IDXGIAdapter3* adapter=nullptr;
#endif
#ifdef SOKOL_VULKAN
    VkDevice device=VK_NULL_HANDLE;VkQueryPool pool=VK_NULL_HANDLE;float period=0;
#else
    using Gen=void(APIENTRY*)(int,unsigned*);using Begin=void(APIENTRY*)(unsigned,unsigned);using End=void(APIENTRY*)(unsigned);using Get=void(APIENTRY*)(unsigned,unsigned,unsigned*);using Get64=void(APIENTRY*)(unsigned,unsigned,std::uint64_t*);
    Gen gen=nullptr,del=nullptr;Begin begin=nullptr;End end=nullptr;Get get=nullptr;Get64 get64=nullptr;std::array<unsigned,count> queries{};
#endif
    State(){
#ifdef _WIN32
IDXGIFactory1* factory=nullptr;if(SUCCEEDED(CreateDXGIFactory1(__uuidof(IDXGIFactory1),reinterpret_cast<void**>(&factory)))){for(UINT i=0;;++i){IDXGIAdapter1*a=nullptr;if(factory->EnumAdapters1(i,&a)!=S_OK)break;DXGI_ADAPTER_DESC1 desc{};a->GetDesc1(&desc);if(!(desc.Flags&DXGI_ADAPTER_FLAG_SOFTWARE)){a->QueryInterface(__uuidof(IDXGIAdapter3),reinterpret_cast<void**>(&adapter));}a->Release();if(adapter)break;}factory->Release();}
#endif
}
    ~State(){
#ifdef _WIN32
if(adapter)adapter->Release();
#endif
#ifdef SOKOL_VULKAN
        if(pool&&device){vkDeviceWaitIdle(device);vkDestroyQueryPool(device,pool,nullptr);}
#else
        if(del&&queries[0])del(count,queries.data());
#endif
    }
};
WorldGIProfiler::WorldGIProfiler():state_(std::make_unique<State>()){}
WorldGIProfiler::~WorldGIProfiler()=default;
void WorldGIProfiler::begin(){auto&s=*state_;auto now=std::chrono::steady_clock::now();if(s.previous.time_since_epoch().count())s.delta=std::chrono::duration<double,std::milli>(now-s.previous).count();s.previous=now;
    s.active=s.frame++%State::count;s.running=false;
#ifdef SOKOL_VULKAN
    auto cmd=reinterpret_cast<VkCommandBuffer>(ncGIGetVkCommandBuffer());if(!cmd)return;
    if(!s.device){s.device=reinterpret_cast<VkDevice>(ncGIGetVkDevice());auto physical=reinterpret_cast<VkPhysicalDevice>(ncGIGetVkPhysicalDevice());if(!s.device||!physical)return;VkPhysicalDeviceProperties p{};vkGetPhysicalDeviceProperties(physical,&p);s.period=p.limits.timestampPeriod;if(!p.limits.timestampComputeAndGraphics)return;VkQueryPoolCreateInfo info{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};info.queryType=VK_QUERY_TYPE_TIMESTAMP;info.queryCount=State::count*2;if(vkCreateQueryPool(s.device,&info,nullptr,&s.pool)!=VK_SUCCESS)s.pool=VK_NULL_HANDLE;}
    if(!s.pool)return;
    if(s.pending[s.active]){std::uint64_t results[4]{};auto status=vkGetQueryPoolResults(s.device,s.pool,s.active*2,2,sizeof results,results,sizeof(std::uint64_t)*2,VK_QUERY_RESULT_64_BIT|VK_QUERY_RESULT_WITH_AVAILABILITY_BIT);if(status!=VK_SUCCESS||!results[1]||!results[3])return;s.gpu=double(results[2]-results[0])*s.period/1e6;}
    vkCmdResetQueryPool(cmd,s.pool,s.active*2,2);vkCmdWriteTimestamp(cmd,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,s.pool,s.active*2);s.running=true;
#else
    if(!s.gen){s.gen=reinterpret_cast<State::Gen>(nc::glProc("glGenQueries"));s.del=reinterpret_cast<State::Gen>(nc::glProc("glDeleteQueries"));s.begin=reinterpret_cast<State::Begin>(nc::glProc("glBeginQuery"));s.end=reinterpret_cast<State::End>(nc::glProc("glEndQuery"));s.get=reinterpret_cast<State::Get>(nc::glProc("glGetQueryObjectuiv"));s.get64=reinterpret_cast<State::Get64>(nc::glProc("glGetQueryObjectui64v"));if(!s.gen||!s.begin||!s.end||!s.get||!s.get64)return;s.gen(State::count,s.queries.data());}
    if(s.pending[s.active]){unsigned available=0;s.get(s.queries[s.active],0x8867,&available);if(!available)return;std::uint64_t ns=0;s.get64(s.queries[s.active],0x8866,&ns);s.gpu=double(ns)/1e6;}
    s.begin(0x88BF,s.queries[s.active]);s.running=true;
#endif
}
void WorldGIProfiler::end(){auto&s=*state_;if(!s.running)return;
#ifdef SOKOL_VULKAN
    auto cmd=reinterpret_cast<VkCommandBuffer>(ncGIGetVkCommandBuffer());vkCmdWriteTimestamp(cmd,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,s.pool,s.active*2+1);
#else
    s.end(0x88BF);
#endif
    s.pending[s.active]=true;s.running=false;
}
double WorldGIProfiler::gpuMs()const{return state_->gpu;}
double WorldGIProfiler::frameMs()const{return state_->delta;}
std::uint64_t WorldGIProfiler::videoBytes()const{
#ifdef _WIN32
DXGI_QUERY_VIDEO_MEMORY_INFO info{};return state_->adapter&&SUCCEEDED(state_->adapter->QueryVideoMemoryInfo(0,DXGI_MEMORY_SEGMENT_GROUP_LOCAL,&info))?info.CurrentUsage:0;
#else
return 0; // Unavailable, not a measurement of zero VRAM use.
#endif
}
const char* WorldGIProfiler::backend()const{
#ifdef SOKOL_VULKAN
return "vulkan";
#else
return "opengl";
#endif
}
}
