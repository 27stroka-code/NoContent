#pragma once
#include "materials/MaterialTypes.h"
#include "json.hpp"
namespace nc {
nlohmann::json materialInstanceJson(const materials::Instance&);
materials::Instance materialInstanceRead(const nlohmann::json&);
}
