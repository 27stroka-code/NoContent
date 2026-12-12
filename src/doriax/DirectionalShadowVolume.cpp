#include "DirectionalShadowVolume.h"
#include "ShadowBridge.h"
#include <map>
#include <algorithm>
#include <limits>
#include <stdexcept>
#include <cmath>

namespace nc {
namespace {
std::map<doriax::Scene*,std::map<doriax::Entity,DirectionalShadowVolume*>> volumes;
}
DirectionalShadowVolume::DirectionalShadowVolume(doriax::Scene&s,doriax::Entity light,doriax::Vector3 lo,doriax::Vector3 hi)
    :scene_(s),light_(light),min_(lo),max_(hi){
    if(!(lo.x<hi.x&&lo.y<hi.y&&lo.z<hi.z))throw std::invalid_argument("Invalid directional shadow bounds");
    volumes[&s][light]=this;
    shadow::bridge::project=[](doriax::Scene* scene,doriax::LightComponent& component){
        auto it=volumes.find(scene);if(it==volumes.end())return false;
        for(auto& entry:it->second)if(&scene->getComponent<doriax::LightComponent>(entry.first)==&component)return entry.second->apply(component);
        return false;
    };
}
DirectionalShadowVolume::~DirectionalShadowVolume(){
    auto it=volumes.find(&scene_);if(it!=volumes.end()){it->second.erase(light_);if(it->second.empty())volumes.erase(it);}
}
void DirectionalShadowVolume::follow(doriax::Vector3 focus,float radius){
    if(followRadius_!=radius)fitted_=false;
    focus_=focus;followRadius_=radius;
}
bool DirectionalShadowVolume::apply(doriax::LightComponent& light){
    using namespace doriax;
    if(light.type!=LightType::DIRECTIONAL||!light.shadows||light.numShadowCascades!=1)return false;
    const auto d=light.worldDirection.normalized();if(d.length()<.5f)return false;
    if(followRadius_>0){
        // Constant light-space extents; quantize translation to texels, never
        // refit to view angle/FOV/jitter. The near field follows a vertical world.
        const Vector3 up=std::abs(d.y)>.99f?Vector3(0,0,1):Vector3(0,1,0);
        const auto rotation=Matrix4::lookAtMatrix(Vector3::ZERO,d,up);
        const auto p=rotation*Vector4(focus_.x,focus_.y,focus_.z,1);
        const float texel=2*followRadius_/float(std::max(1u,light.mapResolution));
        const float cx=std::floor(p.x/texel+.5f)*texel,cy=std::floor(p.y/texel+.5f)*texel;
        const float cz=std::floor(p.z/texel+.5f)*texel;
        view_=rotation;
        // Orthographic projection permits negative near: view origin remains
        // world zero, preserving a stable sample grid even at 2300 metres.
        projection_=Matrix4::orthoMatrix(cx-followRadius_,cx+followRadius_,cy-followRadius_,cy+followRadius_,-cz-followRadius_*3,-cz+followRadius_*3);
    }else
    if(!fitted_||(d-direction_).length()>.000001f){
        const auto center=(min_+max_)*.5f;
        const auto eye=center-d*((max_-min_).length()*.5f+2.f);
        const Vector3 up=std::abs(d.y)>.99f?Vector3(0,0,1):Vector3(0,1,0);
        view_=Matrix4::lookAtMatrix(eye,center,up);
        Vector3 lo(std::numeric_limits<float>::max()),hi(std::numeric_limits<float>::lowest());
        for(float x:{min_.x,max_.x})for(float y:{min_.y,max_.y})for(float z:{min_.z,max_.z}){
            const auto p=view_*Vector4(x,y,z,1);
            lo.x=std::min(lo.x,p.x);lo.y=std::min(lo.y,p.y);lo.z=std::min(lo.z,p.z);
            hi.x=std::max(hi.x,p.x);hi.y=std::max(hi.y,p.y);hi.z=std::max(hi.z,p.z);
        }
        constexpr float pad=.5f;
        projection_=Matrix4::orthoMatrix(lo.x-pad,hi.x+pad,lo.y-pad,hi.y+pad,std::max(.05f,-hi.z-pad),-lo.z+pad);
        direction_=d;fitted_=true;
    }
    auto& camera=light.cameras[0];camera.lightViewMatrix=view_;camera.lightProjectionMatrix=projection_;
    camera.lightViewProjectionMatrix=projection_*view_;
    // Single volume has no camera-depth split. All receivers in the fixed
    // projection are eligible even when looking down/up from above the room.
    camera.nearFar={0,std::numeric_limits<float>::max()};return true;
}
}
