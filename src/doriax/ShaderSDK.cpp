#include "ShaderSDK.h"
#include "pool/ShaderPool.h"
#include "shader/ShaderDataSerializer.h"
#include "object/Mesh.h"
#include "platform/GraphicsCapabilities.h"
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <mutex>
#include <set>

namespace nc {
namespace {
std::vector<std::uint8_t> readShader(const std::string&name){
    std::ifstream f("assets/shaders/"+name,std::ios::binary|std::ios::ate);if(!f)return{};const auto size=f.tellg();if(size<=0||size>8*1024*1024)return{};
    std::vector<std::uint8_t>b(static_cast<std::size_t>(size));f.seekg(0);f.read(reinterpret_cast<char*>(b.data()),size);if(!f)return{};return b;
}
}
struct ShaderSDK::State {
    struct Entry {std::shared_ptr<const SurfaceMaterial> material;std::shared_ptr<const ModFileSystem> files;std::string base;};
    std::map<std::string,Entry> prefabs;
    std::map<std::string,std::string> bases;
    std::map<std::string,std::string> surfaces;
    bool installed=false;
    std::set<std::string> reported;
    std::mutex mutex;
    void report(const std::string&key,const std::string&state,const std::string&reason){std::lock_guard<std::mutex> lock(mutex);if(reported.insert(key+state+reason).second)std::cout<<"[SHADER_SDK] "<<state<<" resource="<<key<<" reason="<<reason<<'\n';}
    doriax::ShaderBuildResult build(doriax::ShaderKey key){
        using Pool=doriax::ShaderPool;doriax::ShaderBuildResult result;result.state=doriax::ResourceLoadState::Failed;
        const auto type=Pool::getShaderTypeFromKey(key);const auto props=Pool::getPropertiesFromKey(key);const auto custom=Pool::getCustomIdFromKey(key);
        const auto name=Pool::getShaderStr(type,props)+"_"+Pool::getShaderLangStr()+".sdat";auto baseline=readShader(name);
        if(!custom){if(doriax::ShaderDataSerializer::readFromBytes(baseline,Pool::getStorageKey(key),result.data))result.state=doriax::ResourceLoadState::Finished;return result;}
        const auto base=Pool::getCustomShaderName(custom);Entry e;std::string source;
        {std::lock_guard<std::mutex> lock(mutex);auto found=bases.find(base);if(found==bases.end())return result;source=found->second;e=prefabs.at(source);}
        const auto&package=*e.material;
        auto fallback=[&](const char*why){report(source+":"+name,"fallback",why);return result;};
        const auto variant=package.variants.find(name);if(variant==package.variants.end())return fallback("variant_unavailable");
        if(shaderFingerprint(baseline)!=variant->second.baseline)return fallback("renderer_abi_mismatch");
        try{
            auto bytes=e.files->readBytes(variant->second.file);if(bytes.size()>8*1024*1024)return fallback("shader_size_limit");
            if(!doriax::ShaderDataSerializer::readFromBytes(bytes,Pool::getStorageKey(key),result.data))return fallback("shader_data_invalid");
            // Serialized bindings must match the shipped baseline exactly. The SDK
            // changes fragment colour only; depth/vertex/resource ABI is not extensible.
            doriax::ShaderData expected;if(!doriax::ShaderDataSerializer::readFromBytes(baseline,Pool::getStorageKey(key),expected))return fallback("baseline_unavailable");
            if(result.data.stages.size()!=2||expected.stages.size()!=2)return fallback("shader_interface_invalid");
            const auto&a=result.data.stages[0];const auto&b=expected.stages[0];
            if(a.source!=b.source||a.bytecode.size!=b.bytecode.size||(a.bytecode.size&&std::memcmp(a.bytecode.data,b.bytecode.data,a.bytecode.size)!=0))return fallback("vertex_stage_changed");
            // Deep copies own their bytecode. Strip executable data, then compare
            // every serialized reflection field, including language/slots/sizes.
            doriax::ShaderData left=result.data,right=expected;left.releaseSourceData();right.releaseSourceData();std::vector<unsigned char>x,y;
            if(!doriax::ShaderDataSerializer::writeToBytes(x,Pool::getStorageKey(key),left)||!doriax::ShaderDataSerializer::writeToBytes(y,Pool::getStorageKey(key),right)||x!=y)return fallback("shader_interface_invalid");
            // ShaderPool owns deferred GPU creation and marks driver failures
            // before RenderSystem selects the standard material fallback.
            result.state=doriax::ResourceLoadState::Finished;report(source+":"+name,"validated","surface_color_v0");return result;
        }catch(...){return fallback("shader_resource_unavailable");}
    }
};
ShaderSDK::ShaderSDK(const ModRegistry&mods):state_(std::make_shared<State>()){
    static std::atomic<unsigned> serial{0};const auto generation=++serial;
    for(const auto&v:mods.visuals)if(v.second.surfaceMaterial){
        State::Entry e{v.second.surfaceMaterial,v.second.files,"nc_surface_"+std::to_string(generation)+"_"+v.first};
        state_->bases.emplace(e.base,v.first);state_->prefabs.emplace(v.first,std::move(e));
    }
    // Do not replace the normal runtime path if no mod uses the SDK.
    if(!state_->prefabs.empty()){doriax::ShaderPool::setShaderBuilder([state=state_](doriax::ShaderKey k){return state->build(k);});state_->installed=true;}
}
ShaderSDK::~ShaderSDK(){if(state_->installed)doriax::ShaderPool::setShaderBuilder({});}
void ShaderSDK::applySurfaceShader(doriax::Mesh&mesh,const SurfaceMaterial&material,std::shared_ptr<const ModFileSystem> files){
    std::string base;
    // A runtime material may switch coverage/normal-map families. Choose PBR
    // before asking the driver when the optional package lacks that family.
    bool family=false;const bool normal=!material.normalTexture.empty(),mask=material.alphaMode=="mask",opaque=material.alphaMode=="opaque"&&!material.baseColorTexture.empty();
    for(const auto&v:material.variants){const auto&name=v.first;
        family|=(name.find("Nmp")!=std::string::npos)==normal&&(name.find("Ams")!=std::string::npos)==mask&&(name.find("Aop")!=std::string::npos)==opaque;
    }
    if(files&&family&&!graphicsPolicy().legacy&&!std::getenv("NC_SHADER_SDK_FORCE_FALLBACK")&&!material.variants.empty()){
        std::string signature=files->source()+":"+material.package;
        for(const auto&v:material.variants)signature+=v.first+v.second.file+v.second.baseline;
        {std::lock_guard<std::mutex> lock(state_->mutex);auto at=state_->surfaces.find(signature);
            if(at!=state_->surfaces.end())base=at->second;
            else if(state_->surfaces.size()<128){base="nc_material_"+std::to_string(reinterpret_cast<std::uintptr_t>(state_.get()))+"_"+std::to_string(state_->surfaces.size());
                const auto key="material:"+base;state_->bases.emplace(base,key);state_->prefabs.emplace(key,State::Entry{std::make_shared<SurfaceMaterial>(material),files,base});state_->surfaces.emplace(signature,base);}
        }
        if(!state_->installed){doriax::ShaderPool::setShaderBuilder([state=state_](doriax::ShaderKey k){return state->build(k);});state_->installed=true;}
    }
    auto&m=mesh.getComponent<doriax::MeshComponent>();if(m.customShader!=base){m.customShader=base;m.needReload=true;}
}
void ShaderSDK::apply(doriax::Mesh&mesh,const std::string&prefab)const{
    const auto at=state_->prefabs.find(prefab);if(at==state_->prefabs.end())return;const auto&e=at->second;const auto&r=*e.material;
    auto&m=mesh.getComponent<doriax::MeshComponent>();for(unsigned i=0;i<m.numSubmeshes;++i){auto&p=m.submeshes[i];auto material=p.material;
        material.baseColorFactor={r.color[0],r.color[1],r.color[2],1};material.emissiveFactor={r.emission[0],r.emission[1],r.emission[2]};material.metallicFactor=r.metallic;material.roughnessFactor=r.roughness;
        // With alpha=1 and no base texture AUTO is already opaque. It also
        // preserves the shipped non-UV shader variant (there is no Aop variant
        // without a base texture). Textured models need explicit opaque coverage.
        material.alphaMode=material.baseColorTexture.empty()?doriax::MaterialAlphaMode::AUTO:doriax::MaterialAlphaMode::ALPHA_OPAQUE;
        mesh.setMaterial(i,material);p.overrideFields|=doriax::SubmeshOverride_BaseColorFactor|doriax::SubmeshOverride_MetallicFactor|doriax::SubmeshOverride_RoughnessFactor|doriax::SubmeshOverride_EmissiveFactor|doriax::SubmeshOverride_AlphaMode;
    }
    const bool disabled=graphicsPolicy().legacy||std::getenv("NC_SHADER_SDK_FORCE_FALLBACK")||r.variants.empty();const auto base=disabled?std::string{}:e.base;
    if(m.customShader!=base){m.customShader=base;m.needReload=true;}
    if(disabled&&(!r.package.empty()||!r.diagnostic.empty()))state_->report(prefab,"fallback",r.diagnostic.empty()?"backend_or_policy":r.diagnostic);
}
}
