#pragma once
#include "lighting/LightingProfile.h"
#include "json.hpp"
namespace nc {
nlohmann::json lightingJson(const lighting::LightingSave&);
lighting::LightingSave lightingRead(const nlohmann::json&);
}
