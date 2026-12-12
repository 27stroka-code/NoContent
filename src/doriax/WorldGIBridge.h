#pragma once
// Included by the generated Doriax overlay and NoContent. No engine-owned handles
// cross this internal native boundary into Lua. Single render thread only.
namespace doriax {class Scene;class ObjectRender;class ShaderData;class TextureRender;struct CameraComponent;}
namespace nc::gi::bridge {
inline void (*bind)(doriax::Scene*,doriax::ObjectRender&,doriax::ShaderData&)=nullptr;
inline void (*frame)(doriax::Scene*,bool)=nullptr;
inline void (*afterFrame)()=nullptr;
inline bool (*needsGBuffer)(doriax::Scene*)=nullptr;
inline void (*prepare)(doriax::Scene*,doriax::CameraComponent&,doriax::TextureRender&,doriax::TextureRender&,unsigned,unsigned)=nullptr;
struct FrameScope {doriax::Scene* scene;FrameScope(doriax::Scene*s):scene(s){if(frame)frame(scene,true);}~FrameScope(){if(frame)frame(scene,false);}};
}
