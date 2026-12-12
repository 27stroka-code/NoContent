#pragma once
namespace doriax {class Scene;struct CameraComponent;class TextureRender;}
namespace nc::temporal::bridge {
inline bool (*active)(doriax::Scene*)=nullptr;
inline void (*jitter)(doriax::Scene*,doriax::CameraComponent&,unsigned,unsigned)=nullptr;
inline doriax::TextureRender* (*resolve)(doriax::Scene*,doriax::CameraComponent&,doriax::TextureRender&,doriax::TextureRender&,unsigned,unsigned)=nullptr;
}
