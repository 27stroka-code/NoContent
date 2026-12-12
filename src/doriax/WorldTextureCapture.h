#pragma once
#include "gi/WorldGI.h"
#include "Entity.h"
#include <map>
#include <set>
#include <filesystem>
namespace doriax {class Scene;class Texture;}
namespace nc {
// Main-thread owned CPU mip snapshots. Never reloads or modifies renderer textures.
class WorldTextureCapture {
public:
    void begin(){touched_.clear();}
    std::shared_ptr<const gi::Texture> read(doriax::Scene&,doriax::Entity,doriax::Texture&,bool srgb);
    void end();
private:
    std::map<std::string,std::shared_ptr<const gi::Texture>> cache_;
    std::set<std::string> touched_;
    struct FileStamp {std::filesystem::file_time_type modified;std::uintmax_t size;};
    std::map<std::string,FileStamp> files_;
    std::map<std::string,const unsigned char*> embedded_;
};
}
