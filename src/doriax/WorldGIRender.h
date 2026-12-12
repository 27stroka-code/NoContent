#pragma once
#include "gi/WorldGI.h"
#include "Scene.h"
#include "Shape.h"
#include "Camera.h"
#include "render/TextureRender.h"
#include <map>
#include <fstream>
#include "WorldGIProfiler.h"
#include "WorldGIFilter.h"
#include "WorldSceneCapture.h"
#include "WorldTextureCapture.h"
#include "lighting/LegacyTransport.h"

namespace nc {
class WorldView;
class WorldGIRender {
public:
    WorldGIRender(doriax::Scene&,gi::Config,gi::Bounds);
    ~WorldGIRender();
    void update(float dt,const std::vector<doriax::Shape*>&,const doriax::Camera&,const std::vector<unsigned>& transientLights,
                const std::vector<doriax::Entity>& meshes,const std::vector<gi::Light>& logicalLights,
                const std::vector<doriax::Entity>& immutableMeshes);
    const gi::Bounds& volume()const{return volume_;}
    const gi::Field* field()const{return field_.get();}
    bool wantsCapture(float dt)const{return config_.quality!=gi::Quality::off&&snapshotTime_<=dt;}
    std::uint64_t boundDraws()const{return boundDraws_;}
    void bind(doriax::ObjectRender&,doriax::ShaderData&,bool enabled=true);
    void frame(bool begin);
    unsigned filterPasses()const{return filterReady_?filter_.passes():0;}
    unsigned smoothing()const{return config_.smoothing;}
    void captureFilter()const{filter_.capture();}
private:
    friend void verifyUltrakill(WorldView&);
    friend void verifyCustomGICapture(WorldView&);
    friend void verifyLightRegistry(WorldView&,bool);
    void parameters(float*)const;
    std::shared_ptr<const gi::Snapshot> capture(const std::vector<doriax::Shape*>&,const std::vector<doriax::Entity>& meshes={},
                                               const std::vector<doriax::Entity>& immutableMeshes={});
    doriax::Scene& scene_;gi::Config config_;gi::WorldGI transport_;
    std::shared_ptr<const gi::Snapshot> snapshot_;
    std::shared_ptr<const gi::Field> field_;
    doriax::TextureRender atlas_;
    WorldGIFilter filter_;
    bool filterReady_=false;
    WorldTextureCapture textures_;
    WorldSceneCapture visualScene_;
    lighting::LegacyTransport legacyTransport_;
    std::uint64_t visualRevision_=0;
    std::string reportedSceneIssues_;
    float snapshotTime_=0,requestTime_=0,logTime_=0;int height_=0;
    std::ofstream metrics_;
    std::unique_ptr<WorldGIProfiler> profiler_,filterProfiler_;
    double captureMs_=0,uploadMs_=0;
    bool submittedFilter_=false;
    std::uint64_t frameCount_=0,lastJob_=0;
    bool reducedSampling_=false;
    std::uint64_t boundDraws_=0;
    gi::Bounds volume_;
    double elapsed_=0;
    std::vector<unsigned> transientLights_;
    std::vector<gi::Light> logicalLights_;
    std::string reportedTracing_;
};
}
