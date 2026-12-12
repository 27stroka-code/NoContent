#include "ModelRegistry.h"
namespace nc::physics {
namespace {
ParameterSpec num(double v, double lo, double hi, const char *units = "1") { return {v, lo, hi, units}; }
ParameterSpec str(const char *v) { return {std::string(v), 0, 0, "enum"}; }
ParameterSpec boolean(bool v) { return {v, 0, 0, "bool"}; }
double property(const BodySample &b, const char *k, double fallback = 0) {
    auto i = b.material.mechanics.find(k);
    return i == b.material.mechanics.end() ? fallback : i->second;
}
Position flow(const PhysicsModelParameters &p) {
    return {number(p, "flow_x"), number(p, "flow_y"), number(p, "flow_z")};
}
Position extent(const BodySample &b) {
    Position v{};
    for (const auto &part : b.physics.colliders) {
        v.x = std::max(v.x, std::abs(part.offset.x) + part.size.x * .5);
        v.y = std::max(v.y, std::abs(part.offset.y) + part.size.y * .5);
        v.z = std::max(v.z, std::abs(part.offset.z) + part.size.z * .5);
    }
    return mul(v, 2);
}
double area(const BodySample &b, Position direction) {
    const auto d = unrotate(b.rotation, normalized(direction));
    double result = 0;
    for (const auto &part : b.physics.colliders) {
        const auto s = part.size;
        constexpr double pi = 3.141592653589793;
        if (part.shape == ColliderShape::sphere)
            result += pi * s.x * s.x * .25;
        else if (part.shape == ColliderShape::cylinder)
            result += pi * s.x * s.x * .25 * std::abs(d.y) + s.x * s.y * std::hypot(d.x, d.z);
        else
            result += std::abs(d.x) * s.y * s.z + std::abs(d.y) * s.x * s.z + std::abs(d.z) * s.x * s.y;
    }
    return result;
}
class Builtin final : public IPhysicsModel {
    PhysicsModelDefinition d_;

  public:
    explicit Builtin(PhysicsModelDefinition d) : d_(std::move(d)) {}
    const PhysicsModelDefinition &definition() const override { return d_; }
    bool restore(const ModelState &saved, ModelState &state) const override {
        if (saved.zones.size() != state.zones.size() || saved.values.size() > 64)
            return false;
        for (double zone : saved.zones)
            if (!std::isfinite(zone) || zone < 0 || zone > 1)
                return false;
        for (const auto &value : saved.values)
            if (!std::isfinite(value.second))
                return false;
        state = saved;
        return true;
    }
    const char *initialize(const PhysicsInteractionContext &c, const PhysicsModelParameters &p,
                           ModelState &s) const override {
        if (d_.domain == "force" && c.body.motion != BodyMotion::dynamic)
            return "model_requires_dynamic_body";
        if (p.count("quality")) {
            auto q = text(p, "quality");
            if (q != "fast" && q != "standard" && q != "advanced")
                return "invalid_quality";
        }
        if (d_.id == "core:aerodynamic_lift") {
            const Position n{number(p, "normal_x"), number(p, "normal_y"), number(p, "normal_z")},
                chord{number(p, "chord_x"), number(p, "chord_y"), number(p, "chord_z")};
            if (length(n) < .5 || length(chord) < .5 || std::abs(dot(normalized(n), normalized(chord))) > .01)
                return "invalid_aero_surface_axes";
        }
        if (d_.domain == "damage") {
            const auto pattern = text(p, "fragment_pattern", "cell");
            if (pattern != "cell" && pattern != "edge_chips" && pattern != "prepared")
                return "unsupported_fragment_pattern";
            if (number(p, "spall_threshold") > 0 && pattern != "edge_chips" && pattern != "prepared")
                return "spall_requires_edge_chips";
            if (property(c.body, "young_modulus", number(p, "young_modulus")) <= 0 ||
                property(c.body, "tensile_strength", number(p, "tensile_strength")) <= 0 ||
                property(c.body, "compressive_strength", number(p, "compressive_strength")) <= 0 ||
                property(c.body, "fracture_energy", number(p, "fracture_energy")) <= 0)
                return "material_mechanics_required";
            if (d_.id == "core:brittle_fracture" &&
                (!c.body.material.breakable || (pattern!="prepared" && (text(p, "static_fragment").empty() ||
                 text(p, "dynamic_fragment").empty()))))
                return "breakable_material_and_fragments_required";
            if (d_.id == "core:brittle_fracture" &&
                (c.body.motion != BodyMotion::staticBody || text(p, "supports") == "free"))
                return "fracture_requires_supported_static_panel";
            const auto quality = text(p, "quality");
            if (quality != "fast" && quality != "standard" && quality != "advanced")
                return "invalid_quality";
            const auto support = text(p, "supports");
            if (support != "clamped" && support != "simply_supported" && support != "free")
                return "unsupported_support_model";
            if (c.body.physics.colliders.size() != 1 ||
                c.body.physics.colliders[0].shape != ColliderShape::box)
                return "damage_requires_box_panel";
            s.zones.resize(std::size_t(number(p, "cells_x")) * std::size_t(number(p, "cells_y")), 0);
        }
        return nullptr;
    }
    PhysicsInteractionResult evaluate(const PhysicsInteractionContext &c, const PhysicsModelParameters &p,
                                      ModelState &s) const override {
        PhysicsInteractionResult r;
        if (d_.domain == "adapter" || !d_.supported)
            return r;
        if (d_.domain == "force") {
            Position forceValue{};
            Position center = c.body.centerOfMass;
            const auto relative = sub(c.body.velocity, flow(p));
            const double speed = length(relative);
            if (d_.id == "core:buoyancy") {
                forceValue = mul(c.gravity, -number(p, "fluid_density") * c.submergedVolume);
                center = c.buoyancyCenter;
                s.values["submerged_volume"] = c.submergedVolume;
                s.values["force_newtons"] = length(forceValue);
            } else if (d_.id == "core:aerodynamic_lift") {
                const auto normal =
                    rotate(c.body.rotation,
                           normalized({number(p, "normal_x"), number(p, "normal_y"), number(p, "normal_z")}));
                auto lift =
                    normalized(sub(normal, mul(normalized(relative), dot(normal, normalized(relative)))));
                const auto chord =
                    rotate(c.body.rotation,
                           normalized({number(p, "chord_x"), number(p, "chord_y"), number(p, "chord_z")}));
                const double alpha = std::atan2(dot(relative, normal), std::abs(dot(relative, chord)) + 1e-9);
                double cl = number(p, "lift_coefficient");
                if (flag(p, "linear_polar"))
                    cl = std::clamp(number(p, "lift_slope") * alpha, -number(p, "max_cl"),
                                    number(p, "max_cl"));
                if (std::abs(alpha) > number(p, "stall_angle"))
                    cl *= number(p, "post_stall_factor");
                const double dry = 1 - std::clamp(c.submergedVolume / std::max(c.body.volume, 1e-9), 0., 1.);
                forceValue =
                    mul(lift, .5 * number(p, "air_density") * speed * speed * number(p, "area") * cl * dry);
                center = add(center, rotate(c.body.rotation, {number(p, "offset_x"), number(p, "offset_y"),
                                                              number(p, "offset_z")}));
                s.values["angle_of_attack"] = alpha;
                s.values["cl"] = cl;
            } else {
                const bool fluid = d_.id == "core:fluid_resistance";
                const double density = number(p, fluid ? "fluid_density" : "air_density");
                double projected = number(p, "area");
                if (projected <= 0)
                    projected = area(c.body, relative);
                double magnitude = number(p, "linear_drag") * speed +
                                   .5 * density * number(p, "drag_coefficient") * projected * speed * speed;
                const double wet = std::clamp(c.submergedVolume / std::max(c.body.volume, 1e-9), 0., 1.);
                magnitude *= fluid ? wet : 1 - wet;
                // Dissipative drag cannot reverse relative velocity within one explicit
                // step.
                magnitude = std::min(magnitude, c.body.mass * speed / std::max(c.dt, 1e-9));
                forceValue = mul(normalized(relative), -magnitude);
                s.values["projected_area"] = projected;
                s.values["drag_newtons"] = magnitude;
            }
            if (length(forceValue) > 1e-10)
                r.forces.push_back({forceValue, center, true});
            return r;
        }
        if (!c.contact || !c.other)
            return r;
        const auto &contact = *c.contact;
        const double vn = std::max(0., dot(contact.relativeVelocity, contact.normal));
        if (vn < .05)
            return r;
        const double invA = c.body.motion == BodyMotion::dynamic ? 1 / c.body.mass : 0,
                     invB = c.other->motion == BodyMotion::dynamic ? 1 / c.other->mass : 0;
        if (invA + invB <= 0)
            return r;
        const double reduced = 1 / (invA + invB);
        const double relativeEnergy = .5 * reduced * vn * vn;
        const double available = contact.energy ? contact.energy->available() : 0;
        InteractionResult event;
        event.entity = c.body.id;
        event.other = c.other->id;
        event.point = contact.point;
        event.normal = contact.normal;
        event.kind = "impact";
        event.values = {{"normal_speed", vn},
                        {"tangent_speed", length(sub(contact.relativeVelocity, mul(contact.normal, vn)))},
                        {"reduced_mass", reduced},
                        {"relative_energy", relativeEnergy},
                        {"damage_energy_available", available},
                        {"normal_impulse", contact.normalImpulse},
                        {"impulse_estimated", contact.estimated ? 1. : 0.},
                        {"contact_points", double(contact.points)},
                        {"average_force", contact.normalImpulse / c.dt}};
        event.values["aggregate_step_momentum_change"] =
            length(c.body.id == contact.a ? contact.momentumChangeA : contact.momentumChangeB);
        if (contact.energy) {
            const auto audit = contact.energy->values();
            event.values.insert(audit.begin(), audit.end());
        }
        event.values["x"]=contact.point.x;event.values["y"]=contact.point.y;event.values["z"]=contact.point.z;
        event.values["contact_normal_x"]=contact.normal.x;event.values["contact_normal_y"]=contact.normal.y;event.values["contact_normal_z"]=contact.normal.z;
        if(d_.domain=="analysis"){
            const bool first=c.body.id==contact.a;
            const auto recordVector=[&](const std::string& prefix,Position p){
                event.values[prefix+"_x"]=p.x;event.values[prefix+"_y"]=p.y;event.values[prefix+"_z"]=p.z;
            };
            const auto& rotation=first?contact.rotationA:contact.rotationB;
            const auto dimensions=extent(c.body);
            constexpr double twoOverPi=.636619772367581343;
            event.values["angle_vertical"]=std::acos(std::clamp(std::abs(contact.normal.y),0.,1.))*90*twoOverPi;
            recordVector("body_size",dimensions);
            recordVector("other_size",extent(*c.other));
            recordVector("incoming_velocity",first?contact.linearA:contact.linearB);
            recordVector("incoming_spin",first?contact.angularA:contact.angularB);
            // Three components of a unit up direction, meaningful even through a quaternion sign change.
            recordVector("body_up",rotate(rotation,{0,1,0}));
            recordVector("contact_point",contact.point);
            recordVector("contact_normal",first?contact.normal:mul(contact.normal,-1));
            event.values["body_mass"]=c.body.mass;
            event.values["body_density"]=c.body.material.density;
            event.values["manifold_area"]=contact.patchArea;
            if(c.body.physics.colliders.size()==1&&c.body.physics.colliders.front().shape==ColliderShape::box){
                const auto n=unrotate(rotation,contact.normal);
                // Number of nonzero components of the support direction of a box.
                constexpr double tolerance=.04;
                event.values["box_feature"]=double((std::abs(n.x)>tolerance)+(std::abs(n.y)>tolerance)+(std::abs(n.z)>tolerance));
            }
        }
        if (d_.domain == "analysis") {
            r.events.push_back(std::move(event));
            return r;
        }
        if (std::abs(unrotate(c.body.rotation, contact.normal).z) < .8)
            return r; // Thin panel normal only.
        const auto &shape = c.body.physics.colliders.front();
        const auto local = unrotate(c.body.rotation, sub(contact.point, c.body.position));
        const int nx = int(number(p, "cells_x")), ny = int(number(p, "cells_y"));
        const double w = shape.size.x / nx, h = shape.size.y / ny, t = shape.size.z;
        const int x = std::clamp(int((local.x + shape.size.x * .5) / w), 0, nx - 1),
                  y = std::clamp(int((local.y + shape.size.y * .5) / h), 0, ny - 1), zone = y * nx + x;
        const auto quality = text(p, "quality");
        const double E = property(c.body, "young_modulus", number(p, "young_modulus")),
                     tensile = property(c.body, "tensile_strength", number(p, "tensile_strength")),
                     compressive =
                         property(c.body, "compressive_strength", number(p, "compressive_strength")),
                     gc = property(c.body, "fracture_energy", number(p, "fracture_energy"));
        // A live Materials Lib update may remove mechanical data. Never turn
        // missing strength into division by zero or an automatic destruction.
        if (E <= 0 || tensile <= 0 || compressive <= 0 || gc <= 0) {
            if (!s.values["mechanics_missing"]) {
                event.kind = "model_inactive";
                event.values["material_mechanics_missing"] = 1;
                r.events.push_back(std::move(event));
            }
            s.values["mechanics_missing"] = 1;
            return r;
        }
        s.values["mechanics_missing"] = 0;
        const double impactArea =
            std::max(1e-6, std::min(w * h, contact.contactArea > 0 ? contact.contactArea
                                                                   : area(*c.other, contact.normal)));
        const double duration = std::max(c.dt, number(p, "contact_duration")),
                     force = contact.normalImpulse / duration;
        const auto supports = text(p, "supports");
        const double bending = supports == "clamped" ? .2 : supports == "simply_supported" ? .3 : 0;
        // Rectangular panel supported at its perimeter. A separable normalized
        // influence function captures the reduced bending lever near supports;
        // it is deliberately a calibrated approximation, not a plate/FEM solution.
        const double u = std::clamp((local.x - shape.offset.x) / shape.size.x + .5, 0., 1.);
        const double v = std::clamp((local.y - shape.offset.y) / shape.size.y + .5, 0., 1.);
        const double lever = 16 * u * (1 - u) * v * (1 - v);
        const double supportInfluence = supports == "clamped" ? .25 + .75 * lever : lever;
        const double sigmaCompression = force / impactArea,
                     sigmaTension = bending * supportInfluence * force * std::min(w, h) / (std::max(w, h) * t * t);
        const double ratio = std::max(sigmaCompression / compressive, sigmaTension / tensile);
        const double energyThreshold = gc * 2 * (w + h) * t + tensile * tensile / (2 * E) * (w * h * t) +
                                       .5 * compressive * .003 * impactArea * t;
        const double energy = ratio > 1 && contact.energy
            ? contact.energy->allocate(std::min(c.damageEnergyShare, relativeEnergy), number(p, "damage_fraction")) : 0;
        double surfaceWork = 0;
        double weights = 0;
        std::vector<double> kernel(s.zones.size());
        for (int j = 0; j < ny; ++j)
            for (int i = 0; i < nx; ++i) {
                double weight = 0;
                if (quality == "fast")
                    weight = (j * nx + i) == zone ? 1 : 0;
                else {
                    const double dx = (local.x - (-shape.size.x * .5 + (i + .5) * w)) / w,
                                 dy = (local.y - (-shape.size.y * .5 + (j + .5) * h)) / h;
                    weight = quality == "standard"
                                 ? std::max(0., 1 - std::abs(dx)) * std::max(0., 1 - std::abs(dy))
                                 : std::exp(-2 * (dx * dx + dy * dy));
                }
                kernel[j * nx + i] = weight;
                weights += weight;
            }
        if (weights < 1e-9) {
            kernel[zone] = 1;
            weights = 1;
        }
        for (std::size_t i = 0; i < s.zones.size(); ++i) {
            const double weakened = std::max(.2, 1 - .5 * s.zones[i]);
            const double load = ratio / weakened;
            if (load > 1) {
                const auto before = s.zones[i];
                s.zones[i] = std::min(1., s.zones[i] + (load - 1) * energy / std::max(energyThreshold, 1e-9) *
                                                           kernel[i] / weights);
                surfaceWork += (s.zones[i] - before) * gc * 2 * (w + h) * t;
            }
        }
        s.values["hit_local_x"]=local.x;s.values["hit_local_y"]=local.y;s.values["hit_local_z"]=local.z;
        s.values["max_damage"] = *std::max_element(s.zones.begin(), s.zones.end());
        s.values["cracked"] = s.values["max_damage"] >= number(p, "crack_threshold") ? 1 : 0;
        s.values["compressive_stress"] = sigmaCompression;
        s.values["tensile_stress"] = sigmaTension;
        s.values["contact_duration"] = duration;
        surfaceWork = std::min(energy, surfaceWork);
        if (contact.energy) contact.energy->surfaceWork(surfaceWork);
        s.values["damage_allocation"] = energy;
        s.values["fracture_work"] = surfaceWork;
        s.values["support_influence"] = supportInfluence;
        s.values["release_energy"] = std::min(energy * number(p, "fragment_motion_fraction"),
                                             std::max(0., energy - surfaceWork));
        s.values["release_impulse"] = contact.normalImpulse;
        const auto inward = mul(contact.normal, c.body.id == contact.b ? 1 : -1);
        s.values["normal_x"] = inward.x;
        s.values["normal_y"] = inward.y;
        s.values["normal_z"] = inward.z;
        event.kind = "damage";
        for (const auto &value : s.values) event.values[value.first] = value.second;
        event.values["zone"] = zone;
        event.values["fracture_energy_threshold"] = energyThreshold;
        event.values["thickness"] = t;
        event.values["x"] = contact.point.x;
        event.values["y"] = contact.point.y;
        event.values["z"] = contact.point.z;
        r.events.push_back(std::move(event));
        if (d_.id == "core:brittle_fracture" && c.body.material.breakable && s.values["max_damage"] >= 1 &&
            !s.values["fractured"]) {
            r.fracture = true;
            r.fractureZone = unsigned(std::max_element(s.zones.begin(), s.zones.end()) - s.zones.begin());
            s.values["fractured"] = 1;
        } else if (d_.id == "core:brittle_fracture" && c.body.material.breakable &&
                   number(p, "spall_threshold") > 0 &&
                   s.values["max_damage"] >= number(p, "spall_threshold") && !s.values["spalled"]) {
            r.spall = true;
            r.spallZone = unsigned(std::max_element(s.zones.begin(), s.zones.end()) - s.zones.begin());
            s.values["spalled"] = 1;
        }
        return r;
    }
};
} // namespace
std::vector<std::shared_ptr<const IPhysicsModel>> builtinModels() {
    std::vector<std::shared_ptr<const IPhysicsModel>> result;
    auto addModel = [&](PhysicsModelDefinition d) {
        result.push_back(std::make_shared<Builtin>(std::move(d)));
    };
    PhysicsModelDefinition rigid;
    rigid.id = "core:rigid_body";
    rigid.description = "Jolt rigid body adapter; implicit on every body";
    rigid.domain = "adapter";
    rigid.exclusive = "rigid_body";
    rigid.order = 0;
    rigid.parameters = {{"quality", str("standard")},
                        {"allowed_dofs", num(63, 0, 63)},
                        {"gravity_factor", num(1, 0, 10)},
                        {"linear_damping", num(.05, 0, 10, "1/s")},
                        {"angular_damping", num(.05, 0, 10, "1/s")},
                        {"max_linear_speed", num(500, .1, 5000, "m/s")},
                        {"max_angular_speed", num(100, .1, 1000, "rad/s")},
                        {"ccd", boolean(true)},
                        {"sleeping", boolean(true)},
                        {"category", num(1, 1, 65535)},
                        {"mask", num(65535, 0, 65535)}};
    addModel(rigid);
    PhysicsModelDefinition friction;
    friction.id = "core:coulomb_friction";
    friction.description = "Jolt contact solver; always active, no second friction force";
    friction.domain = "adapter";
    friction.order = 0;
    friction.exclusive = "friction";
    addModel(friction);
    PhysicsModelDefinition impact;
    impact.id = "core:impact";
    impact.description = "Measured step-island kinetic energy ledger and documented Jolt impulse estimate";
    impact.domain = "analysis";
    impact.order = 10;
    impact.limitation = "Per-contact impulse estimated; multi-contact coupling is not exact";
    addModel(impact);
    for (const char *id : {"core:damage_accumulation", "core:brittle_fracture"}) {
        PhysicsModelDefinition d;
        d.id = id;
        d.description = "Isotropic unreinforced rectangular panel: finite damage zones";
        d.domain = "damage";
        d.order = 20;
        d.exclusive = "damage";
        d.complexity = "O(cells_x*cells_y), max 9";
        d.limitation = "Energy/stress game approximation; not FEM, not reinforced "
                       "concrete, no crack propagation solver";
        d.parameters = {{"quality", str("standard")},
                        {"cells_x", num(2, 1, 3)},
                        {"cells_y", num(2, 1, 3)},
                        {"supports", str("clamped")},
                        {"damage_fraction", num(.5, 0, 1)},
                        {"fragment_motion_fraction", num(.1, 0, 1)},
                        {"contact_duration", num(0, 0, 1, "s")},
                        {"crack_threshold", num(.25, .01, .99)},
                        {"young_modulus", num(0, 0, 1e13, "Pa")},
                        {"tensile_strength", num(0, 0, 1e12, "Pa")},
                        {"compressive_strength", num(0, 0, 1e12, "Pa")},
                        {"fracture_energy", num(0, 0, 1e9, "J/m2")},
                        {"static_fragment", str("")},
                        {"dynamic_fragment", str("")},
                        {"fragment_pattern", str("cell")},
                        {"border_fraction", num(.15, .08, .3)},
                        {"chip_corner_fragment", str("")},
                        {"chip_edge_x_fragment", str("")},
                        {"chip_edge_y_fragment", str("")},
                        {"spall_threshold", num(0, 0, .99)},
                        {"spall_depth_fraction", num(.4, .15, .75)},
                        {"spall_energy_fraction", num(.15, 0, 1)},
                        {"spall_backing_fragment", str("")},
                        {"spall_center_fragment", str("")},
                        {"spall_corner_fragment", str("")},
                        {"spall_edge_x_fragment", str("")},
                        {"spall_edge_y_fragment", str("")},
                        {"debris_budget", num(40, 4, 48)},
                        {"debris_lifetime", num(15, 1, 120, "s")}};
        addModel(d);
    }
    for (const char *id :
         {"core:buoyancy", "core:fluid_resistance", "core:aerodynamic_drag", "core:aerodynamic_lift"}) {
        PhysicsModelDefinition d;
        d.id = id;
        d.domain = "force";
        d.order = 5;
        d.exclusive = id;
        d.description = "Server force model, Jolt integrates once";
        if (d.id == "core:buoyancy")
            d.parameters = {{"fluid_density", num(1000, .001, 20000, "kg/m3")},
                            {"water_level", num(0, -1e6, 1e6, "m")}};
        else if (d.id == "core:aerodynamic_lift")
            d.parameters = {{"air_density", num(1.225, .001, 20000, "kg/m3")},
                            {"area", num(1, .0001, 10000, "m2")},
                            {"lift_coefficient", num(.5, -5, 5)},
                            {"linear_polar", boolean(false)},
                            {"lift_slope", num(6.28, 0, 20, "1/rad")},
                            {"max_cl", num(1.5, .01, 5)},
                            {"stall_angle", num(.26, .01, 1.57, "rad")},
                            {"post_stall_factor", num(.2, 0, 1)},
                            {"normal_x", num(0, -1, 1)},
                            {"normal_y", num(1, -1, 1)},
                            {"normal_z", num(0, -1, 1)},
                            {"chord_x", num(1, -1, 1)},
                            {"chord_y", num(0, -1, 1)},
                            {"chord_z", num(0, -1, 1)},
                            {"offset_x", num(0, -20, 20, "m")},
                            {"offset_y", num(0, -20, 20, "m")},
                            {"offset_z", num(0, -20, 20, "m")}};
        else {
            d.parameters = {{d.id == "core:fluid_resistance" ? "fluid_density" : "air_density",
                             num(d.id == "core:fluid_resistance" ? 1000 : 1.225, .001, 20000, "kg/m3")},
                            {"drag_coefficient", num(.8, 0, 10)},
                            {"linear_drag", num(0, 0, 1e7, "kg/s")},
                            {"area", num(0, 0, 10000, "m2")}};
            if (d.id == "core:fluid_resistance")
                d.parameters["water_level"] = num(0, -1e6, 1e6, "m");
        }
        if (d.id != "core:buoyancy")
            for (const char *k : {"flow_x", "flow_y", "flow_z"})
                d.parameters[k] = num(0, -500, 500, "m/s");
        addModel(d);
    }
    PhysicsModelDefinition spring;
    spring.id = "core:spring_damper";
    spring.domain = "adapter";
    spring.order = 1;
    spring.description = "Jolt distance spring, no duplicate force solver";
    spring.parameters = {{"other_body", num(1, 1, 1e12)},
                         {"rest_length", num(-1, -1, 1000, "m")},
                         {"frequency", num(2, .001, 100, "Hz")},
                         {"damping", num(.5, 0, 10)}};
    addModel(spring);
    for (const char *id : {"core:plastic_deformation", "core:soft_body", "core:rope", "core:cloth",
                           "core:thermal", "core:pressure_gas", "core:advanced_fracture"}) {
        PhysicsModelDefinition d;
        d.id = id;
        d.supported = false;
        d.domain = "extension";
        d.description = "Reserved capability; not implemented";
        d.limitation = "Specialized geometry/state backend required; no "
                       "restitution-based substitute";
        if (d.id == "core:plastic_deformation") {
            d.parameters = {{"young_modulus", num(0, 0, 1e13, "Pa")},
                            {"yield_strength", num(0, 0, 1e12, "Pa")},
                            {"hardening_modulus", num(0, 0, 1e13, "Pa")},
                            {"max_plastic_strain", num(.5, 0, 1)}};
            d.limitation = "Contract only: elastic/plastic strain and permanent geometry state "
                           "require a "
                           "deformation backend. add_model returns model_not_supported";
        }
        addModel(d);
    }
    return result;
}
} // namespace nc::physics
