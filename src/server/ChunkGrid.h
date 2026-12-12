#pragma once
#include "WorldMetrics.h"
#include "Spawn.h"
#include <cmath>
#include <initializer_list>
#include <stdexcept>

namespace nc {
struct ChunkCoord { int x = 0, z = 0; };
struct ChunkRange { ChunkCoord minimum, maximum; };

inline ChunkCoord chunkAt(Position p) {
    // Validate before double-to-int conversion; camera bob may exceed World's ±1000 bounds.
    for (double value : {p.x, p.z})
        if (!std::isfinite(value) || std::abs(value) > 1000000)
            throw std::invalid_argument("invalid_chunk_position");
    return {static_cast<int>(std::floor((p.x - metrics::chunkOrigin) / metrics::chunkSide)),
        static_cast<int>(std::floor((p.z - metrics::chunkOrigin) / metrics::chunkSide))};
}
inline ChunkRange chunksOverlapping(Position minimum, Position maximum) {
    if (minimum.x > maximum.x || minimum.z > maximum.z)
        throw std::invalid_argument("invalid_chunk_bounds");
    // Include both chunks at an exact touching boundary: conservative render culling.
    return {chunkAt(minimum), chunkAt(maximum)};
}
class ChunkGrid {
public:
    explicit ChunkGrid(int radius = metrics::defaultRenderRadiusChunks) { setRadius(radius); }
    void setRadius(int radius) {
        if (radius < 0 || radius > metrics::maxRenderRadiusChunks)
            throw std::invalid_argument("invalid_render_radius");
        radius_ = radius;
    }
    int radius() const { return radius_; }
    bool visible(ChunkRange range, ChunkCoord camera) const {
        return range.minimum.x <= camera.x + radius_ && range.maximum.x >= camera.x - radius_
            && range.minimum.z <= camera.z + radius_ && range.maximum.z >= camera.z - radius_;
    }
    double farClip() const {
        // Include the furthest corner of the square of chunks, even at a chunk edge.
        return (radius_ + 1) * metrics::chunkSide * std::sqrt(2.0) + metrics::roomHeight * 2;
    }
private:
    int radius_ = metrics::defaultRenderRadiusChunks;
};
}
