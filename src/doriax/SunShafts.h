#pragma once
#include <unordered_set>
#include <optional>
#include "Scene.h"
#include "component/CameraComponent.h"
#include "render/FramebufferRender.h"
#include "render/ShaderRender.h"
#include <unordered_map>
namespace doriax {struct MeshComponent;struct LightComponent;}
namespace nc {
class SunShafts {
public:
    SunShafts(doriax::Scene&,doriax::Entity,doriax::Vector3 minimum,doriax::Vector3 maximum);~SunShafts();
    void setEnabled(bool enabled);
    void setSunFillFalloff(bool enabled, std::optional<double> minimum={}){
        useFillFalloff_=enabled;
        minimumFill_=float(minimum.value_or(defaultMinimumFill_));
    }
    bool available();
    void setCloudProjection(bool enabled){cloudProjection_=enabled;}
    void setCloudOrigin(doriax::Vector3 origin){cloudOrigin_=origin;}
    void clearCasterSizes(){casterSizes_.clear();shadowOwners_.clear();grass_.clear();}
    void setGrassReceiver(doriax::Entity mesh){grass_.insert(mesh);}
    void setShadowOwner(doriax::Entity mesh,doriax::Entity owner){shadowOwners_[mesh]=owner;}
    void setCasterSize(doriax::Entity entity,float metres){casterSizes_[entity]=metres;}
    doriax::TextureRender* resolve(doriax::CameraComponent&,doriax::TextureRender&,doriax::TextureRender&,
        doriax::TextureRender*,const doriax::Vector4*,unsigned,unsigned,unsigned);
private:
    void destroyTargets();void capture();
    bool loadCloudProjection();
    doriax::TextureRender* projectClouds(doriax::CameraComponent&,doriax::TextureRender&,doriax::TextureRender&,
        doriax::TextureRender&,const doriax::Vector4&,const doriax::LightComponent&,unsigned,unsigned);
    bool beginSizeMask(doriax::LightComponent&);void endSizeMask();
    bool beginIds(unsigned width,unsigned height,bool light);
    void endIds();
    void casterParameters(const doriax::MeshComponent&,float*);
    doriax::Scene& scene_;doriax::Entity light_;
    doriax::ShaderRender shader_,hdrShader_;sg_pipeline pipeline_{},hdrPipeline_{};
    bool hdrTarget_=false,hdrLoaded_=false;
    doriax::ShaderRender cloudShader_;
    sg_pipeline cloudPipeline_{};
    doriax::Vector3 cloudOrigin_{0,0,0};
    bool cloudProjection_=false,cloudFailed_=false;
    doriax::FramebufferRender scattering_,composite_,lightReach_;doriax::CameraRender pass_;
    doriax::Vector3 fillOrigin_,fillStep_;unsigned fillX_=2,fillY_=2,fillZ_=2;
    doriax::FramebufferRender sizeMask_,lightIds_,receiverIds_;
    doriax::CameraRender sizePass_;
    bool idDrawing_=false,lightIdsReady_=false,receiverIdsReady_=false;
    std::unordered_map<const doriax::MeshComponent*,std::uint32_t> frameIds_;
    std::unordered_map<doriax::Entity,float> casterSizes_;
    std::unordered_set<doriax::Entity> grass_;
    std::unordered_map<doriax::Entity,doriax::Entity> shadowOwners_;
    std::unordered_map<const doriax::MeshComponent*,float> frameSizes_;
    float neutrality_=1,smallSize_=.5f,largeSize_=3;
    float fillFalloff_=1,fillReference_=.12f,minimumFill_=.18f,defaultMinimumFill_=.18f;
    unsigned maskResolution_=2048;
    bool sizeDrawing_=false,sizeReady_=false;
    unsigned width_=0,height_=0,frames_=0;
    unsigned receiverWidth_=0,receiverHeight_=0;
    bool enabled_=true,loaded_=false,failed_=false,useFillFalloff_=true;
};
}
