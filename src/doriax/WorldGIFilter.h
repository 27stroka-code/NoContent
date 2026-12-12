#pragma once
#include "render/ObjectRender.h"
#include "render/FramebufferRender.h"
#include "render/CameraRender.h"
#include <array>
namespace nc {
// Cached spatial SH filtering in world-probe coordinates; no camera history.
class WorldGIFilter {
public:
    ~WorldGIFilter();
    bool prepare(doriax::TextureRender&,const float*,unsigned);
    void bind(doriax::ObjectRender&,doriax::ShaderData&,float*);
    unsigned passes()const{return passes_;}
    unsigned width()const{return width_;}
    unsigned height()const{return height_;}
    bool failed()const{return failed_;}
    void capture()const;
private:
    bool load();void destroyTargets();
    std::array<doriax::FramebufferRender,2> targets_;
    doriax::ShaderRender shader_;sg_pipeline pipeline_{};
    doriax::CameraRender pass_;
    doriax::TextureRender *atlas_=nullptr,*output_=nullptr;
    std::array<float,68> params_{};
    unsigned width_=0,height_=0,passes_=0;
    bool loaded_=false,failed_=false;
};
}
