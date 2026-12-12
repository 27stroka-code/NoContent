#include "PhysicsJson.h"
#include "physics/EventSchema.h"
#include <stdexcept>
namespace nc {
namespace {
using J = nlohmann::json;
void need(bool v) {
    if (!v)
        throw std::runtime_error("invalid_physics_snapshot");
}
J vector(Position p) { return J::array({p.x, p.y, p.z}); }
Position vector(const J &j, bool coordinate = true) {
    need(j.is_array() && j.size() == 3);
    Position p{j[0].get<double>(), j[1].get<double>(), j[2].get<double>()};
    need(coordinate ? validPosition(p) : physics::finiteVector(p));
    return p;
}
J parameters(const physics::PhysicsModelParameters &p) {
    J j = J::object();
    for (const auto &v : p)
        std::visit([&](const auto &x) { j[v.first] = x; }, v.second);
    return j;
}
physics::PhysicsModelParameters parameters(const J &j) {
    need(j.is_object() && j.size() <= 48);
    physics::PhysicsModelParameters p;
    for (auto i = j.begin(); i != j.end(); ++i) {
        need(i.key().size() <= 48);
        if (i->is_boolean())
            p[i.key()] = i->get<bool>();
        else if (i->is_number()) {
            double v = i->get<double>();
            need(std::isfinite(v));
            p[i.key()] = v;
        } else {
            need(i->is_string() && i->get_ref<const std::string &>().size() <= 128);
            p[i.key()] = i->get<std::string>();
        }
    }
    return p;
}
J numbers(const std::map<std::string, double> &p) { return J(p); }
std::map<std::string, double> numbers(const J &j, std::size_t limit = 64) {
    need(j.is_object() && j.size() <= limit);
    auto p = j.get<std::map<std::string, double>>();
    for (const auto &v : p)
        need(v.first.size() <= 64 && std::isfinite(v.second));
    return p;
}
void rotation(const std::array<double, 4> &q) {
    double n = 0;
    for (auto v : q) {
        need(std::isfinite(v));
        n += v * v;
    }
    need(std::abs(n - 1) < .01);
}
namespace sheet = physics::sheet;
J point(sheet::Point p) { return {p.x, p.y}; }
sheet::Point point(const J &j) {
    need(j.is_array() && j.size() == 2 && j[0].is_number_integer() && j[1].is_number_integer());
    const auto x = j[0].get<std::int64_t>(), y = j[1].get<std::int64_t>();
    need(x >= -sheet::coordinateLimit && x <= sheet::coordinateLimit &&
         y >= -sheet::coordinateLimit && y <= sheet::coordinateLimit);
    return {int(x), int(y)};
}
J segment(sheet::Segment s) { return {point(s.from), point(s.to)}; }
sheet::Segment segment(const J &j) {
    need(j.is_array() && j.size() == 2);
    sheet::Segment s{point(j[0]), point(j[1])};
    need(!(s.from == s.to));
    return s;
}
} // namespace
J sheetGeometryJson(const physics::sheet::Geometry &s) {
    J rings = J::array();
    for (const auto &outline : s.contours) {
        J ring = J::array();
        for (auto p : outline) ring.push_back(point(p));
        rings.push_back(std::move(ring));
    }
    return {{"version", 1}, {"contours", std::move(rings)}, {"thickness", s.thickness}, {"density", s.density},
        {"parent", s.parent}, {"revision", s.revision}, {"detached", s.dynamic}, {"anchor", point(s.anchor)}};
}
physics::sheet::Geometry sheetGeometryRead(const J &j) {
    need(j.at("version") == 1 && j.at("contours").is_array() && j.at("contours").size() <= 32);
    const auto rev = j.at("revision").get<std::int64_t>();
    need(rev > 0 && rev < 1000000000);
    physics::sheet::Geometry shape{{}, j.at("thickness"), j.at("density"), j.at("parent"),
                                    unsigned(rev), j.at("detached"), point(j.at("anchor"))};
    std::size_t count = 0;
    for (const auto &outline : j.at("contours")) {
        need(outline.is_array() && outline.size() <= sheet::vertexLimit - count);
        count += outline.size();
        sheet::Path ring;
        for (const auto &p : outline) ring.push_back(point(p));
        shape.contours.push_back(std::move(ring));
    }
    need(sheet::valid(shape) && shape.parent > 0);
    return shape;
}
nlohmann::json physicsSaveJson(const physics::Save &s) {
    J j = {
        {"experimental_version", 0}, {"models", J::array()}, {"joints", J::array()}, {"debris", J::array()}};
    for (const auto &m : s.models)
        j["models"].push_back({{"owner", m.owner},
                               {"entity", m.entity},
                               {"model", m.model},
                               {"parameters", parameters(m.parameters)},
                               {"state", numbers(m.state.values)},
                               {"zones", m.state.zones}});
    for (const auto &joint : s.joints) {
        const auto &d = joint.description;
        j["joints"].push_back({{"owner", joint.owner},
                               {"kind", d.kind},
                               {"a", d.a},
                               {"b", d.b},
                               {"anchor_a", vector(d.anchorA)},
                               {"anchor_b", vector(d.anchorB)},
                               {"axis", vector(d.axis)},
                               {"automatic", d.automatic},
                               {"minimum", d.minimum},
                               {"maximum", d.maximum},
                               {"frequency", d.frequency},
                               {"damping", d.damping},
                               {"motor", d.motor},
                               {"motor_speed", d.motorSpeed},
                               {"motor_force", d.motorForce},
                               {"break_force", d.breakForce},
                               {"break_torque", d.breakTorque},{"break_motion_fraction",d.breakMotionFraction}});
        if (d.structural) {
            auto &section = j["joints"].back()["structural"];
            section = {{"material", d.structural->material}, {"area_m2", d.structural->area}};
            if (d.structural->fatigueCyclesAtLimit > 0) {
                section["fatigue_cycles_at_limit"] = d.structural->fatigueCyclesAtLimit;
                section["fatigue"] = {{"damage", joint.fatigue.damage}, {"peak", joint.fatigue.peak},
                                      {"direction", joint.fatigue.direction}};
            }
        }
        if (d.flexure) {
            auto &section = j["joints"].back()["flexure"];
            section = {{"material", d.flexure->material}, {"radius_m", d.flexure->radius},
                       {"plastic_rate_rad_s", d.flexure->plasticRate}, {"plastic_limit_rad", d.flexure->plasticLimit}};
            if (d.flexureFrame) {
                const auto &f = *d.flexureFrame;
                section["frame"] = {{"anchor_a", vector(f.anchorA)}, {"anchor_b", vector(f.anchorB)},
                                    {"axis", vector(f.axis)}, {"inverse_rest", f.inverseRest}, {"plastic_travel", f.plasticTravel}};
            }
        }
    }
    if (!s.circuit.empty()) {
        j["circuit"] = J::array();
        for (const auto &[pair, b] : s.circuit)
            j["circuit"].push_back({{"a", pair.first}, {"b", pair.second}, {"resistance", b.resistance},
                {"emf", b.emf}, {"heat_body", b.heatBody}, {"enabled", b.enabled}, {"requires_joint", b.requiresJoint}});
    }
    if (!s.fluidVolumes.empty()) {
        j["fluid_volumes"] = J::array();
        for (const auto &[id, v] : s.fluidVolumes)
            j["fluid_volumes"].push_back({{"entity", id}, {"min", vector(v.minimum)}, {"max", vector(v.maximum)},
                {"flow", vector(v.flow)}, {"density", v.density}, {"drag", v.drag},
                {"temperature", v.temperature}, {"cooling", v.cooling}});
    }
    if (!s.thermalBodies.empty()) {
        j["thermal_bodies"] = J::array();
        for (const auto &[id, t] : s.thermalBodies)
            j["thermal_bodies"].push_back({id, t.kelvin, t.specificHeat, t.softenStart, t.softenEnd, t.minimumStrength});
    }
    if (!s.thermalLinks.empty()) {
        j["thermal_links"] = J::array();
        for (const auto &[pair, k] : s.thermalLinks)
            j["thermal_links"].push_back({pair.first, pair.second, k});
    }
    for (const auto &d : s.debris)
        j["debris"].push_back({{"entity", d.first}, {"remaining", d.second}});
    j["contact_releases"] = J::array();
    for (const auto &r : s.contactReleases) if(!r.pending.empty()&&!r.members.empty()&&r.remaining>0)
        j["contact_releases"].push_back({{"members", r.members},
                                         {"pending", r.pending},
                                         {"origin", vector(r.origin)},
                                         {"normal", vector(r.normal)},
                                         {"half_depth", r.halfDepth},
                                         {"remaining", r.remaining}});
    if (!s.sheetCuts.empty() || !s.deferredSheets.empty()) {
        auto &cutting = j["sheet_cutting"];
        cutting = {{"version", 1}, {"strokes", J::array()}, {"deferred", J::array()}};
        for (const auto &[id, cut] : s.sheetCuts) {
            J through = J::array(), partial = J::array();
            for (auto s : cut.through) through.push_back(segment(s));
            for (const auto &p : cut.partial) partial.push_back({segment(p.segment), p.depth});
            cutting["strokes"].push_back({{"target", id}, {"owner", cut.owner},
                {"drive", {cut.drive.work, cut.drive.force, cut.drive.power, cut.drive.kerf}},
                {"heel", vector(cut.last.heel)}, {"tip", vector(cut.last.tip)}, {"remaining", cut.remaining},
                {"through", std::move(through)}, {"partial", std::move(partial)}});
        }
        for (const auto &p : s.deferredSheets)
            cutting["deferred"].push_back({{"shape", sheetGeometryJson(p.geometry)}, {"prefab", p.prefab},
                {"owner", p.owner}, {"material", p.material}, {"position", vector(p.position)}, {"rotation", p.rotation}});
    }
    return j;
}
physics::Save physicsSaveRead(const J &j) {
    need(j.is_object() && j.at("experimental_version") == 0 && j.at("models").is_array() &&
         j.at("models").size() <= 256 && j.at("joints").is_array() && j.at("joints").size() <= 128);
    physics::Save s;
    for (const auto &item : j.at("models")) {
        physics::PhysicsModelInstance m;
        m.owner = item.at("owner").get<std::string>();
        m.entity = item.at("entity");
        m.model = item.at("model");
        need(validId(m.owner) && m.entity > 0 && materials::validId(m.model));
        m.parameters = parameters(item.at("parameters"));
        m.state.values = numbers(item.at("state"));
        m.state.zones = item.at("zones").get<std::vector<double>>();
        need(m.state.zones.size() <= 64);
        for (auto v : m.state.zones)
            need(std::isfinite(v) && v >= 0 && v <= 1);
        s.models.push_back(std::move(m));
    }
    for (const auto &item : j.at("joints")) {
        physics::JointInstance joint;
        joint.owner = item.at("owner");
        need(validId(joint.owner));
        auto &d = joint.description;
        d.kind = item.at("kind");
        d.a = item.at("a");
        d.b = item.at("b");
        d.anchorA = vector(item.at("anchor_a"));
        d.anchorB = vector(item.at("anchor_b"));
        d.axis = vector(item.at("axis"));
        d.automatic = item.at("automatic");
        d.minimum = item.at("minimum");
        d.maximum = item.at("maximum");
        d.frequency = item.at("frequency");
        d.damping = item.at("damping");
        d.motor = item.at("motor");
        d.motorSpeed = item.at("motor_speed");
        d.motorForce = item.at("motor_force");
        d.breakForce = item.at("break_force");
        d.breakTorque = item.at("break_torque");
        d.breakMotionFraction = item.value("break_motion_fraction",0.);
        need(std::isfinite(d.breakMotionFraction)&&d.breakMotionFraction>=0&&d.breakMotionFraction<=1);
        for (double n : {d.minimum, d.maximum, d.frequency, d.damping, d.motorSpeed, d.motorForce,
                         d.breakForce, d.breakTorque})
            need(std::isfinite(n));
        if (item.contains("structural")) {
            const auto &section = item.at("structural");
            need(section.is_object() && section.at("area_m2").is_number());
            d.structural = physics::StructuralSection{section.at("material").get<std::string>(),
                                                       section.at("area_m2").get<double>()};
            d.structural->fatigueCyclesAtLimit = section.value("fatigue_cycles_at_limit", 0.);
            need(d.structural->valid() && (d.kind == "distance" || d.kind == "spring"));
            if (section.contains("fatigue")) {
                const auto &fatigue = section.at("fatigue");
                need(d.structural->fatigueCyclesAtLimit > 0 && fatigue.at("direction").is_number_integer());
                const auto direction = fatigue.at("direction");
                need(direction == -1 || direction == 0 || direction == 1);
                joint.fatigue = {fatigue.at("damage").get<double>(), fatigue.at("peak").get<double>(), direction.get<int>()};
                need(joint.fatigue.valid());
            }
        }
        if (item.contains("flexure")) {
            const auto &section = item.at("flexure");
            d.flexure = physics::FlexureSection{section.at("material").get<std::string>(), section.at("radius_m").get<double>(),
                                                section.at("plastic_rate_rad_s").get<double>(), section.at("plastic_limit_rad").get<double>()};
            need(d.kind == "fixed" && !d.structural && d.flexure->valid());
            if (section.contains("frame")) {
                const auto &frame = section.at("frame");
                d.flexureFrame = physics::FlexureFrame{vector(frame.at("anchor_a")), vector(frame.at("anchor_b")),
                    vector(frame.at("axis"), false), frame.at("inverse_rest").get<std::array<double, 4>>(),
                    frame.at("plastic_travel").get<double>()};
                need(d.flexureFrame->valid(d.flexure->plasticLimit));
            }
        }
        need(d.a > 0 && d.b > 0);
        s.joints.push_back(std::move(joint));
    }
    if (j.contains("circuit")) {
        const auto &branches = j.at("circuit");
        need(branches.is_array() && branches.size() <= 64);
        for (const auto &entry : branches) {
            need(entry.at("a").is_number_integer() && entry.at("b").is_number_integer() &&
                 entry.at("heat_body").is_number_integer() && entry.at("enabled").is_boolean() &&
                 entry.at("requires_joint").is_boolean());
            const auto a = entry.at("a").get<EntityId>(), b = entry.at("b").get<EntityId>();
            physics::CircuitBranch branch{entry.at("resistance"), entry.at("emf"), entry.at("heat_body"),
                                          entry.at("enabled"), entry.at("requires_joint")};
            need(a > 0 && a < b && branch.valid() && s.circuit.emplace(physics::BodyPair{a, b}, branch).second);
        }
    }
    if (j.contains("fluid_volumes")) {
        const auto &volumes = j.at("fluid_volumes");
        need(volumes.is_array() && volumes.size() <= 16);
        for (const auto &entry : volumes) {
            need(entry.at("entity").is_number_integer());
            const auto id = entry.at("entity").get<EntityId>();
            physics::FluidVolume v{vector(entry.at("min")), vector(entry.at("max")), vector(entry.at("flow"), false),
                entry.at("density"), entry.at("drag"), entry.at("temperature"), entry.at("cooling")};
            need(id > 0 && v.valid() && s.fluidVolumes.emplace(id, v).second);
        }
    }
    if (j.contains("thermal_bodies")) {
        const auto &bodies = j.at("thermal_bodies");
        need(bodies.is_array() && bodies.size() <= 64);
        for (const auto &entry : bodies) {
            need(entry.is_array() && entry.size() == 6 && entry[0].is_number_integer());
            const auto id = entry[0].get<EntityId>();
            physics::ThermalBody body{entry[1], entry[2], entry[3], entry[4], entry[5]};
            need(id > 0 && body.valid() && s.thermalBodies.emplace(id, body).second);
        }
    }
    if (j.contains("thermal_links")) {
        const auto &links = j.at("thermal_links");
        need(links.is_array() && links.size() <= 128);
        for (const auto &entry : links) {
            need(entry.is_array() && entry.size() == 3 && entry[0].is_number_integer() && entry[1].is_number_integer());
            const auto a = entry[0].get<EntityId>(), b = entry[1].get<EntityId>();
            const auto k = entry[2].get<double>();
            need(a < b && s.thermalBodies.count(a) && s.thermalBodies.count(b) && k > 0 && k <= 1e8 &&
                 s.thermalLinks.emplace(physics::BodyPair{a, b}, k).second);
        }
    }
    if (j.contains("debris")) {
        need(j.at("debris").is_array() && j.at("debris").size() <= 64);
        for (const auto &d : j.at("debris")) {
            EntityId id = d.at("entity");
            double life = d.at("remaining");
            need(id > 0 && std::isfinite(life) && life > 0 && life <= 120);
            s.debris[id] = life;
        }
    }
    if (j.contains("contact_releases")) {
        need(j["contact_releases"].is_array() && j["contact_releases"].size() <= 64);
        for (const auto &item : j["contact_releases"]) {
            physics::Save::ContactRelease r;
            need(item["members"].is_array() && item["members"].size() <= 64 && item["pending"].is_array() &&
                 item["pending"].size() <= 64);
            r.members = item["members"].get<std::vector<EntityId>>();
            r.pending = item["pending"].get<std::vector<EntityId>>();
            std::set<EntityId> unique(r.members.begin(), r.members.end()),
                pending(r.pending.begin(), r.pending.end());
            need(!unique.empty() && !unique.count(0) && unique.size() == r.members.size() &&
                 !pending.empty() && pending.size() == r.pending.size());
            for (auto id : pending)
                need(unique.count(id) != 0);
            r.origin = vector(item["origin"]);
            r.normal = vector(item["normal"], false);
            r.halfDepth = item["half_depth"];
            r.remaining = item["remaining"];
            need(std::abs(physics::length(r.normal) - 1) < 1e-6 && std::isfinite(r.halfDepth) &&
                 r.halfDepth > 0 && r.halfDepth <= 10 && std::isfinite(r.remaining) && r.remaining > 0 &&
                 r.remaining <= 1);
            s.contactReleases.push_back(std::move(r));
        }
    }
    if (j.contains("sheet_cutting")) {
        const auto &cutting = j.at("sheet_cutting");
        need(cutting.at("version") == 1);
        const auto &strokes = cutting.at("strokes"), &deferred = cutting.at("deferred");
        need(strokes.is_array() && strokes.size() <= 64 && deferred.is_array() && deferred.size() <= 48);
        for (const auto &row : strokes) {
            sheet::Session cut;
            cut.target = row.at("target"); cut.owner = row.at("owner");
            const auto d = row.at("drive").get<std::array<double, 4>>();
            cut.drive = {d[0], d[1], d[2], d[3]};
            cut.last = {vector(row.at("heel")), vector(row.at("tip"))};
            cut.remaining = row.at("remaining");
            need(cut.target > 0 && validId(cut.owner) && cut.drive.valid() &&
                cut.remaining >= 0 && cut.remaining <= cut.drive.work);
            const auto &through = row.at("through"), &partial = row.at("partial");
            need(through.is_array() && through.size() <= sheet::strokeLimit &&
                 partial.is_array() && partial.size() <= sheet::strokeLimit);
            for (const auto &q : through) cut.through.push_back(segment(q));
            for (const auto &q : partial) {
                need(q.is_array() && q.size() == 2);
                const double depth = q[1];
                need(depth > 0 && depth < 1);
                cut.partial.push_back({segment(q[0]), depth});
            }
            need(s.sheetCuts.emplace(cut.target, std::move(cut)).second);
        }
        for (const auto &row : deferred) {
            sheet::Deferred piece{sheetGeometryRead(row.at("shape")), row.at("prefab"), row.at("owner"),
                row.at("material"), vector(row.at("position")), row.at("rotation").get<std::array<double, 4>>()};
            rotation(piece.rotation);
            need(piece.geometry.dynamic && validId(piece.prefab, true) && validId(piece.owner) &&
                 piece.prefab.rfind(piece.owner + ".", 0) == 0 && materials::validId(piece.material));
            s.deferredSheets.push_back(std::move(piece));
        }
    }
    return s;
}
J physicsFrameJson(const physics::ReplicationFrame &f) {
    J j = {{"experimental_version", 0},  {"tick", f.tick},       {"time", f.time},
           {"origin", vector(f.origin)}, {"bodies", J::array()}, {"events", J::array()}};
    for (const auto &b : f.bodies)
        j["bodies"].push_back({{"id", b.id},
                               {"position", vector(b.position)},
                               {"velocity", vector(b.velocity)},
                               {"angular_velocity", vector(b.angularVelocity)},
                               {"rotation", b.rotation},
                               {"material", b.material},
                               {"prefab", b.prefab},
                               {"sleeping", b.sleeping},
                               {"damage", b.damage}});
    for (const auto &e : f.events) {
        j["events"].push_back({{"event_version", physics::eventSchemaVersion},
                               {"presentation_seed", physics::presentationSeed(e.sequence)},
                               {"sequence", e.sequence},
                               {"tick", e.tick},
                               {"entity", e.entity},
                               {"other", e.other},
                               {"model", e.model},
                               {"kind", e.kind},
                               {"source", e.source},
                               {"point", vector(e.point)},
                               {"normal", vector(e.normal)},
                               {"values", numbers(e.values)}});
        auto &event = j["events"].back();
        if (!e.material.empty()) event["material"] = e.material;
        if (!e.otherMaterial.empty()) event["other_material"] = e.otherMaterial;
    }
    return j;
}
physics::ReplicationFrame physicsFrameRead(const J &j) {
    need(j.at("experimental_version") == 0 && j.at("bodies").is_array() && j.at("bodies").size() <= 64 &&
         j.at("events").is_array() && j.at("events").size() <= 128);
    physics::ReplicationFrame f;
    need(j.at("tick").is_number_unsigned() ||
         (j.at("tick").is_number_integer() && j.at("tick").get<std::int64_t>() >= 0));
    f.tick = j.at("tick");
    f.origin = vector(j.at("origin"), false);
    f.time = j.at("time");
    need(std::isfinite(f.time) && f.time >= 0);
    std::set<EntityId> ids;
    for (const auto &item : j.at("bodies")) {
        physics::ReplicaBody b;
        b.id = item.at("id");
        need(b.id > 0 && ids.insert(b.id).second);
        b.position = vector(item.at("position"));
        b.velocity = vector(item.at("velocity"), false);
        b.angularVelocity = vector(item.at("angular_velocity"), false);
        b.rotation = item.at("rotation").get<std::array<double, 4>>();
        rotation(b.rotation);
        b.prefab = item.at("prefab");
        need(validId(b.prefab, true));
        b.material = item.at("material");
        need(b.material.empty() || materials::validId(b.material));
        b.sleeping = item.at("sleeping");
        b.damage = item.at("damage").get<std::vector<double>>();
        need(b.damage.size() <= 64);
        for (auto v : b.damage)
            need(std::isfinite(v) && v >= 0 && v <= 1);
        f.bodies.push_back(std::move(b));
    }
    for (const auto &item : j.at("events")) {
        physics::InteractionResult e;
        e.sequence = item.at("sequence");
        if (item.contains("event_version") || item.contains("presentation_seed")) {
            need(item.at("event_version").is_number_integer() && item.at("event_version") == physics::eventSchemaVersion);
            need(item.at("presentation_seed").is_number_integer() && item.at("presentation_seed") == physics::presentationSeed(e.sequence));
        }
        e.tick = item.at("tick");
        e.entity = item.at("entity");
        e.other = item.at("other");
        e.model = item.at("model");
        e.kind = item.at("kind");
        e.source = item.at("source");
        need(e.source == "server" && e.kind.size() <= 64);
        e.point = vector(item.at("point"));
        e.normal = vector(item.at("normal"));
        // A damage event can include its material model metrics and the entire energy ledger.
        e.values = numbers(item.at("values"), 96);
        e.material = item.value("material", std::string{});
        e.otherMaterial = item.value("other_material", std::string{});
        need((e.material.empty() || materials::validId(e.material)) &&
             (e.otherMaterial.empty() || materials::validId(e.otherMaterial)));
        f.events.push_back(std::move(e));
    }
    return f;
}
} // namespace nc
