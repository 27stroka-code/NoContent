#include "color/Color.h"
#include "MaterialRenderer.h"
#include "ShaderSDK.h"
#include "mods/ModFileSystem.h"
#include "texture/TextureData.h"
#include "component/MeshComponent.h"
#include "util/Color.h"
#include <iostream>

namespace nc {
doriax::Texture MaterialRenderer::texture(const std::shared_ptr<const ModFileSystem>&files,const std::string&path){
    if(path.empty()||!files)return {};
    const auto key=files->source()+"/"+path;auto at=textures_.find(key);if(at!=textures_.end())return at->second;
    doriax::Texture result;
    try{auto bytes=files->readBytes(path);doriax::TextureData data(bytes.data(),unsigned(bytes.size()));
        if(data.getData()&&data.getWidth()>0&&data.getHeight()>0&&data.getWidth()<=8192&&data.getHeight()<=8192)result.setData(key,data);
        else std::cout<<"[MATERIAL] texture_fallback path="<<path<<" reason=decode_or_dimensions\n";
    }catch(const std::exception&){std::cout<<"[MATERIAL] texture_fallback path="<<path<<" reason=read_failed\n";}
    textures_.emplace(key,result);return result;
}
void MaterialRenderer::apply(doriax::Mesh&mesh,const materials::Definition&definition,std::uint64_t serial,const std::array<double,3>&tint,ShaderSDK&sdk){
    auto&component=mesh.getComponent<doriax::MeshComponent>();if(!component.numSubmeshes)return;
    if(!saved_.count(mesh.getEntity())){Saved s;s.shader=component.customShader;for(unsigned i=0;i<component.numSubmeshes;++i){s.materials.push_back(mesh.getMaterial(i));s.culling.push_back(mesh.isFaceCulling(i));s.flags.push_back(component.submeshes[i].overrideFields);}saved_.emplace(mesh.getEntity(),std::move(s));}
    auto&saved=saved_.at(mesh.getEntity());const bool changed=saved.serial!=serial||saved.tint!=tint;
    const auto&v=definition.visual;
    if(changed){const auto multiplier=doriax::Vector4(float(color::decodeSRGB(tint[0])),float(color::decodeSRGB(tint[1])),float(color::decodeSRGB(tint[2])),1);
    doriax::Material m;m.name="NoContent/Materials/"+definition.id;
    m.baseColorFactor={v.color[0]*multiplier.x,v.color[1]*multiplier.y,v.color[2]*multiplier.z,v.opacity};m.metallicFactor=v.metallic;m.roughnessFactor=v.roughness;
    if(v.alphaMode=="opaque")m.baseColorFactor.w=1; // Opaque coverage ignores opacity by contract.
    m.emissiveFactor={v.emission[0],v.emission[1],v.emission[2]};m.alphaCutoff=v.alphaCutoff;
    m.baseColorTexture=texture(definition.files,v.baseColorTexture);m.normalTexture=texture(definition.files,v.normalTexture);m.emissiveTexture=texture(definition.files,v.emissionTexture);m.metallicRoughnessTexture=texture(definition.files,v.metallicRoughnessTexture);m.occlusionTexture=texture(definition.files,v.occlusionTexture);
    m.alphaMode=v.alphaMode=="blend"?doriax::MaterialAlphaMode::BLEND:v.alphaMode=="mask"?doriax::MaterialAlphaMode::MASK:m.baseColorTexture.empty()?doriax::MaterialAlphaMode::AUTO:doriax::MaterialAlphaMode::ALPHA_OPAQUE;
    saved.applied=std::move(m);saved.serial=serial;saved.tint=tint;
    }
    const auto&m=saved.applied;
    for(unsigned i=0;i<component.numSubmeshes;++i){const auto& old=component.submeshes[i].material;
        if(old.baseColorTexture.getId()!=m.baseColorTexture.getId()||
           old.baseColorTexture.getPath()!=m.baseColorTexture.getPath()||
           old.metallicRoughnessTexture.getId()!=m.metallicRoughnessTexture.getId()||
           old.metallicRoughnessTexture.getPath()!=m.metallicRoughnessTexture.getPath())
            component.submeshes[i].needUpdateGBufferTexture=true;
        if(old.alphaMode!=m.alphaMode||old.baseColorTexture.empty()!=m.baseColorTexture.empty()||old.normalTexture.empty()!=m.normalTexture.empty()||old.emissiveTexture.empty()!=m.emissiveTexture.empty()||old.metallicRoughnessTexture.empty()!=m.metallicRoughnessTexture.empty()||old.occlusionTexture.empty()!=m.occlusionTexture.empty())component.needReload=true;
        mesh.setMaterial(i,m);mesh.setFaceCulling(i,!v.doubleSided);
        component.submeshes[i].overrideFields|=doriax::SubmeshOverride_Material|doriax::SubmeshOverride_FaceCulling;
    }
    if(changed||component.customShader!=saved.appliedShader){sdk.applySurfaceShader(mesh,v,definition.files);saved.appliedShader=component.customShader;}
}
void MaterialRenderer::restore(doriax::Mesh&mesh){
    auto at=saved_.find(mesh.getEntity());if(at==saved_.end())return;auto&component=mesh.getComponent<doriax::MeshComponent>();
    for(unsigned i=0;i<component.numSubmeshes&&i<at->second.materials.size();++i){mesh.setMaterial(i,at->second.materials[i]);mesh.setFaceCulling(i,at->second.culling[i]);component.submeshes[i].overrideFields=at->second.flags[i];}
    component.customShader=at->second.shader;component.needReload=true;saved_.erase(at);
}
void MaterialRenderer::retain(const std::set<doriax::Entity>&active){for(auto it=saved_.begin();it!=saved_.end();)if(!active.count(it->first))it=saved_.erase(it);else ++it;}
}
