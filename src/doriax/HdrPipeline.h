#pragma once
#include "Scene.h"
#include "WorkspaceGlass.h"
#include "render/FramebufferRender.h"
#include "render/ShaderRender.h"
#include "render/CameraRender.h"
namespace nc {
class HdrPipeline {
public:
    explicit HdrPipeline(doriax::Scene&);~HdrPipeline();
    bool active() const { return false; }
private:
    bool loadGrade(bool glass=false);
    doriax::ShaderRender glassShader_;
    sg_pipeline glassGrade_{};
    bool glassAttempted_=false;
public:
    WorkspaceGlass workspace;
private:
    doriax::TextureRender* resolve(doriax::TextureRender&,unsigned,unsigned);
    doriax::Scene& scene_;
    doriax::ShaderRender gradeShader_;
    doriax::FramebufferRender display_;
    doriax::CameraRender pass_;
    sg_pipeline grade_{};
    bool gradeAttempted_=false;
    unsigned width_=0,height_=0;
};
}
