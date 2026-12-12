#pragma once
#include "session/SessionStore.h"
#include <optional>
#include <string>
#include <vector>
namespace nc {
enum class ReflectionQuality { off, low, medium, high, ultra };
struct GraphicsCapabilities {
    std::string vendor,renderer,version,reason;
    int major=0,minor=0,maxTexture=0,maxUnits=0,maxDrawBuffers=0,maxUniformBlock=0;
    bool gl=false,rgba8=false,depth=false,floatSample=false,floatFilter=false,compute=false,timer=false;
    std::vector<std::string> extensions;
};
struct GraphicsPolicy {
    bool legacy=false;
    unsigned shadowSize=4096,dynamicLights=4;
    float farClip=256;
    ReflectionQuality reflections=ReflectionQuality::off;
};
const GraphicsPolicy& graphicsPolicy();
const GraphicsCapabilities& graphicsCapabilities();
void configureGraphics(GameSettings& settings,bool forceLegacy=false,
                       std::optional<ReflectionQuality> reflectionOverride=std::nullopt);
}
