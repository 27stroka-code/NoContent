#include "WorldView.h"
#include "MaterialRenderer.h"
#include "ModelMeshes.h"
#include "ReflectionBridge.h"
#include "component/ModelComponent.h"
namespace nc {
void WorldView::syncMaterials(const World&world,bool before){
    std::set<doriax::Entity> active;
    bool reflective=false;
    for(const auto&item:world.entities()){
        const auto&entity=item.second;
        if(before){
            if(entity.resolvedMaterial)continue;
            const auto old=renderedEntities_.find(item.first);
            if(old==renderedEntities_.end()||!old->second.resolvedMaterial)continue;
        }else{
            if(!entity.resolvedMaterial)continue;
            const auto& surface=entity.resolvedMaterial->visual;
            const auto& color=surface.color;
            const float reflectance=.04f*(1-surface.metallic)+surface.metallic*std::max({color[0],color[1],color[2]});
            reflective|=surface.alphaMode!="blend"&&(surface.roughness<.84f||!surface.metallicRoughnessTexture.empty())&&reflectance>.005f;
        }
        auto apply=[&](doriax::Mesh&mesh){
            if(before)materialRenderer_->restore(mesh);
            else{active.insert(mesh.getEntity());materialRenderer_->apply(mesh,*entity.resolvedMaterial,entity.materialSerial,entity.color,*shaderSDK_);}
        };
        auto shapes=objects_.find(item.first);if(shapes!=objects_.end())for(const auto&shape:shapes->second)apply(*shape);
        auto model=worldModels_.find(item.first);if(model!=worldModels_.end())forEachModelMesh(scene_,*model->second,apply);
    }
    if(!before){
        materialRenderer_->retain(active);
        auto at=reflections::scenes.find(&scene_);
        if(at!=reflections::scenes.end())at->second.requested=reflective;
    }
}
}
