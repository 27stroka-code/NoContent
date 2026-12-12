#pragma once
#include "Types.h"
#include "server/PrefabRegistry.h"
#include <set>
namespace nc::physics {
inline std::vector<Position> fracturePolygon(const ColliderPart &part, Position offset) {
    std::vector<Position> result;
    for (const auto &p : part.polygon)
        result.push_back(add(p, offset));
    return result;
}
inline bool fractureOverlap(const std::vector<Position> &a, const std::vector<Position> &b) {
    for (const auto *polygon : {&a, &b})
        for (std::size_t i = 0; i < polygon->size(); ++i) {
            const auto edge = sub((*polygon)[(i + 1) % polygon->size()], (*polygon)[i]);
            Position axis{-edge.y, edge.x, 0};
            double al = 1e30, ah = -1e30, bl = 1e30, bh = -1e30;
            for (auto p : a) {
                const auto d = dot(p, axis);
                al = std::min(al, d);
                ah = std::max(ah, d);
            }
            for (auto p : b) {
                const auto d = dot(p, axis);
                bl = std::min(bl, d);
                bh = std::max(bh, d);
            }
            if (std::min(ah, bh) - std::max(al, bl) < 1e-7 * std::max(1., length(axis)))
                return false;
        }
    return true;
}
inline const char *validatePreparedFracture(const PrefabRegistry &registry, const Prefab &source,
                                            const PhysicsModelParameters &parameters,
                                            const std::string &owner) {
    if (source.fracture.size() < 4 || source.fracture.size() > 48)
        return "prepared_fracture_missing";
    const auto &box = source.physics.colliders.front();
    const auto zones = unsigned(number(parameters, "cells_x") * number(parameters, "cells_y"));
    const auto fraction = number(parameters, "spall_depth_fraction");
    const bool spall = number(parameters, "spall_threshold") > 0;
    std::vector<std::vector<Position>> polygons;
    double volume = 0;
    bool anchored = false;
    for (std::size_t i = 0; i < source.fracture.size(); ++i) {
        const auto &piece = source.fracture[i];
        if (piece.zone >= zones || !validPosition(piece.position))
            return "invalid_fracture_zone";
        const auto *fixed = registry.find(piece.fixed);
        const auto *detached = registry.find(piece.detached);
        if (!fixed || !detached || fixed->physics.motion != BodyMotion::staticBody ||
            detached->physics.motion != BodyMotion::dynamic || fixed->physics.colliders.size() != 1 ||
            detached->physics.colliders.size() != 1)
            return "invalid_fracture_prefab";
        const auto &shape = fixed->physics.colliders.front();
        if (shape.shape != ColliderShape::convexPrism || length(shape.offset) > .00001 ||
            std::abs(shape.size.z - box.size.z) > 1e-6)
            return "invalid_fracture_prism";
        for (const auto &recipe : std::vector<std::pair<std::string, std::pair<BodyMotion, double>>>{
                 {piece.fixed, {BodyMotion::staticBody, box.size.z}},
                 {piece.detached, {BodyMotion::dynamic, box.size.z}},
                 {spall ? piece.backing : piece.fixed,
                  {BodyMotion::staticBody, spall ? box.size.z * (1 - fraction) : box.size.z}},
                 {spall ? piece.surface : piece.detached,
                  {BodyMotion::dynamic, spall ? box.size.z * fraction : box.size.z}}}) {
            const auto *prefab = registry.find(recipe.first);
            if (recipe.first.rfind(owner + ".", 0) != 0 || !prefab ||
                prefab->physics.motion != recipe.second.first || prefab->physics.colliders.size() != 1)
                return "invalid_fracture_prefab";
            const auto &other = prefab->physics.colliders.front();
            if (other.shape != ColliderShape::convexPrism ||
                std::abs(other.size.z - recipe.second.second) > 1e-6 ||
                other.polygon.size() != shape.polygon.size() || length(other.offset) > .00001)
                return "fragment_geometry_mismatch";
            for (std::size_t j = 0; j < shape.polygon.size(); ++j)
                if (length(sub(shape.polygon[j], other.polygon[j])) > 1e-6)
                    return "fragment_geometry_mismatch";
        }
        auto polygon = fracturePolygon(shape, piece.position);
        for (auto p : polygon)
            if (std::abs(p.x - box.offset.x) > box.size.x * .5 + 1e-6 ||
                std::abs(p.y - box.offset.y) > box.size.y * .5 + 1e-6 ||
                std::abs(piece.position.z - box.offset.z) > 1e-6)
                return "fragment_outside_panel";
        for (const auto &prior : polygons)
            if (fractureOverlap(polygon, prior))
                return "overlapping_fracture_pieces";
        polygons.push_back(std::move(polygon));
        volume += colliderVolume(shape);
        anchored |= piece.anchored;
        for (auto n : piece.neighbors)
            if (n >= source.fracture.size() || n == i)
                return "invalid_fracture_neighbor";
    }
    if (!anchored || std::abs(volume - source.physics.volume) > std::max(1e-6, source.physics.volume * 1e-5))
        return "fracture_volume_mismatch";
    for (std::size_t i = 0; i < source.fracture.size(); ++i)
        for (auto n : source.fracture[i].neighbors) {
            const auto &reverse = source.fracture[n].neighbors;
            if (std::find(reverse.begin(), reverse.end(), unsigned(i)) == reverse.end())
                return "asymmetric_fracture_neighbor";
        }
    std::set<unsigned> claimed;
    for (const auto &group : source.fractureGroups) {
        const auto *prefab = registry.find(group.detached);
        if (group.members.size() < 2 || group.members.size() > 10 || !validPosition(group.position) ||
            group.detached.rfind(owner + ".", 0) != 0 || !prefab || !prefab->physics.isDynamic() ||
            prefab->physics.colliders.size() != group.members.size())
            return "invalid_fracture_group";
        // Colliders use the same member order as the authored group.
        for (std::size_t i = 0; i < group.members.size(); ++i) {
            const auto member = group.members[i];
            if (member >= source.fracture.size() || !claimed.insert(member).second)
                return "invalid_fracture_group_member";
            const auto &piece = source.fracture[member];
            const auto &original = registry.find(piece.detached)->physics.colliders.front();
            const auto &compound = prefab->physics.colliders[i];
            if (original.shape != compound.shape || length(sub(original.size, compound.size)) > 1e-6 ||
                length(sub(add(group.position, compound.offset), piece.position)) > 1e-6 ||
                compound.polygon.size() != original.polygon.size())
                return "fracture_group_geometry_mismatch";
            for (std::size_t vertex = 0; vertex < compound.polygon.size(); ++vertex)
                if (length(sub(compound.polygon[vertex], original.polygon[vertex])) > 1e-6)
                    return "fracture_group_geometry_mismatch";
        }
        std::vector<unsigned> frontier{group.members.front()};
        std::set<unsigned> visited{frontier.front()};
        for (std::size_t i = 0; i < frontier.size(); ++i)
            for (auto neighbor : source.fracture[frontier[i]].neighbors)
                if (std::find(group.members.begin(), group.members.end(), neighbor) != group.members.end() &&
                    visited.insert(neighbor).second)
                    frontier.push_back(neighbor);
        if (frontier.size() != group.members.size())
            return "disconnected_fracture_group";
    }
    return nullptr;
}
} // namespace nc::physics
