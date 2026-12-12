#pragma once
#include "render/ObjectRender.h"
#include "shader/ShaderData.h"
namespace doriax {class Scene;struct LightComponent;struct MeshComponent;}
namespace nc::shadow_size::bridge {
inline bool (*begin)(doriax::Scene*,doriax::LightComponent&)=nullptr;
inline bool (*beginIds)(doriax::Scene*,unsigned,unsigned,bool)=nullptr;
inline void (*endIds)(doriax::Scene*)=nullptr;
inline void (*end)(doriax::Scene*)=nullptr;
inline void (*parameters)(doriax::Scene*,const doriax::MeshComponent&,float*)=nullptr;
// Every depth draw binds a defined value, including scenes without atmosphere.
inline void bind(doriax::Scene* scene,const doriax::MeshComponent& mesh,doriax::ObjectRender& render,const doriax::ShaderData& shader){
    float value[4]{};if(parameters)parameters(scene,mesh,value);
    for(const auto& stage:shader.stages)for(const auto& block:stage.uniformblocks)
        if(block.name=="u_nc_shadowCaster")render.applyUniformBlock(int(block.slot),sizeof(value),value);
}
}
