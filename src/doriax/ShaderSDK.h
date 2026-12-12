#pragma once
#include "mods/ModRegistry.h"
#include <memory>
namespace doriax { class Mesh; }
namespace nc {
// Adapter over Doriax's existing shader builder; no second GPU/shader manager.
class ShaderSDK {
public:
    explicit ShaderSDK(const ModRegistry&);
    ~ShaderSDK();
    void apply(doriax::Mesh&,const std::string& prefab) const;
    void applySurfaceShader(doriax::Mesh&,const SurfaceMaterial&,std::shared_ptr<const ModFileSystem>);
private:
    struct State;
    std::shared_ptr<State> state_;
};
}
