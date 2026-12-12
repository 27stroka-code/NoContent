#include "WorldSceneCapture.h"
#include "Scene.h"
#include "component/MeshComponent.h"
#include "component/InstancedMeshComponent.h"
#include <cmath>

namespace nc {
lighting::Commit WorldSceneCapture::capture(doriax::Scene&scene,const std::vector<doriax::Entity>& sources,
                                           const TextureReader&readTexture,const std::vector<doriax::Entity>& immutableMeshes){
    issues_.clear();std::set<Source> seen,geometrySeen;
    const std::set<doriax::Entity> immutable(immutableMeshes.begin(),immutableMeshes.end());
    auto issue=[&](doriax::Entity entity,unsigned part,const std::string&code){issues_.push_back({entity,part,code});};
    for(auto entity:std::set<doriax::Entity>(sources.begin(),sources.end())){
        if(!scene.findComponent<doriax::MeshComponent>(entity))continue;
        auto&mesh=scene.getComponent<doriax::MeshComponent>(entity);
        auto*instanced=scene.findComponent<doriax::InstancedMeshComponent>(entity);
        if(instanced&&(instanced->instancedBillboard||instanced->instancedCylindricalBillboard)){
            issue(entity,0,"billboard_instances_require_proxy");continue;
        }
        auto transform=worldTransform(scene,entity);
        if(!transform){issue(entity,0,transform.diagnostic);continue;}
        // Match the old GI adapter's 1 mm noise tolerance for body settling,
        // without changing the rendered transform or physical simulation.
        for(unsigned i:{3u,7u,11u})transform.transform.m[i]=std::round(transform.transform.m[i]*1000.f)/1000.f;
        for(unsigned part=0;part<mesh.numSubmeshes;++part){
            auto&sub=mesh.submeshes[part];auto&material=sub.material;
            const auto uv=unsigned(material.baseColorTexCoord);
            const Source geometryKey{entity,part,uv};
            const auto priorGeometry=geometryCache_.find(geometryKey);
            const auto* cached=priorGeometry==geometryCache_.end()?nullptr:&priorGeometry->second;
            // Prefab GLB buffers are frozen once loaded. Pose and material
            // are still evaluated below, including edits and rigid movement.
            auto geometry=cached&&immutable.count(entity)?*cached:readMeshSubmesh(mesh,part,uv,cached);
            if(!geometry||!geometry.mesh){issue(entity,part,geometry.diagnostic.empty()?"empty_geometry":geometry.diagnostic);continue;}
            geometrySeen.insert(geometryKey);geometryCache_[geometryKey]=geometry;
            lighting::Instance instance;instance.mesh=geometry.mesh;instance.geometryRevision=geometry.fingerprint;
            instance.transform=transform.transform;instance.sourceId=entity;instance.submeshId=part;
            instance.mobility=geometry.unsupportedDeformation?lighting::Mobility::deforming:lighting::Mobility::dynamicGeometry;
            // World visibility comes from existence in this managed root set.
            // Renderer visibility may be false solely due to chunk/frustum culling.
            instance.participation={true,mesh.castShadows,mesh.receiveShadows,true};
            auto&m=instance.material;
            m.baseColor={material.baseColorFactor.x,material.baseColorFactor.y,material.baseColorFactor.z,material.baseColorFactor.w};
            m.metallic=material.metallicFactor;m.roughness=material.roughnessFactor;
            m.emission={material.emissiveFactor.x,material.emissiveFactor.y,material.emissiveFactor.z};
            m.alphaCutoff=material.alphaCutoff;m.doubleSided=!sub.faceCulling;m.unlit=!mesh.receiveLights;
            m.alphaMode=material.alphaMode==doriax::MaterialAlphaMode::MASK?lighting::AlphaMode::mask:
                material.alphaMode==doriax::MaterialAlphaMode::BLEND?lighting::AlphaMode::blend:lighting::AlphaMode::opaque;
            if(material.alphaMode==doriax::MaterialAlphaMode::AUTO&&(material.baseColorFactor.w<1||sub.alphaBlend))m.alphaMode=lighting::AlphaMode::blend;
            m.baseColorTexture=readTexture(material.baseColorTexture,true,entity);
            m.emissionTexture=readTexture(material.emissiveTexture,true,entity);
            m.metallicRoughnessTexture=readTexture(material.metallicRoughnessTexture,false,entity);
            m.normalTexture=readTexture(material.normalTexture,false,entity);
            m.occlusionTexture=readTexture(material.occlusionTexture,false,entity);
            for(auto* texture:{&material.baseColorTexture,&material.emissiveTexture,&material.metallicRoughnessTexture,&material.normalTexture,&material.occlusionTexture})
                if(!texture->empty()&&!readTexture(*texture,texture==&material.baseColorTexture||texture==&material.emissiveTexture,entity))issue(entity,part,"texture_cpu_data_unavailable");
            auto publish=[&](std::size_t slot,const lighting::Instance&value){
                Source source{entity,part,slot};auto old=cache_.find(source);
                if(old==cache_.end())old=cache_.emplace(source,Cached{nextId_++,{}}).first;
                auto accepted=registry_.upsert(old->second.id,value);
                if(!accepted){issue(entity,part,accepted.error);return;}
                old->second.key=accepted.key;seen.insert(source);
            };
            if(!instanced)publish(0,instance);
            else for(std::size_t at=0;at<instanced->instances.size();++at){
                const auto&local=instanced->instances[at];if(!local.visible)continue;
                if(local.textureRect.getX()!=0||local.textureRect.getY()!=0||local.textureRect.getWidth()!=1||local.textureRect.getHeight()!=1){issue(entity,part,"instance_texture_rect_requires_proxy");continue;}
                auto copy=instance;
                const auto matrix=doriax::Matrix4::translateMatrix(local.position)*local.rotation.getRotationMatrix()*doriax::Matrix4::scaleMatrix(local.scale);
                lighting::Transform localTransform;
                for(int row=0;row<3;++row)for(int col=0;col<4;++col)localTransform.m[row*4+col]=matrix.get(col,row);
                for(int row=0;row<3;++row)for(int col=0;col<4;++col){
                    double value=col==3?instance.transform.m[row*4+3]:0;
                    for(int k=0;k<3;++k)value+=double(instance.transform.m[row*4+k])*localTransform.m[k*4+col];
                    copy.transform.m[row*4+col]=float(value);
                }
                copy.material.baseColor.r*=local.color.x;copy.material.baseColor.g*=local.color.y;
                copy.material.baseColor.b*=local.color.z;copy.material.baseColor.a*=local.color.w;
                publish(at+1,copy);
            }
        }
    }
    for(auto at=cache_.begin();at!=cache_.end();){
        if(!seen.count(at->first)){registry_.remove(at->second.key);at=cache_.erase(at);}else ++at;
    }
    for(auto at=geometryCache_.begin();at!=geometryCache_.end();)if(!geometrySeen.count(at->first))at=geometryCache_.erase(at);else ++at;
    return registry_.commit();
}
}
