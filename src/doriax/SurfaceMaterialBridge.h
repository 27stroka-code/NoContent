#pragma once
#include "Scene.h"
#include "component/MeshComponent.h"
#include "render/ObjectRender.h"
#include "shader/ShaderData.h"
#include <map>
#include <cmath>
#include <cstdlib>

namespace nc::surface {
inline constexpr const char* waterMaterial="NoContent/Surface/water/v1";
inline std::map<doriax::Scene*,double> clocks;
inline void advance(doriax::Scene* scene,float dt){
    // The wave periods are integral divisions of 2*pi, so wrapping is continuous.
    clocks[scene]=std::fmod(clocks[scene]+dt,6283.185307179586);
}
inline void bind(doriax::Scene* scene,const doriax::Submesh& mesh,doriax::ObjectRender& render,const doriax::ShaderData& shader){
    float value[4]{};
    if(mesh.material.name==waterMaterial&&!std::getenv("NC_WATER_DETAIL_OFF")){
        value[0]=1;const auto clock=clocks.find(scene);value[1]=clock==clocks.end()?0.f:float(clock->second);
        value[2]=2.f;value[3]=22.f;
    }
    // Always bind a defined value, including non-water meshes sharing the shader.
    for(const auto& stage:shader.stages)for(const auto& block:stage.uniformblocks)
        if(block.name=="u_nc_surface")render.applyUniformBlock(int(block.slot),sizeof(value),value);
}
}
