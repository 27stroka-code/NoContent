#pragma once
#include "ModFileSystem.h"
#include "materials/MaterialTypes.h"
#include <array>
#include <map>
#include <memory>
#include <string>

namespace nc {
// Existing surface descriptors use the common visual contract (opaque by default).
bool materialResourcePath(const std::string&,const char* prefix);
std::shared_ptr<const SurfaceMaterial> readSurfaceMaterial(const ModFileSystem&,const std::string&);
std::string shaderFingerprint(const std::vector<std::uint8_t>&);
}
