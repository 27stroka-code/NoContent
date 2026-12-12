#pragma once
namespace doriax {class Scene;struct LightComponent;}
namespace nc::shadow::bridge {
// Optional projection provider; false retains the renderer's normal camera fit.
inline bool (*project)(doriax::Scene*,doriax::LightComponent&)=nullptr;
}
