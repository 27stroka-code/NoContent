#include "WorldView.h"
#include "platform/GraphicsCapabilities.h"
#include "texture/TextureData.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <cstdint>

namespace nc {
namespace {
float smooth(float t){
    t=std::clamp(t,0.f,1.f);
    return t*t*(3-2*t);
}
float noise(float x,float z){
    const int i=int(std::floor(x)),j=int(std::floor(z));
    auto value=[](int a,int b){
        std::uint32_t h=std::uint32_t(a)*0x9e3779b1u+std::uint32_t(b)*0x85ebca77u;
        h^=h>>16;h*=0x7feb352du;h^=h>>15;h*=0x846ca68bu;h^=h>>16;
        return (h>>8)*(1.f/16777216.f);
    };
    const float u=smooth(x-i),v=smooth(z-j);
    const float a=value(i,j)*(1-u)+value(i+1,j)*u;
    const float b=value(i,j+1)*(1-u)+value(i+1,j+1)*u;
    return a*(1-v)+b*v;
}
float cloudField(float x,float z){
    float result=0,weight=.53f;
    for(int octave=0;octave<6;++octave){
        result+=weight*noise(x,z);
        const float next=x*1.72f-z*1.11f+.83f;
        z=x*1.11f+z*1.72f+1.62f;x=next;
        weight*=.49f;
    }
    return result;
}
doriax::Vector3 layeredClouds(doriax::Vector3 sky,doriax::Vector3 ray,doriax::Vector3 sun){
    if(ray.y<=.055f)return sky;
    const float x=2.65f*ray.x/(ray.y+.15f)+7.61f,z=2.65f*ray.z/(ray.y+.15f)+3.94f;
    const float warp=cloudField(x*.66f-4,z*.66f);
    const float density=cloudField(x+warp*.95f,z-warp*.62f);
    const float opacity=smooth((density-.49f)/.095f)*smooth((ray.y-.055f)/.155f);
    const float inset=cloudField(x+warp*.95f+sun.x*.15f,z-warp*.62f+sun.z*.15f);
    const float shading=smooth((inset-.49f)/.25f);
    const doriax::Vector3 white{1.f-shading*.14f,.997f-shading*.118f,.981f-shading*.088f};
    return sky*(1-opacity)+white*opacity;
}
}
void WorldView::createOutdoorSky(int sunPreset){
    // Immutable per-session lighting. Directions point FROM the sun into the world.
    const int preset=sunPreset>=0?sunPreset:roomOptions_.sunPreset<0?1:roomOptions_.sunPreset;
    constexpr float rad=3.14159265f/180.f;
    const float elevation=std::array<float,3>{12,75,25}.at(preset)*rad;
    const float azimuth=std::array<float,3>{65,145,245}.at(preset)*rad;
    const doriax::Vector3 sun{std::cos(elevation)*std::cos(azimuth),std::sin(elevation),std::cos(elevation)*std::sin(azimuth)};
    const bool cloudy=!environmentOwner_.empty()&&environment_.clouds;
    const bool projectedClouds=cloudy&&!graphicsPolicy().legacy;
    // Light::setColor converts sRGB to linear. Strong orange values here used
    // to remove most blue energy and turn neutral concrete brown.
    const auto sunlight=cloudy?doriax::Vector3(1.f,.985f,.95f):preset==1?doriax::Vector3(1,.995f,.98f):preset==0?doriax::Vector3(1,.96f,.91f):doriax::Vector3(1,.975f,.935f);
    const auto halo=preset==1?doriax::Vector3(1,.98f,.92f):doriax::Vector3(1,.88f,.69f);
    if(preset==2)scene_.setBackgroundColor(.64f,.56f,.66f);
    else scene_.setBackgroundColor(.38f,.64f,.89f);
    scene_.setGlobalIllumination(.45f,{.90f,.95f,1.f});
    ceilingLight_=std::make_unique<doriax::Light>(&scene_);
    ceilingLight_->setType(doriax::LightType::DIRECTIONAL);
    ceilingLight_->setDirection(-sun);ceilingLight_->setColor(sunlight);
    ceilingLight_->setIntensity(preset==1?3.2f:2.8f);
    profileBaseSunColor_=ceilingLight_->getComponent<doriax::LightComponent>().color;profileBaseSunIntensity_=ceilingLight_->getIntensity();captureLightingBaseline();
    ceilingLight_->setShadows(true);
    ceilingLight_->setNumCascades(1);
    ceilingLight_->setShadowMapSize(graphicsPolicy().shadowSize);
    ceilingLight_->setAutomaticShadowCamera(false);
    ceilingLight_->setShadowCameraNearFar(.05f,std::min(160.f,std::max({roomHalfWidth*2,roomHalfDepth*2,roomHeight*2,40.f})));
    ceilingLight_->setBias(.0005f);
    ceilingLight_->getComponent<doriax::LightComponent>().shadowNormalBias=1.f;
    // Stable receiver and caster footprint, independent of camera/FOV/TAA jitter.
    // Include air above the room for jumping/thrown objects.
    sunShadow_=std::make_unique<DirectionalShadowVolume>(scene_,ceilingLight_->getEntity(),
        doriax::Vector3(-roomHalfWidth-.3f,-.3f,-roomHalfDepth-.3f),
        doriax::Vector3(roomHalfWidth+.3f,roomHeight+16.f,roomHalfDepth+.3f));
    if(!graphicsPolicy().legacy)sunShafts_=std::make_unique<SunShafts>(scene_,ceilingLight_->getEntity(),
        doriax::Vector3(-roomHalfWidth,-16,-roomHalfDepth),doriax::Vector3(roomHalfWidth,roomHeight+16,roomHalfDepth));
    if(sunShafts_)sunShafts_->setCloudProjection(projectedClouds);

    // Standard cubemap directions, evaluated continuously across all six faces.
    // Pixel storage outlives TextureData's borrowed pointers, including lazy upload.
    const int size=graphicsPolicy().legacy?128:512;
    std::array<doriax::TextureData,6> faces;
    for(int face=0;face<6;++face){
        auto& pixels=skyPixels_[face];pixels.resize(size*size*4);
        for(int y=0;y<size;++y)for(int x=0;x<size;++x){
            const float u=2.f*(x+.5f)/size-1,v=2.f*(y+.5f)/size-1;
            doriax::Vector3 direction;
            switch(face){
                case 0:direction={1,-v,-u};break;case 1:direction={-1,-v,u};break;
                case 2:direction={u,1,v};break;case 3:direction={u,-1,-v};break;
                case 4:direction={u,-v,1};break;default:direction={-u,-v,-1};break;
            }
            direction.normalize();
            // Transition from the horizon to 36% of the way to the zenith.
            const float gradient=std::clamp(std::asin(std::clamp(direction.y,0.f,1.f))/(.36f*1.570796327f),0.f,1.f);
            const float t=gradient*gradient*(3.f-2.f*gradient);
            doriax::Vector3 color=doriax::Vector3(.46f,.70f,.98f)*(1-t)+doriax::Vector3(.10f,.35f,.88f)*t;
            if(preset==2){
                // Warm western horizon and a cooler, softer upper sky. Colour
                // follows direction on the sphere, so there are no face seams.
                const float horizontal=std::sqrt(direction.x*direction.x+direction.z*direction.z);
                const float facing=horizontal>.0001f?std::clamp((direction.x*std::cos(azimuth)+direction.z*std::sin(azimuth))/horizontal*.5f+.5f,0.f,1.f):.5f;
                const float warmth=facing*facing;
                const auto horizon=doriax::Vector3(.46f,.60f,.83f)*(1-warmth)+doriax::Vector3(.98f,.70f,.50f)*warmth;
                color=horizon*(1-t)+doriax::Vector3(.20f,.32f,.70f)*t;
                if(direction.y<0){
                    const float below=std::clamp(-direction.y*2.f,0.f,1.f);
                    color=color*(1-below)+doriax::Vector3(.53f,.57f,.64f)*below;
                }
            }
            // The lower hemisphere remains a continuous, light blue sky
            // instead of a flat or grey underside on floating maps.
            const float below=std::clamp(-direction.y*1.8f,0.f,1.f);
            // A narrow feathered horizon separates the two sky hemispheres.
            const float edge=std::clamp((direction.y+.025f)/.05f,0.f,1.f);
            const float smoothEdge=edge*edge*(3.f-2.f*edge);
            const float lowerBlend=below*below*(3.f-2.f*below)*.7f+.3f*(1.f-smoothEdge);
            color=color*(1-lowerBlend)+doriax::Vector3(.64f,.83f,1.f)*lowerBlend;
            const float alignment=std::clamp(direction.dotProduct(sun),-1.f,1.f);
            const float glow=std::pow(std::max(0.f,alignment),96.f)*.28f;
            color=color+halo*glow;
            const float disc=std::clamp((alignment-std::cos(1.35f*rad))/(std::cos(.95f*rad)-std::cos(1.35f*rad)),0.f,1.f);
            color=color*(1-disc)+(preset==2?doriax::Vector3(1,.90f,.72f):doriax::Vector3(1,.98f,.87f))*disc;
            if(cloudy&&!projectedClouds)color=layeredClouds(color,direction,sun);
            const auto at=(y*size+x)*4;
            for(int c=0;c<3;++c)pixels[at+c]=static_cast<unsigned char>(std::clamp(c==0?color.x:c==1?color.y:color.z,0.f,1.f)*255+.5f);
            pixels[at+3]=255;
        }
        faces[face]=doriax::TextureData(size,size,unsigned(pixels.size()),doriax::ColorFormat::RGBA,4,pixels.data());
    }
    sky_=std::make_unique<doriax::SkyBox>(&scene_);
    // Texture::setCubeDatas takes front/back/left/right/up/down (not GL face order).
    auto& sky=sky_->getComponent<doriax::SkyComponent>();
    sky.texture.setCubeDatas("nc-static-sky-v8-"+std::to_string(preset)+"-"+std::to_string(size)+(cloudy&&!projectedClouds?"-clouds":""),faces[4],faces[5],faces[1],faces[0],faces[2],faces[3]);
    sky.needUpdateTexture=true;
    std::cout<<"[SKY] preset="<<preset<<" elevation="<<elevation/rad<<" azimuth="<<azimuth/rad<<" fixed=1\n";
}
}
