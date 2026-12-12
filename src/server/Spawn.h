#pragma once
#include <cstdint>
#include <string>

namespace nc {
using EntityId = std::int64_t; // Positive IDs fit Lua's signed integer exactly; zero is invalid.
struct Position { double x = 0, y = 0, z = 0; };
struct SpawnRequest { std::string prefabId; Position position; std::string owner; };
enum class SpawnError { none, unknownPrefab, unavailablePrefab, invalidPosition, worldLimit, idExhausted, physicsBodyLimit };
struct SpawnResult {
    EntityId id = 0;
    SpawnError error = SpawnError::none;
    explicit operator bool() const { return error == SpawnError::none; }
};
const char* errorName(SpawnError error);
bool validPosition(Position position);
}
