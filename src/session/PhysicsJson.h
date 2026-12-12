#pragma once
#include "physics/Server.h"
#include "json.hpp"
namespace nc {
nlohmann::json physicsSaveJson(const physics::Save &);
physics::Save physicsSaveRead(const nlohmann::json &);
nlohmann::json sheetGeometryJson(const physics::sheet::Geometry &);
physics::sheet::Geometry sheetGeometryRead(const nlohmann::json &);
nlohmann::json physicsFrameJson(const physics::ReplicationFrame &);
physics::ReplicationFrame physicsFrameRead(const nlohmann::json &);
} // namespace nc
