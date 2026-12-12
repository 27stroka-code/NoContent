#include "color/Color.h"
#include "WorldTextureCapture.h"
#include "Scene.h"
#include "component/ModelComponent.h"
#include "component/Transform.h"
#include "texture/Texture.h"
#include "io/FileData.h"
#include "tiny_gltf.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <array>

namespace nc {
namespace {
struct Pixels {const unsigned char*bytes=nullptr;int width=0,height=0,channels=0;};
Pixels embedded(doriax::Scene&scene,doriax::Entity entity,const std::string&id){
    std::set<doriax::Entity> visited;
    while(entity!=NULL_ENTITY&&visited.insert(entity).second){
        if(auto*component=scene.findComponent<doriax::ModelComponent>(entity);component&&component->gltfModel){
            const auto&model=*component->gltfModel;
            // Guard the engine's image/sampler resource key against the actual
            // owning model. A runtime texture override must not use old glTF pixels.
            const auto path=std::filesystem::path(doriax::FileData::getSystemPath(component->filename)).lexically_normal().generic_string();
            for(const auto&texture:model.textures){
                if(id!=path+"|gltf-image|"+std::to_string(texture.source)+"|s"+std::to_string(texture.sampler))continue;
                if(texture.source<0||std::size_t(texture.source)>=model.images.size())return {};
                const auto&image=model.images[texture.source];
                if(image.bits!=8||image.width<1||image.height<1||image.component<1||image.component>4)return {};
                auto count=std::uint64_t(image.width)*image.height*image.component;
                if(count>image.image.size())return {};
                return {image.image.data(),image.width,image.height,image.component};
            }
        }
        auto*transform=scene.findComponent<doriax::Transform>(entity);if(!transform)break;entity=transform->parent;
    }
    return {};
}
}
std::shared_ptr<const gi::Texture> WorldTextureCapture::read(doriax::Scene&scene,doriax::Entity entity,doriax::Texture&t,bool srgb){
    if(t.empty())return {};
    const auto id=t.getId(),path=t.getPath();
    const auto key=std::string(srgb?"color:":"data:")+std::to_string(id.size())+":"+id+":"+path;
    if(!touched_.insert(key).second){auto found=cache_.find(key);return found==cache_.end()?nullptr:found->second;}
    Pixels pixels;doriax::TextureData loaded;
    if(t.hasData()&&t.getData().getData()){
        auto&data=t.getData();pixels={static_cast<const unsigned char*>(data.getData()),data.getWidth(),data.getHeight(),data.getChannels()};
    }
    if(!pixels.bytes){
        pixels=embedded(scene,entity,id);
        if(pixels.bytes){
            // Loaded GLB images are immutable and the engine ID identifies
            // the packed file, image and sampler. Keep decoding file and
            // memory overrides separately so edits still reach transport.
            const auto found=embedded_.find(key);
            if(found!=embedded_.end()&&found->second==pixels.bytes){
                const auto previous=cache_.find(key);
                if(previous!=cache_.end())return previous->second;
            }
            embedded_[key]=pixels.bytes;
        }else embedded_.erase(key);
    }else embedded_.erase(key);
    if(!pixels.bytes&&!path.empty()){
        // Read the current file, including external edits. The per-capture touched
        // set ensures one read per shared resource, not one per furniture instance.
        std::error_code error;
        const auto file=doriax::FileData::getSystemPath(path);
        if(std::filesystem::is_regular_file(file,error)){
            const auto modified=std::filesystem::last_write_time(file,error);if(error){cache_.erase(key);files_.erase(key);return {};}
            const auto size=std::filesystem::file_size(file,error);if(error){cache_.erase(key);files_.erase(key);return {};}
            auto stamp=files_.find(key);auto old=cache_.find(key);
            if(stamp!=files_.end()&&old!=cache_.end()&&stamp->second.modified==modified&&stamp->second.size==size)return old->second;
            if(loaded.loadTextureFromFile(path.c_str())){pixels={static_cast<const unsigned char*>(loaded.getData()),loaded.getWidth(),loaded.getHeight(),loaded.getChannels()};files_[key]={modified,size};}
        }
    }
    if(!pixels.bytes||pixels.width<1||pixels.height<1||pixels.channels<1||pixels.channels>4){cache_.erase(key);return {};}
    auto next=std::make_shared<gi::Texture>();next->width=std::min(128,pixels.width);next->height=std::min(128,pixels.height);
    next->linear.reserve(std::size_t(next->width)*next->height);
    // Colour textures use the shared IEC sRGB transfer. A 256-entry table
    // without hundreds of thousands of pow calls at every scene capture.
    static const auto linear=[](){std::array<float,256> values{};for(unsigned i=0;i<256;++i)values[i]=float(color::decodeSRGB(i/255.));return values;}();
    auto decode=[srgb](unsigned char byte){return srgb?linear[byte]:byte/255.f;};
    for(int y=0;y<next->height;++y)for(int x=0;x<next->width;++x){
        gi::Vec average{};
        for(int by=0;by<4;++by)for(int bx=0;bx<4;++bx){
            int sx=std::min(pixels.width-1,int((x+(bx+.5f)/4)*pixels.width/next->width));
            int sy=std::min(pixels.height-1,int((y+(by+.5f)/4)*pixels.height/next->height));
            auto*p=pixels.bytes+(std::size_t(sy)*pixels.width+sx)*pixels.channels;
            average=average+gi::Vec{decode(p[0]),decode(p[pixels.channels<3?0:1]),decode(p[pixels.channels<3?0:2])};
        }
        next->linear.push_back(average/16);
    }
    auto old=cache_.find(key);
    if(old!=cache_.end()&&old->second->width==next->width&&old->second->height==next->height&&
        std::equal(next->linear.begin(),next->linear.end(),old->second->linear.begin(),[](gi::Vec a,gi::Vec b){return a.x==b.x&&a.y==b.y&&a.z==b.z;}))return old->second;
    cache_[key]=next;return next;
}
void WorldTextureCapture::end(){
    for(auto at=cache_.begin();at!=cache_.end();)if(!touched_.count(at->first))at=cache_.erase(at);else ++at;
    for(auto at=files_.begin();at!=files_.end();)if(!touched_.count(at->first)||!cache_.count(at->first))at=files_.erase(at);else ++at;
    for(auto at=embedded_.begin();at!=embedded_.end();)if(!cache_.count(at->first))at=embedded_.erase(at);else ++at;
}
}
