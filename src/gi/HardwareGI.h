#pragma once
#include "WorldGI.h"
namespace nc::gi {
struct RTSupport {bool available=false;std::string device,reason;};
RTSupport hardwareRTSupport();
inline constexpr unsigned rtResultTexels=76;
struct RTProbe {std::array<Vec,9> sh{};std::array<float,64> distance{};unsigned back=0;std::uint64_t rays=0;Bounds dependencies;};
struct RTRequest {Vec position;float distance;unsigned rays,lightRays,bounces;std::uint32_t seed;unsigned lightOffset=0,totalLightRays=0;};
struct RTSceneUploads {std::uint64_t geometryBuilds=0,materialUploads=0;};
// A dedicated Vulkan ray-query device, owned exclusively by the GI worker.
// No graphics device, window, renderer pointers or Vulkan SDK runtime dependency.
class HardwareGI {
public:
    HardwareGI();~HardwareGI();
    void scene(const Snapshot&);
    RTProbe probe(Vec,float,unsigned,unsigned,unsigned,std::uint32_t);
    std::vector<RTProbe> probes(const std::vector<RTRequest>&);
    double probeGpuMs()const;
    RTSceneUploads sceneUploads()const;
    const std::string& device()const;
private:struct Impl;std::unique_ptr<Impl> impl_;
};
}
