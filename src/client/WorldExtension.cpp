#include "WorldExtension.h"
#include <cmath>
#include <algorithm>
namespace nc {
bool validRegion(const StaticRegion& r){
    if(!validId(r.id)||r.instances.size()>768||r.boxes.size()>256||r.triangles.size()>512)return false;
    if(r.surface){
        const auto& s=*r.surface;
        if(!r.instances.empty()||s.columns<2||s.rows<2||s.columns>17||s.rows>17||
           s.heights.size()!=s.columns*s.rows||!std::isfinite(s.step)||s.step<.5||s.step>16||
           s.step*(std::max(s.columns,s.rows)-1)>64||!std::isfinite(s.repeat)||s.repeat<.25||s.repeat>128||
           !std::isfinite(s.scatterDensity)||s.scatterDensity<0||s.scatterDensity>10||
           !std::isfinite(s.scatterBladeDepth)||s.scatterBladeDepth<0||s.scatterBladeDepth>.04||
           !std::isfinite(s.groundCoverDensity)||s.groundCoverDensity<0||s.groundCoverDensity>1||
           (s.groundCoverDensity>0&&s.texture.empty())||
           (s.scatterDensity>0&&(s.scatterTexture.empty()||s.step*s.step*(s.columns-1)*(s.rows-1)>256))||
           (s.texture.empty()&&s.scatterDensity==0&&!s.collision))return false;
        // A solid blade uses four vertices. With shadows, one blade per tuft
        // uses the separate caster mesh, and both meshes fit 16-bit indices.
        if(s.scatterBladeDepth>0&&!s.scatterShadows){
            const auto tufts=std::round(s.scatterDensity*s.step*s.step*(s.columns-1)*(s.rows-1));
            if(tufts>65535/(7*4))return false;
        }
        if(s.scatterFalloff){
            const auto& f=*s.scatterFalloff;
            if(s.scatterDensity<=0||!validPosition(f.focus)||!std::isfinite(f.transition)||
               f.transition<.25||f.transition>16||f.bands.empty()||f.bands.size()>6)return false;
            double previousRadius=-f.transition,previousFraction=1;
            for(const auto& band:f.bands){
                if(!std::isfinite(band.radius)||!std::isfinite(band.fraction)||band.radius>256||
                   band.radius-previousRadius<=f.transition*2||band.fraction<0||
                   band.fraction>previousFraction)return false;
                previousRadius=band.radius;previousFraction=band.fraction;
            }
        }
        if(!validPosition(s.origin)||
           !validPosition({s.origin.x+s.step*(s.columns-1),s.origin.y,s.origin.z+s.step*(s.rows-1)}))return false;
        for(auto h:s.heights)if(!validPosition({s.origin.x,s.origin.y+h,s.origin.z}))return false;
    }
    for(const auto& i:r.instances){if(!validId(i.prefab,true)||!validPosition(i.position)||!std::isfinite(i.scale)||i.scale<.1||i.scale>4)return false;for(auto s:{i.axisScale.x,i.axisScale.y,i.axisScale.z})if(!std::isfinite(s)||s<.01||s>64)return false;double length=0;for(auto q:i.rotation){if(!std::isfinite(q))return false;length+=q*q;}if(std::abs(length-1)>.01)return false;}
    for(const auto& b:r.boxes)if(b.shape!=ColliderShape::box||!validPosition(b.offset)||!std::isfinite(b.size.x)||!std::isfinite(b.size.y)||!std::isfinite(b.size.z)||b.size.x<.02||b.size.y<.02||b.size.z<.02||b.size.x>64||b.size.y>64||b.size.z>64)return false;
    for(const auto& t:r.triangles){
        for(const auto& p:t)if(!validPosition(p))return false;
        const Position a{t[1].x-t[0].x,t[1].y-t[0].y,t[1].z-t[0].z},b{t[2].x-t[0].x,t[2].y-t[0].y,t[2].z-t[0].z};
        const Position cross{a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
        if(cross.x*cross.x+cross.y*cross.y+cross.z*cross.z<1e-12)return false;
        for(int axis=0;axis<3;++axis){const auto value=[&](const Position& p){return axis==0?p.x:axis==1?p.y:p.z;};
            if(std::max({value(t[0]),value(t[1]),value(t[2])})-std::min({value(t[0]),value(t[1]),value(t[2])})>64)return false;}
    }
    return true;
}
bool validEnvironment(const WorldEnvironment& e){
    if (e.sunFillMinimum) {
        const double minimum=*e.sunFillMinimum;
        if (!e.sky || !std::isfinite(minimum) || minimum<0 || minimum>1) return false;
    }
    if(!std::isfinite(e.viewDistance)||e.viewDistance<0||e.viewDistance>4096||(e.viewDistance>0&&e.viewDistance<16)||
       !std::isfinite(e.shadowFollowRadius)||e.shadowFollowRadius<0||e.shadowFollowRadius>256||
       (e.shadowFollowRadius>0&&(!e.sky||e.shadowFollowRadius<16)))return false;
    for(auto axis:{e.coordinateOrigin.x,e.coordinateOrigin.y,e.coordinateOrigin.z})
        if(!std::isfinite(axis)||std::abs(axis)>1e8)return false;
    if(e.worldGI){
        if(!e.replaceRoom||!validPosition(e.giMin)||!validPosition(e.giMax))return false;
        for(const auto size:{e.giMax.x-e.giMin.x,e.giMax.y-e.giMin.y,e.giMax.z-e.giMin.z})
            if(!std::isfinite(size)||size<1||size>256)return false;
    }
    return (!e.clouds||e.sky)&&(!e.sky||e.replaceRoom)&&e.sunPreset>=0&&e.sunPreset<=2&&std::isfinite(e.fogStart)&&std::isfinite(e.fogEnd)&&std::isfinite(e.ambient)&&e.fogStart>=0&&e.fogEnd>e.fogStart&&e.fogEnd<=std::max(128.,e.viewDistance)&&e.ambient>=0&&e.ambient<=1&&std::isfinite(e.fogColor.x)&&std::isfinite(e.fogColor.y)&&std::isfinite(e.fogColor.z)&&e.fogColor.x>=0&&e.fogColor.x<=1&&e.fogColor.y>=0&&e.fogColor.y<=1&&e.fogColor.z>=0&&e.fogColor.z<=1;}
}
