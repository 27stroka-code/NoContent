#pragma once
namespace doriax {class Scene;class TextureRender;class Vector4;struct CameraComponent;}
namespace nc::atmosphere::bridge {
inline bool (*active)(doriax::Scene*)=nullptr;
inline doriax::TextureRender* (*resolve)(doriax::Scene*,doriax::CameraComponent&,
    doriax::TextureRender&,doriax::TextureRender&,doriax::TextureRender*,const doriax::Vector4*,unsigned,unsigned,unsigned)=nullptr;
}
