#include "SheetCut.h"
#include "physics/Types.h"
#include <clipper2/clipper.h>
#include <algorithm>
#include <cmath>

namespace nc::physics::sheet {
namespace {
namespace polygon = Clipper2Lib;

Point point(Position p) {
    return {int(std::lround(p.x * unitsPerMetre)), int(std::lround(p.y * unitsPerMetre))};
}
polygon::Path64 path(const Path &source) {
    polygon::Path64 result;
    for (Point p : source) result.emplace_back(p.x, p.y);
    return result;
}
polygon::Paths64 paths(const Contours &source) {
    polygon::Paths64 result;
    for (const auto &ring : source) result.push_back(path(ring));
    return result;
}
Path canonical(const polygon::Path64 &source) {
    Path result;
    for (const auto &p : source) result.push_back({int(p.x), int(p.y)});
    if (!result.empty()) std::rotate(result.begin(), std::min_element(result.begin(), result.end()), result.end());
    return result;
}
bool bounded(const Contours &contours) {
    if (contours.empty() || contours.size() > 32) return false;
    std::size_t count = 0;
    for (const auto &ring : contours) {
        if (ring.size() < 3) return false;
        count += ring.size();
        for (Point p : ring)
            if (p.x < -coordinateLimit || p.x > coordinateLimit || p.y < -coordinateLimit || p.y > coordinateLimit)
                return false;
        for (std::size_t i = 0; i < ring.size(); ++i)
            if (ring[i] == ring[(i + 1) % ring.size()]) return false;
    }
    return count <= vertexLimit;
}
void collect(const polygon::PolyPath64 &node, std::vector<Contours> &out) {
    if (!node.Polygon().empty() && !node.IsHole()) {
        Contours component{canonical(node.Polygon())};
        for (const auto &child : node) component.push_back(canonical(child->Polygon()));
        std::sort(component.begin() + 1, component.end());
        out.push_back(std::move(component));
    }
    for (const auto &child : node) collect(*child, out);
}
struct Sample { Position position, velocity; };
void crossing(const std::array<Sample, 3> &triangle, std::vector<Trace> &traces) {
    // A coplanar triangle does not describe a penetrating edge.
    if (std::all_of(triangle.begin(), triangle.end(), [](const Sample &a) { return a.position.z == 0; })) return;
    std::vector<Sample> hits;
    for (unsigned i = 0; i < 3; ++i) {
        const auto &a = triangle[i], &b = triangle[(i + 1) % 3];
        if (a.position.z == 0) hits.push_back(a);
        if ((a.position.z < 0 && b.position.z > 0) || (a.position.z > 0 && b.position.z < 0)) {
            const auto u = a.position.z / (a.position.z - b.position.z);
            hits.push_back({add(a.position, mul(sub(b.position, a.position), u)),
                            add(a.velocity, mul(sub(b.velocity, a.velocity), u))});
        }
    }
    if (hits.size() != 2) return;
    const Segment segment{point(hits[0].position), point(hits[1].position)};
    if (segment.from == segment.to) return;
    const auto velocity = mul(add(hits[0].velocity, hits[1].velocity), .5);
    traces.push_back({segment, physics::length(velocity)});
}
} // namespace

Position metres(Point p) { return {double(p.x) / unitsPerMetre, double(p.y) / unitsPerMetre, 0}; }
double area(const Contours &contours) { return polygon::Area(paths(contours)) / (unitsPerMetre * unitsPerMetre); }
double length(const Segment &segment) { return physics::length(sub(metres(segment.to), metres(segment.from))); }

Geometry rectangle(double width, double height, double thickness, double density) {
    const auto p = point({width / 2, height / 2, 0});
    return {{{{-p.x, -p.y}, {p.x, -p.y}, {p.x, p.y}, {-p.x, p.y}}}, thickness, density, 0, 1, false, {-p.x, 0}};
}
bool valid(const Geometry &g) {
    if (!(g.thickness >= .002 && g.thickness <= .25 && g.density >= .01 && g.density <= 50000 &&
          g.revision > 0 && g.parent >= 0 && bounded(g.contours))) return false;
    double filled = 0;
    for (std::size_t i = 0; i < g.contours.size(); ++i) {
        const auto a = polygon::Area(path(g.contours[i]));
        if ((i == 0 && a <= 0) || (i != 0 && a >= 0)) return false;
        filled += a;
    }
    return filled > 0;
}
bool contains(const Contours &contours, Point p) {
    const polygon::Point64 query(p.x, p.y);
    if (contours.empty() || polygon::PointInPolygon(query, path(contours[0])) == polygon::PointInPolygonResult::IsOutside)
        return false;
    for (std::size_t i = 1; i < contours.size(); ++i)
        if (polygon::PointInPolygon(query, path(contours[i])) != polygon::PointInPolygonResult::IsOutside) return false;
    return true;
}
std::vector<Trace> sweep(Pose before, Pose after, double dt) {
    std::vector<Trace> traces;
    if (!(dt > 0 && dt <= .05)) return traces;
    for (auto p : {before.heel, before.tip, after.heel, after.tip})
        if (!(std::abs(p.x) <= 16 && std::abs(p.y) <= 16 && std::abs(p.z) <= 16)) return traces;
    const auto heel = mul(sub(after.heel, before.heel), 1 / dt);
    const auto tip = mul(sub(after.tip, before.tip), 1 / dt);
    const Sample a{before.heel, heel}, b{before.tip, tip}, c{after.tip, tip}, d{after.heel, heel};
    crossing({a, b, c}, traces);
    crossing({a, c, d}, traces);
    // Rays crossing the shared diagonal are emitted in travel order from the old edge.
    if (traces.size() == 2) {
        auto &first = traces[0].segment;
        auto &second = traces[1].segment;
        if (first.from == second.from || first.from == second.to) std::swap(first.from, first.to);
        if (first.to == second.to) std::swap(second.from, second.to);
        if (first.from == second.from && first.to == second.to) traces.pop_back();
    }
    return traces;
}
std::vector<Trace> clipTrace(const Contours &contours, const Trace &trace) {
    polygon::Clipper64 clip;
    const auto &s = trace.segment;
    clip.AddOpenSubject({{{s.from.x, s.from.y}, {s.to.x, s.to.y}}});
    clip.AddClip(paths(contours));
    polygon::Paths64 unused, open;
    if (!clip.Execute(polygon::ClipType::Intersection, polygon::FillRule::NonZero, unused, open)) return {};
    std::vector<Trace> result;
    const auto origin = metres(s.from);
    const auto delta = sub(metres(s.to), origin);
    const auto order = [&](Point p) { return dot(sub(metres(p), origin), delta); };
    for (const auto &piece : open) {
        if (piece.size() < 2) continue;
        const auto &a = piece.front(), &b = piece.back();
        Segment segment{{int(a.x), int(a.y)}, {int(b.x), int(b.y)}};
        if (order(segment.from) > order(segment.to)) std::swap(segment.from, segment.to);
        if (!(segment.from == segment.to)) result.push_back({segment, trace.localSpeed});
    }
    std::sort(result.begin(), result.end(), [&](const Trace &a, const Trace &b) {
        return order(a.segment.from) < order(b.segment.from);
    });
    return result;
}

bool Material::valid() const {
    return separation > 0 && separation <= 1e6 && shear > 0 && shear <= 1e10 &&
           compression >= 0 && compression <= 1e10 && friction >= 0 && friction <= 1 &&
           std::isfinite(grainRadians) && crossGrain >= .1 && crossGrain <= 10;
}
bool Drive::valid() const {
    return work > 0 && work <= 1e6 && force > 0 && force <= 1e6 && power > 0 && power <= 1e7 &&
           kerf >= .0005 && kerf <= .08;
}
Work requiredWork(const Material &m, const Segment &s, double thickness, double kerf) {
    const auto position = sub(metres(s.to), metres(s.from));
    const double distance = physics::length(position);
    if (distance == 0) return {};
    const auto angle = std::atan2(position.y, position.x) - m.grainRadians;
    const auto cross = std::sin(angle);
    const auto orientation = 1 + (m.crossGrain - 1) * cross * cross;
    const auto cutArea = distance * thickness;
    // Effective process zones. Gc is per unit extension area (both fracture faces).
    return {m.separation * cutArea * orientation,
            m.shear * kerf * cutArea * orientation,
            m.friction * m.shear * kerf * cutArea,
            m.compression * .1 * kerf * cutArea};
}
std::optional<Split> subtract(const Contours &original, const std::vector<Segment> &stroke, double kerf) {
    if (!bounded(original) || stroke.empty() || stroke.size() > strokeLimit ||
        !(kerf >= .0005 && kerf <= .08)) return {};
    polygon::Paths64 runs;
    for (const auto &s : stroke) {
        if (s.from == s.to) continue;
        const polygon::Point64 a(s.from.x, s.from.y), b(s.to.x, s.to.y);
        if (!runs.empty() && runs.back().back() == a) runs.back().push_back(b);
        else if (!runs.empty() && runs.back().back() == b) runs.back().push_back(a);
        else runs.push_back({a, b});
    }
    polygon::ClipperOffset offset(2, 3);
    for (auto &run : runs) {
        const bool closed = run.size() > 3 && run.front() == run.back();
        if (closed) run.pop_back();
        // A 0.5 mm simplification avoids tiny sliver prisms at neighbouring sample joins.
        run = polygon::SimplifyPath(run, 5, closed);
        offset.AddPath(run, polygon::JoinType::Round,
                       closed ? polygon::EndType::Joined : polygon::EndType::Round);
    }
    polygon::Paths64 ribbon;
    offset.Execute(kerf * unitsPerMetre / 2, ribbon);
    polygon::Clipper64 clip;
    clip.AddSubject(paths(original));
    clip.AddClip(ribbon);
    polygon::PolyTree64 tree;
    if (!clip.Execute(polygon::ClipType::Difference, polygon::FillRule::NonZero, tree)) return {};
    Split result;
    collect(tree, result.components);
    if (result.components.size() > componentLimit) return {};
    double remaining = 0;
    for (const auto &component : result.components) {
        if (!bounded(component)) return {};
        remaining += area(component);
    }
    std::sort(result.components.begin(), result.components.end());
    result.discardedArea = std::max(0., area(original) - remaining);
    return result;
}
std::optional<PhysicsProperties> extrude(const Geometry &g, PhysicsProperties properties) {
    if (!valid(g)) return {};
    polygon::Paths64 triangles;
    if (polygon::Triangulate(paths(g.contours), triangles, false) != polygon::TriangulateResult::success ||
        triangles.empty() || triangles.size() > vertexLimit * 2) return {};
    properties.colliders.clear();
    properties.motion = g.dynamic ? BodyMotion::dynamic : BodyMotion::staticBody;
    properties.volume = 0;
    for (const auto &triangle : triangles) {
        if (triangle.size() != 3 || std::abs(polygon::Area(triangle)) < 2) return {};
        auto ring = canonical(triangle);
        if (polygon::Area(triangle) < 0) std::swap(ring[1], ring[2]);
        const auto centre = mul(add(metres(ring[0]), add(metres(ring[1]), metres(ring[2]))), 1. / 3);
        ColliderPart prism{ColliderShape::convexPrism, centre, {0, 0, g.thickness}, {}};
        for (auto p : ring) {
            const auto delta = sub(metres(p), centre);
            prism.polygon.push_back(delta);
            prism.size.x = std::max(prism.size.x, 2 * std::abs(delta.x));
            prism.size.y = std::max(prism.size.y, 2 * std::abs(delta.y));
        }
        properties.volume += colliderVolume(prism);
        properties.colliders.push_back(std::move(prism));
    }
    if (std::abs(properties.volume - area(g.contours) * g.thickness) > 1e-8) return {};
    properties.density = g.density;
    properties.mass = g.density * properties.volume;
    if (!(properties.mass >= .001 && properties.mass <= 1e5)) return {};
    return properties;
}
} // namespace nc::physics::sheet
