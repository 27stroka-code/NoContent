#pragma once

#include "server/PrefabRegistry.h"
#include <array>
#include <optional>

namespace nc::physics::sheet {

// All saved 2D coordinates are in 0.1 mm cells in the sheet's local frame.
struct Point {
    int x = 0, y = 0;
    bool operator==(const Point &b) const { return x == b.x && y == b.y; }
    bool operator<(const Point &b) const { return x != b.x ? x < b.x : y < b.y; }
};
using Path = std::vector<Point>;
using Contours = std::vector<Path>;
inline constexpr int unitsPerMetre = 10000, coordinateLimit = 160000;
inline constexpr unsigned vertexLimit = 384, strokeLimit = 384, componentLimit = 16;

struct Segment { Point from, to; };
struct Pose { Position heel, tip; };
struct Trace { Segment segment; double localSpeed = 0; };
struct Work {
    double separation = 0, shear = 0, friction = 0, indentation = 0;
    double total() const { return separation + shear + friction + indentation; }
};
struct Material {
    double separation = 0, shear = 0, compression = 0, friction = 0;
    double grainRadians = 0, crossGrain = 1;
    bool valid() const;
};
struct Drive {
    double work = 0, force = 0, power = 0, kerf = 0;
    bool valid() const;
};
struct Geometry {
    Contours contours; // CCW outer ring followed by CW holes.
    double thickness = 0, density = 0;
    EntityId parent = 0;
    unsigned revision = 1;
    bool dynamic = false;
    Point anchor;
};
struct Split {
    std::vector<Contours> components; // Canonical component order.
    double discardedArea = 0;
};
struct Session {
    EntityId target = 0;
    std::string owner;
    Drive drive;
    Pose last;
    double remaining = 0;
    std::vector<Segment> through;
    struct Partial { Segment segment; double depth = 0; };
    std::vector<Partial> partial;
};
struct Deferred {
    Geometry geometry;
    std::string prefab, owner, material;
    Position position;
    std::array<double, 4> rotation{1, 0, 0, 0};
};

Position metres(Point p);
double area(const Contours &);
Geometry rectangle(double width, double height, double thickness, double density);
bool valid(const Geometry &);
bool contains(const Contours &, Point);
std::vector<Trace> sweep(Pose before, Pose after, double dt);
std::vector<Trace> clipTrace(const Contours &, const Trace &);
double length(const Segment &);
Work requiredWork(const Material &, const Segment &, double thickness, double kerf);
std::optional<Split> subtract(const Contours &, const std::vector<Segment> &, double kerf);
std::optional<PhysicsProperties> extrude(const Geometry &, PhysicsProperties base);

} // namespace nc::physics::sheet
