#pragma once
#include "Scene.h"
#include "component/LightComponent.h"
#include "math/Vector3.h"

namespace nc {
// Fixed world-space receiver/caster bounds for a directional light. Geometry
// still renders into the shadow atlas every frame, including dynamic bodies.
class DirectionalShadowVolume {
public:
    DirectionalShadowVolume(doriax::Scene&,doriax::Entity,doriax::Vector3 min,doriax::Vector3 max);
    ~DirectionalShadowVolume();
    void follow(doriax::Vector3 focus,float radius);
    DirectionalShadowVolume(const DirectionalShadowVolume&)=delete;
    DirectionalShadowVolume& operator=(const DirectionalShadowVolume&)=delete;
private:
    bool apply(doriax::LightComponent&);
    doriax::Scene& scene_;doriax::Entity light_;
    doriax::Vector3 min_,max_,direction_;
    doriax::Matrix4 view_,projection_;
    bool fitted_=false;
    doriax::Vector3 focus_;float followRadius_=0;
};
}
