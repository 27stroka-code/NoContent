#pragma once
#include "render/Render.h"
#include "sokol_gfx.h"
namespace doriax {class Scene;class TextureRender;class ObjectRender;class ShaderData;}
namespace nc::hdr::bridge {
inline bool allocating=false,inPass=false;
struct Allocation {bool previous;explicit Allocation(bool enabled):previous(allocating){allocating=enabled;}~Allocation(){allocating=previous;}};
inline bool (*active)(doriax::Scene*)=nullptr;
inline bool (*displayGrade)(doriax::Scene*)=nullptr;
inline sg_pipeline (*pipeline)(sg_pipeline)=nullptr;
inline void (*release)(sg_pipeline)=nullptr;
inline void (*frame)()=nullptr;
inline void (*bind)(doriax::Scene*,doriax::ObjectRender&,doriax::ShaderData&)=nullptr;
inline doriax::TextureRender* (*resolve)(doriax::Scene*,doriax::TextureRender&,unsigned,unsigned)=nullptr;
inline bool enabled(doriax::Scene*s){return active&&active(s);}
}
