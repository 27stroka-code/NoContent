#include "HardwareGI.h"
#include <algorithm>
#include <cstring>
#include <stdexcept>
#if defined(NC_VULKAN_RT)
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include "HardwareGIShader.h"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <dlfcn.h>
#endif
namespace nc::gi {
static void requireVk(VkResult r,const char* task){if(r!=VK_SUCCESS)throw std::runtime_error(std::string("GPU RT ")+task+": "+std::to_string(r));}
struct HardwareGI::Impl {
    void* loader=nullptr;VkInstance instance{};VkPhysicalDevice physical{};VkDevice logical{};VkQueue queue{};std::string name;
    VkQueryPool timings{};float timestampPeriod=0;unsigned timestampBits=0;double probeMs=0;
    VkCommandPool pool{};VkCommandBuffer command{};VkFence fence{};
    VkDescriptorSetLayout layout{};VkDescriptorPool descriptors{};VkDescriptorSet set{};VkPipelineLayout pipelineLayout{};VkPipeline pipeline{};
    VkAccelerationStructureKHR bottom{},top{};VkDeviceSize scratchAlignment=256;
    struct Buffer {VkBuffer buffer{};VkDeviceMemory memory{};VkDeviceSize size{};void* mapped=nullptr;};
    std::vector<Buffer> buffers;Buffer triangles,materials,lights,pixels,output,requests;
    std::uint32_t lightCount=0;
    RTSceneUploads sceneUploads;
#define FN(n) PFN_##n n=nullptr;
    FN(vkGetInstanceProcAddr) FN(vkCreateInstance) FN(vkDestroyInstance) FN(vkEnumeratePhysicalDevices)
    FN(vkGetPhysicalDeviceProperties) FN(vkGetPhysicalDeviceProperties2) FN(vkGetPhysicalDeviceFeatures2)
    FN(vkEnumerateDeviceExtensionProperties) FN(vkGetPhysicalDeviceQueueFamilyProperties) FN(vkGetPhysicalDeviceMemoryProperties)
    FN(vkCreateQueryPool) FN(vkDestroyQueryPool) FN(vkCmdResetQueryPool) FN(vkCmdWriteTimestamp) FN(vkGetQueryPoolResults)
    FN(vkCreateDevice) FN(vkGetDeviceProcAddr) FN(vkDestroyDevice) FN(vkGetDeviceQueue) FN(vkDeviceWaitIdle)
    FN(vkCreateBuffer) FN(vkDestroyBuffer) FN(vkGetBufferMemoryRequirements) FN(vkAllocateMemory) FN(vkFreeMemory)
    FN(vkBindBufferMemory) FN(vkMapMemory) FN(vkUnmapMemory) FN(vkGetBufferDeviceAddress)
    FN(vkCreateCommandPool) FN(vkDestroyCommandPool) FN(vkAllocateCommandBuffers) FN(vkResetCommandPool)
    FN(vkBeginCommandBuffer) FN(vkEndCommandBuffer) FN(vkQueueSubmit) FN(vkCreateFence) FN(vkDestroyFence) FN(vkResetFences) FN(vkWaitForFences)
    FN(vkCreateDescriptorSetLayout) FN(vkDestroyDescriptorSetLayout) FN(vkCreateDescriptorPool) FN(vkDestroyDescriptorPool)
    FN(vkAllocateDescriptorSets) FN(vkUpdateDescriptorSets) FN(vkCreateShaderModule) FN(vkDestroyShaderModule)
    FN(vkCreatePipelineLayout) FN(vkDestroyPipelineLayout) FN(vkCreateComputePipelines) FN(vkDestroyPipeline)
    FN(vkCmdBindPipeline) FN(vkCmdBindDescriptorSets) FN(vkCmdPushConstants) FN(vkCmdDispatch) FN(vkCmdPipelineBarrier)
    FN(vkCreateAccelerationStructureKHR) FN(vkDestroyAccelerationStructureKHR) FN(vkGetAccelerationStructureBuildSizesKHR)
    FN(vkCmdBuildAccelerationStructuresKHR) FN(vkGetAccelerationStructureDeviceAddressKHR)
#undef FN
    void init(){
#ifdef _WIN32
        loader=(void*)LoadLibraryW(L"vulkan-1.dll");if(loader)vkGetInstanceProcAddr=(PFN_vkGetInstanceProcAddr)GetProcAddress((HMODULE)loader,"vkGetInstanceProcAddr");
#else
        loader=dlopen("libvulkan.so.1",RTLD_NOW|RTLD_LOCAL);if(loader)vkGetInstanceProcAddr=(PFN_vkGetInstanceProcAddr)dlsym(loader,"vkGetInstanceProcAddr");
#endif
        if(!vkGetInstanceProcAddr)throw std::runtime_error("Vulkan loader is unavailable; CPU GI remains supported");
        vkCreateInstance=(PFN_vkCreateInstance)vkGetInstanceProcAddr(nullptr,"vkCreateInstance");
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};app.pApplicationName="NoContent GI RT";app.apiVersion=VK_API_VERSION_1_2;
        VkInstanceCreateInfo ic{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};ic.pApplicationInfo=&app;requireVk(vkCreateInstance(&ic,nullptr,&instance),"create instance");
#define INSTANCE(n) n=(PFN_##n)vkGetInstanceProcAddr(instance,#n);if(!n)throw std::runtime_error("GPU RT missing " #n);
        INSTANCE(vkDestroyInstance) INSTANCE(vkEnumeratePhysicalDevices) INSTANCE(vkGetPhysicalDeviceProperties)
        INSTANCE(vkGetPhysicalDeviceProperties2) INSTANCE(vkGetPhysicalDeviceFeatures2) INSTANCE(vkEnumerateDeviceExtensionProperties)
        INSTANCE(vkGetPhysicalDeviceQueueFamilyProperties) INSTANCE(vkGetPhysicalDeviceMemoryProperties) INSTANCE(vkCreateDevice) INSTANCE(vkGetDeviceProcAddr)
#undef INSTANCE
        std::uint32_t count=0;requireVk(vkEnumeratePhysicalDevices(instance,&count,nullptr),"enumerate devices");std::vector<VkPhysicalDevice> devices(count);requireVk(vkEnumeratePhysicalDevices(instance,&count,devices.data()),"read devices");
        const char* extensions[]={VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME,VK_KHR_RAY_QUERY_EXTENSION_NAME,VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME};std::uint32_t family=0;
        for(auto candidate:devices){VkPhysicalDeviceProperties properties{};vkGetPhysicalDeviceProperties(candidate,&properties);if(properties.apiVersion<VK_API_VERSION_1_2||properties.deviceType==VK_PHYSICAL_DEVICE_TYPE_CPU)continue;
            std::uint32_t n=0;vkEnumerateDeviceExtensionProperties(candidate,nullptr,&n,nullptr);std::vector<VkExtensionProperties> available(n);vkEnumerateDeviceExtensionProperties(candidate,nullptr,&n,available.data());bool supported=true;
            for(auto ext:extensions)supported=supported&&std::any_of(available.begin(),available.end(),[&](auto&p){return std::strcmp(p.extensionName,ext)==0;});if(!supported)continue;
            VkPhysicalDeviceRayQueryFeaturesKHR ray{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR};VkPhysicalDeviceAccelerationStructureFeaturesKHR acceleration{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR};VkPhysicalDeviceVulkan12Features v12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};VkPhysicalDeviceFeatures2 features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};features.pNext=&v12;v12.pNext=&acceleration;acceleration.pNext=&ray;vkGetPhysicalDeviceFeatures2(candidate,&features);if(!ray.rayQuery||!acceleration.accelerationStructure||!v12.bufferDeviceAddress)continue;
            vkGetPhysicalDeviceQueueFamilyProperties(candidate,&n,nullptr);std::vector<VkQueueFamilyProperties> families(n);vkGetPhysicalDeviceQueueFamilyProperties(candidate,&n,families.data());
            for(std::uint32_t i=0;i<n;++i)if(families[i].queueFlags&VK_QUEUE_COMPUTE_BIT){physical=candidate;family=i;name=properties.deviceName;break;}if(physical)break;
        }
        if(!physical)throw std::runtime_error("No Vulkan 1.2 hardware device with rayQuery + accelerationStructure + bufferDeviceAddress");
        float priority=.5f;VkDeviceQueueCreateInfo qc{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};qc.queueFamilyIndex=family;qc.queueCount=1;qc.pQueuePriorities=&priority;
        VkPhysicalDeviceRayQueryFeaturesKHR ray{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR};ray.rayQuery=VK_TRUE;VkPhysicalDeviceAccelerationStructureFeaturesKHR acceleration{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR};acceleration.accelerationStructure=VK_TRUE;acceleration.pNext=&ray;VkPhysicalDeviceVulkan12Features v12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};v12.bufferDeviceAddress=VK_TRUE;v12.pNext=&acceleration;
        VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};dc.pNext=&v12;dc.queueCreateInfoCount=1;dc.pQueueCreateInfos=&qc;dc.enabledExtensionCount=3;dc.ppEnabledExtensionNames=extensions;requireVk(vkCreateDevice(physical,&dc,nullptr,&logical),"create ray-query device");
#define DEVICE(n) n=(PFN_##n)vkGetDeviceProcAddr(logical,#n);if(!n)throw std::runtime_error("GPU RT missing " #n);
        DEVICE(vkCreateQueryPool) DEVICE(vkDestroyQueryPool) DEVICE(vkCmdResetQueryPool) DEVICE(vkCmdWriteTimestamp) DEVICE(vkGetQueryPoolResults)
        DEVICE(vkDestroyDevice) DEVICE(vkGetDeviceQueue) DEVICE(vkDeviceWaitIdle)
        DEVICE(vkCreateBuffer) DEVICE(vkDestroyBuffer) DEVICE(vkGetBufferMemoryRequirements) DEVICE(vkAllocateMemory) DEVICE(vkFreeMemory)
        DEVICE(vkBindBufferMemory) DEVICE(vkMapMemory) DEVICE(vkUnmapMemory) DEVICE(vkGetBufferDeviceAddress)
        DEVICE(vkCreateCommandPool) DEVICE(vkDestroyCommandPool) DEVICE(vkAllocateCommandBuffers) DEVICE(vkResetCommandPool)
        DEVICE(vkBeginCommandBuffer) DEVICE(vkEndCommandBuffer) DEVICE(vkQueueSubmit) DEVICE(vkCreateFence) DEVICE(vkDestroyFence) DEVICE(vkResetFences) DEVICE(vkWaitForFences)
        DEVICE(vkCreateDescriptorSetLayout) DEVICE(vkDestroyDescriptorSetLayout) DEVICE(vkCreateDescriptorPool) DEVICE(vkDestroyDescriptorPool)
        DEVICE(vkAllocateDescriptorSets) DEVICE(vkUpdateDescriptorSets) DEVICE(vkCreateShaderModule) DEVICE(vkDestroyShaderModule)
        DEVICE(vkCreatePipelineLayout) DEVICE(vkDestroyPipelineLayout) DEVICE(vkCreateComputePipelines) DEVICE(vkDestroyPipeline)
        DEVICE(vkCmdBindPipeline) DEVICE(vkCmdBindDescriptorSets) DEVICE(vkCmdPushConstants) DEVICE(vkCmdDispatch) DEVICE(vkCmdPipelineBarrier)
        DEVICE(vkCreateAccelerationStructureKHR) DEVICE(vkDestroyAccelerationStructureKHR) DEVICE(vkGetAccelerationStructureBuildSizesKHR)
        DEVICE(vkCmdBuildAccelerationStructuresKHR) DEVICE(vkGetAccelerationStructureDeviceAddressKHR)
#undef DEVICE
        vkGetDeviceQueue(logical,family,0,&queue);
        VkPhysicalDeviceAccelerationStructurePropertiesKHR ap{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR};VkPhysicalDeviceProperties2 properties{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};properties.pNext=&ap;vkGetPhysicalDeviceProperties2(physical,&properties);scratchAlignment=ap.minAccelerationStructureScratchOffsetAlignment;timestampPeriod=properties.properties.limits.timestampPeriod;
        {unsigned n=0;vkGetPhysicalDeviceQueueFamilyProperties(physical,&n,nullptr);std::vector<VkQueueFamilyProperties> q(n);vkGetPhysicalDeviceQueueFamilyProperties(physical,&n,q.data());timestampBits=q[family].timestampValidBits;if(timestampBits&&properties.properties.limits.timestampComputeAndGraphics){VkQueryPoolCreateInfo desc{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};desc.queryType=VK_QUERY_TYPE_TIMESTAMP;desc.queryCount=2;if(vkCreateQueryPool(logical,&desc,nullptr,&timings)!=VK_SUCCESS)timings={};}}
        VkCommandPoolCreateInfo pc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};pc.queueFamilyIndex=family;requireVk(vkCreateCommandPool(logical,&pc,nullptr,&pool),"command pool");VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};ca.commandPool=pool;ca.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;ca.commandBufferCount=1;requireVk(vkAllocateCommandBuffers(logical,&ca,&command),"command buffer");VkFenceCreateInfo fc{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};requireVk(vkCreateFence(logical,&fc,nullptr,&fence),"fence");
        std::array<VkDescriptorSetLayoutBinding,7> bindings{};for(unsigned i=0;i<7;++i){bindings[i].binding=i;bindings[i].descriptorType=i?VK_DESCRIPTOR_TYPE_STORAGE_BUFFER:VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;bindings[i].descriptorCount=1;bindings[i].stageFlags=VK_SHADER_STAGE_COMPUTE_BIT;}VkDescriptorSetLayoutCreateInfo lc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};lc.bindingCount=7;lc.pBindings=bindings.data();requireVk(vkCreateDescriptorSetLayout(logical,&lc,nullptr,&layout),"descriptor layout");
        VkPushConstantRange push{VK_SHADER_STAGE_COMPUTE_BIT,0,48};VkPipelineLayoutCreateInfo plc{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};plc.setLayoutCount=1;plc.pSetLayouts=&layout;plc.pushConstantRangeCount=1;plc.pPushConstantRanges=&push;requireVk(vkCreatePipelineLayout(logical,&plc,nullptr,&pipelineLayout),"pipeline layout");
        VkShaderModule module{};VkShaderModuleCreateInfo sc{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};sc.codeSize=sizeof(hardwareGIShader);sc.pCode=hardwareGIShader;requireVk(vkCreateShaderModule(logical,&sc,nullptr,&module),"ray-query shader");VkComputePipelineCreateInfo cp{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};cp.layout=pipelineLayout;cp.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};cp.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;cp.stage.module=module;cp.stage.pName="main";auto result=vkCreateComputePipelines(logical,{},1,&cp,nullptr,&pipeline);vkDestroyShaderModule(logical,module,nullptr);requireVk(result,"ray-query pipeline");
        VkDescriptorPoolSize sizes[]={{VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR,1},{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,6}};VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};dp.maxSets=1;dp.poolSizeCount=2;dp.pPoolSizes=sizes;requireVk(vkCreateDescriptorPool(logical,&dp,nullptr,&descriptors),"descriptor pool");VkDescriptorSetAllocateInfo da{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};da.descriptorPool=descriptors;da.descriptorSetCount=1;da.pSetLayouts=&layout;requireVk(vkAllocateDescriptorSets(logical,&da,&set),"descriptor set");
    }
    Buffer buffer(VkDeviceSize size,VkBufferUsageFlags usage,bool host,const void* data=nullptr){
        Buffer b;b.size=std::max<VkDeviceSize>(size,16);VkBufferCreateInfo bc{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};bc.size=b.size;bc.usage=usage;bc.sharingMode=VK_SHARING_MODE_EXCLUSIVE;requireVk(vkCreateBuffer(logical,&bc,nullptr,&b.buffer),"buffer");buffers.push_back(b);auto& owned=buffers.back();
        VkMemoryRequirements requirements{};vkGetBufferMemoryRequirements(logical,b.buffer,&requirements);VkPhysicalDeviceMemoryProperties memory{};vkGetPhysicalDeviceMemoryProperties(physical,&memory);VkMemoryPropertyFlags flags=host?(VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT):VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;unsigned type=memory.memoryTypeCount;for(unsigned preference=0;preference<2&&type==memory.memoryTypeCount;++preference){auto desired=flags|(preference==0?VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT:0u);for(unsigned i=0;i<memory.memoryTypeCount;++i)if((requirements.memoryTypeBits&(1u<<i))&&(memory.memoryTypes[i].propertyFlags&desired)==desired){type=i;break;}}if(type==memory.memoryTypeCount)throw std::runtime_error("GPU RT memory type unavailable");
        VkMemoryAllocateFlagsInfo address{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO};address.flags=VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};alloc.allocationSize=requirements.size;alloc.memoryTypeIndex=type;if(usage&VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT)alloc.pNext=&address;auto allocated=vkAllocateMemory(logical,&alloc,nullptr,&owned.memory);
        if(allocated!=VK_SUCCESS&&host){for(unsigned i=0;i<memory.memoryTypeCount;++i)if(i!=type&&(requirements.memoryTypeBits&(1u<<i))&&(memory.memoryTypes[i].propertyFlags&flags)==flags){alloc.memoryTypeIndex=i;owned.memory={};allocated=vkAllocateMemory(logical,&alloc,nullptr,&owned.memory);if(allocated==VK_SUCCESS)break;}}requireVk(allocated,"memory");requireVk(vkBindBufferMemory(logical,owned.buffer,owned.memory,0),"bind buffer");if(host){requireVk(vkMapMemory(logical,owned.memory,0,b.size,0,&owned.mapped),"map buffer");std::memset(owned.mapped,0,std::size_t(b.size));if(data&&size)std::memcpy(owned.mapped,data,std::size_t(size));}return owned;
    }
    VkDeviceAddress address(Buffer b){VkBufferDeviceAddressInfo info{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO};info.buffer=b.buffer;return vkGetBufferDeviceAddress(logical,&info);}
    void begin(){requireVk(vkResetCommandPool(logical,pool,0),"reset command pool");VkCommandBufferBeginInfo b{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};b.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;requireVk(vkBeginCommandBuffer(command,&b),"begin command");}
    void submit(){requireVk(vkEndCommandBuffer(command),"end command");requireVk(vkResetFences(logical,1,&fence),"reset fence");VkSubmitInfo s{VK_STRUCTURE_TYPE_SUBMIT_INFO};s.commandBufferCount=1;s.pCommandBuffers=&command;requireVk(vkQueueSubmit(queue,1,&s,fence),"submit");requireVk(vkWaitForFences(logical,1,&fence,VK_TRUE,5000000000ull),"wait for RT worker");}
    VkAccelerationStructureKHR build(VkAccelerationStructureTypeKHR type,VkAccelerationStructureGeometryKHR geometry,std::uint32_t primitives){
        VkAccelerationStructureBuildGeometryInfoKHR info{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};info.type=type;info.flags=VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;info.mode=VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;info.geometryCount=1;info.pGeometries=&geometry;VkAccelerationStructureBuildSizesInfoKHR sizes{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};vkGetAccelerationStructureBuildSizesKHR(logical,VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR,&info,&primitives,&sizes);
        auto storage=buffer(sizes.accelerationStructureSize,VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR|VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,false);auto scratch=buffer(sizes.buildScratchSize+scratchAlignment,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,false);VkAccelerationStructureCreateInfoKHR create{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR};create.type=type;create.buffer=storage.buffer;create.size=sizes.accelerationStructureSize;VkAccelerationStructureKHR as{};requireVk(vkCreateAccelerationStructureKHR(logical,&create,nullptr,&as),"acceleration structure");
        info.dstAccelerationStructure=as;info.scratchData.deviceAddress=(address(scratch)+scratchAlignment-1)&~(scratchAlignment-1);VkAccelerationStructureBuildRangeInfoKHR range{};range.primitiveCount=primitives;const auto* ranges=&range;begin();vkCmdBuildAccelerationStructuresKHR(command,1,&info,&ranges);VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};barrier.srcAccessMask=VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;barrier.dstAccessMask=VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR|VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;vkCmdPipelineBarrier(command,VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR|VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,1,&barrier,0,nullptr,0,nullptr);submit();return as;
    }
    void clearScene(){if(!logical)return;if(top){vkDestroyAccelerationStructureKHR(logical,top,nullptr);top={};}if(bottom){vkDestroyAccelerationStructureKHR(logical,bottom,nullptr);bottom={};}for(auto& b:buffers){if(b.mapped)vkUnmapMemory(logical,b.memory);vkDestroyBuffer(logical,b.buffer,nullptr);if(b.memory)vkFreeMemory(logical,b.memory,nullptr);}buffers.clear();triangles={};materials={};lights={};pixels={};output={};requests={};}
    void replaceStorage(Buffer& target,VkDeviceSize bytes,const void* data){
        if(target.mapped&&target.size>=std::max<VkDeviceSize>(bytes,16)){
            std::memset(target.mapped,0,std::size_t(target.size));
            if(bytes)std::memcpy(target.mapped,data,std::size_t(bytes));return;
        }
        auto replacement=buffer(bytes,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,true,data);
        if(target.buffer){
            auto old=std::find_if(buffers.begin(),buffers.end(),[&](const Buffer&b){return b.buffer==target.buffer;});
            if(old!=buffers.end()){if(old->mapped)vkUnmapMemory(logical,old->memory);vkDestroyBuffer(logical,old->buffer,nullptr);if(old->memory)vkFreeMemory(logical,old->memory,nullptr);buffers.erase(old);}
        }
        target=replacement;
    }
    void uploadMaterials(const Snapshot&s){
        struct GpuMat{Texel a,e;std::array<std::uint32_t,4> texture;};std::vector<GpuMat> ms;std::vector<Texel> texels;
        for(auto&m:s.materials){GpuMat out{{m.albedo.x,m.albedo.y,m.albedo.z,0},{m.emission.x,m.emission.y,m.emission.z,0},{0,0,0,0}};if(m.texture&&m.texture->width>0&&m.texture->height>0&&m.texture->linear.size()==std::size_t(m.texture->width)*m.texture->height){if(texels.size()+m.texture->linear.size()>4u*1024*1024)throw std::runtime_error("GPU RT texture cache exceeds 64 MiB");out.texture={unsigned(texels.size()),unsigned(m.texture->width),unsigned(m.texture->height),0};for(auto p:m.texture->linear)texels.push_back({p.x,p.y,p.z,0});}ms.push_back(out);}if(ms.empty())ms.resize(1);
        replaceStorage(materials,ms.size()*sizeof(GpuMat),ms.data());
        replaceStorage(pixels,texels.size()*sizeof(Texel),texels.empty()?nullptr:texels.data());
        ++sceneUploads.materialUploads;
    }
    void bindScene(){
        VkWriteDescriptorSetAccelerationStructureKHR asWrite{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR};asWrite.accelerationStructureCount=1;asWrite.pAccelerationStructures=&top;std::array<VkWriteDescriptorSet,7> writes{};std::array<VkDescriptorBufferInfo,6> infos{};Buffer bindings[]={triangles,materials,lights,pixels,output,requests};
        for(unsigned i=0;i<7;++i){auto&w=writes[i];w={VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};w.dstSet=set;w.dstBinding=i;w.descriptorCount=1;w.descriptorType=i?VK_DESCRIPTOR_TYPE_STORAGE_BUFFER:VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;if(!i)w.pNext=&asWrite;else{infos[i-1]={bindings[i-1].buffer,0,bindings[i-1].size};w.pBufferInfo=&infos[i-1];}}vkUpdateDescriptorSets(logical,7,writes.data(),0,nullptr);
    }
    void capture(const Snapshot&s){
        if(s.lights.size()>32||s.triangles.size()>200000||s.materials.size()>8192)throw std::runtime_error("GPU RT scene resource limit");
        for(auto&t:s.triangles)if(t.material>=s.materials.size())throw std::runtime_error("GPU RT invalid triangle material");
        // Light-only changes update the small light buffer; BLAS/TLAS stay intact.
        struct GpuLight{Texel p,d,c,cone;};std::vector<GpuLight> ls;for(auto&l:s.lights)ls.push_back({{l.position.x,l.position.y,l.position.z,float(l.type)},{l.direction.x,l.direction.y,l.direction.z,l.range},{l.color.x,l.color.y,l.color.z,l.intensity},{l.inner,l.outer,0,0}});
        if(top&&!s.geometryChanged&&lights.size>=std::max<std::size_t>(1,ls.size())*sizeof(GpuLight)){
            if(s.materialsChanged){uploadMaterials(s);bindScene();}
            if(!ls.empty())std::memcpy(lights.mapped,ls.data(),ls.size()*sizeof(GpuLight));lightCount=unsigned(ls.size());return;
        }
        clearScene();std::vector<Vec> vertices;struct GpuTri{Texel a,e1,e2,uv01,uv2,color0,color1,color2;};std::vector<GpuTri> ts;
        for(auto&t:s.triangles){vertices.insert(vertices.end(),{t.a,t.b,t.c});auto e1=t.b-t.a,e2=t.c-t.a;ts.push_back({{t.a.x,t.a.y,t.a.z,float(t.material)},{e1.x,e1.y,e1.z,0},{e2.x,e2.y,e2.z,0},{t.uv[0],t.uv[1],t.uv[2],t.uv[3]},{t.uv[4],t.uv[5],0,0},
            {t.colors[0].x,t.colors[0].y,t.colors[0].z,1},{t.colors[1].x,t.colors[1].y,t.colors[1].z,1},{t.colors[2].x,t.colors[2].y,t.colors[2].z,1}});}
        if(vertices.empty()){vertices.resize(3);ts.resize(1);}auto input=buffer(vertices.size()*sizeof(Vec),VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR|VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,true,vertices.data());
        VkAccelerationStructureGeometryKHR geometry{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};geometry.geometryType=VK_GEOMETRY_TYPE_TRIANGLES_KHR;geometry.flags=VK_GEOMETRY_OPAQUE_BIT_KHR;auto&tr=geometry.geometry.triangles;tr.sType=VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;tr.vertexFormat=VK_FORMAT_R32G32B32_SFLOAT;tr.vertexData.deviceAddress=address(input);tr.vertexStride=sizeof(Vec);tr.maxVertex=unsigned(vertices.size()-1);tr.indexType=VK_INDEX_TYPE_NONE_KHR;bottom=build(VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR,geometry,unsigned(vertices.size()/3));
        VkAccelerationStructureDeviceAddressInfoKHR ai{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR};ai.accelerationStructure=bottom;VkAccelerationStructureInstanceKHR one{};one.transform.matrix[0][0]=one.transform.matrix[1][1]=one.transform.matrix[2][2]=1;one.mask=255;one.flags=VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR;one.accelerationStructureReference=vkGetAccelerationStructureDeviceAddressKHR(logical,&ai);auto instances=buffer(sizeof(one),VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR|VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,true,&one);VkAccelerationStructureGeometryKHR tg{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};tg.geometryType=VK_GEOMETRY_TYPE_INSTANCES_KHR;tg.geometry.instances.sType=VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;tg.geometry.instances.data.deviceAddress=address(instances);top=build(VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR,tg,1);
        triangles=buffer(ts.size()*sizeof(GpuTri),VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,true,ts.data());
        lights=buffer(32*sizeof(GpuLight),VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,true);if(!ls.empty())std::memcpy(lights.mapped,ls.data(),ls.size()*sizeof(GpuLight));lightCount=unsigned(ls.size());
        output=buffer(64*rtResultTexels*sizeof(Texel),VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,true);requests=buffer(64*48,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,true);
        uploadMaterials(s);bindScene();++sceneUploads.geometryBuilds;
    }
    std::vector<RTProbe> evaluate(const std::vector<RTRequest>& jobs){
        if(jobs.empty())return{};
        if(!top||jobs.size()>64)throw std::runtime_error("GPU RT invalid probe batch");
        struct Args{Texel p;std::uint32_t params[4],counts[4];};static_assert(sizeof(Args)==48);
        auto input=static_cast<Args*>(requests.mapped);
        for(std::size_t i=0;i<jobs.size();++i){auto&j=jobs[i];if(j.rays<1||j.rays>512||j.lightRays<1||j.lightRays>8000||j.bounces<1||j.bounces>2)throw std::runtime_error("GPU RT invalid sample request");input[i]={{j.position.x,j.position.y,j.position.z,j.distance},{j.rays,j.lightRays,j.bounces,j.seed},{lightCount,j.lightOffset,j.totalLightRays?j.totalLightRays:j.lightRays,0}};}
        begin();VkMemoryBarrier upload{VK_STRUCTURE_TYPE_MEMORY_BARRIER};upload.srcAccessMask=VK_ACCESS_HOST_WRITE_BIT;upload.dstAccessMask=VK_ACCESS_SHADER_READ_BIT;vkCmdPipelineBarrier(command,VK_PIPELINE_STAGE_HOST_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,1,&upload,0,nullptr,0,nullptr);
        vkCmdBindPipeline(command,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline);vkCmdBindDescriptorSets(command,VK_PIPELINE_BIND_POINT_COMPUTE,pipelineLayout,0,1,&set,0,nullptr);if(timings){vkCmdResetQueryPool(command,timings,0,2);vkCmdWriteTimestamp(command,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,timings,0);}vkCmdDispatch(command,unsigned(jobs.size()),1,1);if(timings)vkCmdWriteTimestamp(command,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,timings,1);VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};barrier.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;barrier.dstAccessMask=VK_ACCESS_HOST_READ_BIT;vkCmdPipelineBarrier(command,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&barrier,0,nullptr,0,nullptr);submit();
        probeMs=0;if(timings){std::uint64_t times[2]{};if(vkGetQueryPoolResults(logical,timings,0,2,sizeof(times),times,sizeof(std::uint64_t),VK_QUERY_RESULT_64_BIT)==VK_SUCCESS){auto ticks=times[1]-times[0];if(timestampBits<64)ticks&=(std::uint64_t(1)<<timestampBits)-1;probeMs=double(ticks)*timestampPeriod/1e6;}}
        std::vector<RTProbe> results(jobs.size());for(std::size_t i=0;i<jobs.size();++i){auto data=static_cast<Texel*>(output.mapped)+rtResultTexels*i;auto&result=results[i];for(int k=0;k<9;++k)result.sh[k]={data[k].r,data[k].g,data[k].b};for(int k=0;k<64;++k)result.distance[k]=data[9+k].r;result.back=unsigned(data[73].r);result.rays=std::uint64_t(data[73].g);result.dependencies={{data[74].r,data[74].g,data[74].b},{data[75].r,data[75].g,data[75].b}};}return results;
    }
    ~Impl(){
        if(logical&&vkDeviceWaitIdle)vkDeviceWaitIdle(logical);if(logical){if(timings)vkDestroyQueryPool(logical,timings,nullptr);clearScene();if(pipeline)vkDestroyPipeline(logical,pipeline,nullptr);if(pipelineLayout)vkDestroyPipelineLayout(logical,pipelineLayout,nullptr);if(descriptors)vkDestroyDescriptorPool(logical,descriptors,nullptr);if(layout)vkDestroyDescriptorSetLayout(logical,layout,nullptr);if(fence)vkDestroyFence(logical,fence,nullptr);if(pool)vkDestroyCommandPool(logical,pool,nullptr);if(vkDestroyDevice)vkDestroyDevice(logical,nullptr);}if(instance&&vkDestroyInstance)vkDestroyInstance(instance,nullptr);
#ifdef _WIN32
        if(loader)FreeLibrary((HMODULE)loader);
#else
        if(loader)dlclose(loader);
#endif
    }
};
HardwareGI::HardwareGI():impl_(std::make_unique<Impl>()){impl_->init();}
HardwareGI::~HardwareGI()=default;
void HardwareGI::scene(const Snapshot&s){impl_->capture(s);}
RTProbe HardwareGI::probe(Vec p,float d,unsigned r,unsigned l,unsigned b,std::uint32_t seed){return impl_->evaluate({{p,d,r,l,b,seed}}).front();}
std::vector<RTProbe> HardwareGI::probes(const std::vector<RTRequest>& jobs){return impl_->evaluate(jobs);}
double HardwareGI::probeGpuMs()const{return impl_->probeMs;}
RTSceneUploads HardwareGI::sceneUploads()const{return impl_->sceneUploads;}
const std::string& HardwareGI::device()const{return impl_->name;}
RTSupport hardwareRTSupport(){static const RTSupport value=[](){try{HardwareGI backend;return RTSupport{true,backend.device(),{}};}catch(const std::exception&e){return RTSupport{false,{},e.what()};}}();return value;}
}
#else
namespace nc::gi {
double HardwareGI::probeGpuMs()const{return 0;}
RTSceneUploads HardwareGI::sceneUploads()const{return {};}
struct HardwareGI::Impl{};HardwareGI::HardwareGI(){throw std::runtime_error("This build has no Vulkan ray-query support");}HardwareGI::~HardwareGI()=default;
std::vector<RTProbe> HardwareGI::probes(const std::vector<RTRequest>&){return{};}
void HardwareGI::scene(const Snapshot&){}RTProbe HardwareGI::probe(Vec,float,unsigned,unsigned,unsigned,std::uint32_t){return{};}const std::string& HardwareGI::device()const{static const std::string empty;return empty;}
RTSupport hardwareRTSupport(){return{false,{},"This build has no Vulkan ray-query support; CPU GI is available"};}
}
#endif
