#pragma once
#include "Scene.h"
#include "component/CameraComponent.h"
#include "render/FramebufferRender.h"
#include "render/ShaderRender.h"
#include <array>
#include <chrono>
namespace nc {
class TemporalAA {
public:
    explicit TemporalAA(doriax::Scene&);~TemporalAA();
    bool available();
    void validate()const;
    unsigned frames()const{return frames_;}
    unsigned resets()const{return resets_;}
    void jitter(doriax::CameraComponent&,unsigned,unsigned);
    doriax::TextureRender* resolve(doriax::CameraComponent&,doriax::TextureRender&,doriax::TextureRender&,unsigned,unsigned);
private:
    void resetTargets();
    doriax::Scene& scene_;
    doriax::ShaderRender shader_;sg_pipeline pipeline_{},hdrPipeline_{};
    std::array<doriax::FramebufferRender,2> history_;
    doriax::CameraRender pass_;
    doriax::Matrix4 base_,previous_,projection_;
    doriax::Vector3 previousPosition_,previousDirection_;
    unsigned width_=0,height_=0,index_=0,phase_=0,frames_=0,resets_=0;
    bool loaded_=false,failed_=false,valid_=false,jittered_=false;
    bool historyHdr_=false;
    std::chrono::steady_clock::time_point time_{};
};
}
