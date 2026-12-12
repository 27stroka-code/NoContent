#pragma once
#include <cstddef>

namespace nc::metrics {
// All geometry, physics and distances use metres. A chunk is a horizontal column.
inline constexpr double metresPerUnit = 1.0;
inline constexpr double blockSide = 1.0;
inline constexpr double chunkSide = 16.0;
// Keep the existing room/player origin: chunk (0,0) occupies [-8,8) in X/Z.
inline constexpr double chunkOrigin = -chunkSide * 0.5;
inline constexpr double roomWidth = chunkSide;
inline constexpr double roomDepth = chunkSide;
inline constexpr double roomHeight = 5.0;
inline constexpr double playerTopHeight = 1.8;
// The new avatar has a 30 cm inverted pyramid head; the eye is at its centre.
inline constexpr double standingEyeHeight = playerTopHeight - 0.15;
inline constexpr double crouchedEyeHeight = standingEyeHeight - 0.8;
inline constexpr float maxLookPitch = 1.5707963267948966f; // +/-90 degrees, shared with saves.
inline constexpr int defaultRenderRadiusChunks = 4;
inline constexpr int maxRenderRadiusChunks = 32;
inline constexpr std::size_t maxSessionEntities = 2048;
// Keep space in Doriax's body pool for the player, room and world region colliders.
inline constexpr std::size_t maxSessionPhysicsBodies = 384;
}
