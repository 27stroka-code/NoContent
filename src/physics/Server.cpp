#include "Server.h"
#include "PreparedFracture.h"
#include "server/World.h"
#include <stdexcept>
#include <tuple>
namespace nc::physics {
void Server::attach(Backend *b) {
    if (!b && backend_)
        for (const auto &j : joints_)
            backend_->removeJoint(j.first);
    backend_ = b;
    slides_.clear();
    pending_ = false;
}
void Server::suspend() {
    if (backend_) {
        backend_->captureContacts(false);
        backend_->interactions();
        backend_->takeSlidingContacts();
    }
    pending_ = false;
    commands_.clear();
    commandCounts_.clear();
    sheetSamples_.clear();
}
void Server::shiftOrigin(Position delta) {
    origin_ = add(origin_, delta);
    for (auto &release : contactReleases_)
        release.origin = sub(release.origin, delta);
    for (auto &m : models_) {
        auto i = m.second.parameters.find("water_level");
        if (i != m.second.parameters.end())
            std::get<double>(i->second) -= delta.y;
    }
    for (auto &j : joints_) {
        j.second.description.anchorA = sub(j.second.description.anchorA, delta);
        j.second.description.anchorB = sub(j.second.description.anchorB, delta);
    }
    for (auto &c : commands_)
        if (c.second.atPoint)
            c.second.point = sub(c.second.point, delta);
    for (auto &[id, sample] : fluidSamples_) sample.center = sub(sample.center, delta);
    for (auto &piece : deferredSheets_) piece.position = sub(piece.position, delta);
    for (auto &e : events_)
        e.second.point = sub(e.second.point, delta);
    for (auto &slide : slides_)
        slide.second.sample.point = sub(slide.second.sample.point, delta);
}
std::optional<BodySample> Server::body(EntityId id, const std::string &owner) const {
    auto e = world_.get(id, owner);
    if (!e)
        return {};
    BodySample b;
    b.id = id;
    b.position = e->position;
    b.centerOfMass = b.position;
    b.velocity = e->velocity;
    b.angularVelocity = e->angularVelocity;
    b.rotation = e->rotation;
    b.physics = e->physics;
    b.motion = e->physics.motion;
    b.mass = e->physics.mass;
    b.volume = e->physics.volume;
    b.material = e->resolvedMaterial ? e->resolvedMaterial->physics : materials::Physical{};
    b.material.density = e->physics.density;
    b.material.friction = e->physics.friction;
    b.material.restitution = e->physics.restitution;
    if (backend_) {
        auto i = backend_->info(id);
        b.centerOfMass = i.centerOfMass;
        b.inverseInertia = i.inverseInertia;
        b.sampledForce = i.sampledForce; b.sampledTorque = i.sampledTorque;
        b.forceSampleAvailable = i.forceSampleAvailable;
        b.sampledTorqueWork = i.sampledTorqueWork; b.energySampleDt = i.energySampleDt;
        b.torqueWorkAvailable = i.torqueWorkAvailable; b.torqueWorkSupported = i.torqueWorkSupported;
    }
    return b;
}
PhysicsInteractionContext Server::context(const BodySample &b, double level, bool submerged) const {
    PhysicsInteractionContext c{b};
    c.dt = dt_;
    c.tick = tick_;
    if (backend_) {
        c.gravity = backend_->gravity();
        if (submerged) {
            auto i = backend_->info(b.id, level);
            c.submergedVolume = i.submergedVolume;
            c.buoyancyCenter = i.buoyancyCenter;
        }
    }
    return c;
}
Result Server::addModel(const std::string &owner, EntityId entity, const PhysicsModelId &id,
                        const PhysicsModelParameters &p) {
    if (!backend_)
        return {0, "physics_models_unavailable"};
    auto b = body(entity, owner);
    if (!b)
        return {0, "entity_not_owned"};
    auto model = registry_.get(id);
    if (!model)
        return {0, "unknown_physics_model"};
    if (models_.size() >= 256)
        return {0, "physics_model_limit"};
    for (const auto &m : models_)
        if (m.second.entity == entity && m.second.model == id)
            return {0, "model_already_assigned"};
    for (const auto &m : models_)
        if (m.second.entity == entity && !model->definition().exclusive.empty()) {
            auto existing = registry_.get(m.second.model);
            if (existing && existing->definition().exclusive == model->definition().exclusive)
                return {0, "model_channel_conflict"};
        }
    PhysicsModelParameters parameters;
    if (auto error = registry_.parameters(model->definition(), p, parameters))
        return {0, error};
    for (const auto &k : {"cells_x", "cells_y", "category", "mask", "other_body", "allowed_dofs"}) {
        auto i = parameters.find(k);
        if (i != parameters.end()) {
            auto n = std::get<double>(i->second);
            if (n != std::floor(n))
                return {0, "parameter_must_be_integer"};
        }
    }
    ModelState state;
    auto c = context(*b);
    if (auto error = model->initialize(c, parameters, state))
        return {0, error};
    if (id == "core:brittle_fracture" && text(parameters, "fragment_pattern") == "prepared") {
        const auto *prefab = world_.prefabs().find(world_.get(entity)->prefabId);
        if (!prefab)
            return {0, "unknown_prefab"};
        if (auto error = validatePreparedFracture(world_.prefabs(), *prefab, parameters, owner))
            return {0, error};
    } else if (id == "core:brittle_fracture") {
        const auto &s = b->physics.colliders[0];
        const auto nx = number(parameters, "cells_x"), ny = number(parameters, "cells_y");
        const Position cell{s.size.x / nx, s.size.y / ny, s.size.z};
        const bool chipped = text(parameters, "fragment_pattern") == "edge_chips";
        const double border = number(parameters, "border_fraction");
        std::vector<std::pair<const char *, Position>> recipes{
            {"static_fragment", cell},
            {"dynamic_fragment",
             chipped ? Position{cell.x * (1 - 2 * border), cell.y * (1 - 2 * border), cell.z} : cell}};
        if (chipped) {
            recipes.push_back({"chip_corner_fragment", {cell.x * border, cell.y * border, cell.z}});
            recipes.push_back({"chip_edge_x_fragment", {cell.x * (1 - 2 * border), cell.y * border, cell.z}});
            recipes.push_back({"chip_edge_y_fragment", {cell.x * border, cell.y * (1 - 2 * border), cell.z}});
        }
        if (number(parameters, "spall_threshold") > 0) {
            const double depth = cell.z * number(parameters, "spall_depth_fraction");
            recipes.push_back({"spall_backing_fragment", {cell.x, cell.y, cell.z - depth}});
            recipes.push_back(
                {"spall_center_fragment", {cell.x * (1 - 2 * border), cell.y * (1 - 2 * border), depth}});
            recipes.push_back({"spall_corner_fragment", {cell.x * border, cell.y * border, depth}});
            recipes.push_back({"spall_edge_x_fragment", {cell.x * (1 - 2 * border), cell.y * border, depth}});
            recipes.push_back({"spall_edge_y_fragment", {cell.x * border, cell.y * (1 - 2 * border), depth}});
        }
        for (const auto &recipe : recipes) {
            const auto name = recipe.first;
            auto prefab = world_.prefabs().find(text(parameters, name));
            if (!prefab || prefab->physics.colliders.size() != 1 ||
                prefab->physics.colliders[0].shape != ColliderShape::box ||
                text(parameters, name).rfind(owner + ".", 0) != 0)
                return {0, "invalid_fracture_prefab"};
            const auto &part = prefab->physics.colliders[0];
            if (std::abs(part.size.x - recipe.second.x) > .001 ||
                std::abs(part.size.y - recipe.second.y) > .001 ||
                std::abs(part.size.z - recipe.second.z) > .001)
                return {0, "fragment_geometry_mismatch"};
            if (prefab->physics.motion != (std::string(name) == "static_fragment" ||
                                                   std::string(name) == "spall_backing_fragment" ||
                                                   std::string(name) == "spall_center_fragment"
                                               ? BodyMotion::staticBody
                                               : BodyMotion::dynamic) ||
                length(part.offset) > .0001)
                return {0, "fragment_motion_mismatch"};
        }
    }
    if (id == "core:rigid_body") {
        BodyOptions o;
        o.mass = b->mass;
        o.allowedDofs = unsigned(number(parameters, "allowed_dofs"));
        const auto quality = text(parameters, "quality");
        o.velocityIterations = quality == "fast" ? 4 : quality == "advanced" ? 20 : 10;
        o.positionIterations = quality == "fast" ? 1 : quality == "advanced" ? 4 : 2;
        o.gravity = number(parameters, "gravity_factor");
        o.linearDamping = number(parameters, "linear_damping");
        o.angularDamping = number(parameters, "angular_damping");
        o.maxLinearSpeed = number(parameters, "max_linear_speed");
        o.maxAngularSpeed = number(parameters, "max_angular_speed");
        o.ccd = flag(parameters, "ccd");
        o.sleeping = flag(parameters, "sleeping");
        o.category = unsigned(number(parameters, "category"));
        o.mask = unsigned(number(parameters, "mask"));
        if (!backend_->configure(entity, o))
            return {0, "body_configure_failed"};
    }
    if (id == "core:spring_damper") {
        JointDesc joint;
        joint.a = entity;
        joint.b = EntityId(number(parameters, "other_body"));
        joint.kind = "spring";
        joint.frequency = number(parameters, "frequency");
        joint.damping = number(parameters, "damping");
        joint.minimum = joint.maximum = number(parameters, "rest_length");
        auto result = createJoint(owner, joint);
        if (!result)
            return result;
        state.values["joint_handle"] = double(result.handle);
    }
    const auto h = next_++;
    models_.emplace(h, PhysicsModelInstance{h, entity, owner, id, std::move(parameters), std::move(state)});
    return {h, nullptr};
}
const char *Server::updateModel(const std::string &owner, Handle h, const PhysicsModelParameters &patch) {
    auto it = models_.find(h);
    if (it == models_.end())
        return "stale_physics_handle";
    if (it->second.owner != owner)
        return "forbidden";
    auto b = body(it->second.entity, owner);
    if (!b)
        return "unknown_entity";
    auto model = registry_.get(it->second.model);
    if (!model)
        return "model_unavailable";
    auto merged = it->second.parameters;
    for (const auto &p : patch)
        merged[p.first] = p.second;
    PhysicsModelParameters validated;
    if (auto e = registry_.parameters(model->definition(), merged, validated))
        return e;
    if (model->definition().domain == "adapter") {
        if (it->second.model != "core:rigid_body")
            return "adapter_update_requires_remove_and_add";
        BodyOptions o;
        o.mass = b->mass;
        o.allowedDofs = unsigned(number(validated, "allowed_dofs"));
        const auto q = text(validated, "quality");
        if (q != "fast" && q != "standard" && q != "advanced")
            return "invalid_quality";
        o.velocityIterations = q == "fast" ? 4 : q == "advanced" ? 20 : 10;
        o.positionIterations = q == "fast" ? 1 : q == "advanced" ? 4 : 2;
        o.gravity = number(validated, "gravity_factor");
        o.linearDamping = number(validated, "linear_damping");
        o.angularDamping = number(validated, "angular_damping");
        o.maxLinearSpeed = number(validated, "max_linear_speed");
        o.maxAngularSpeed = number(validated, "max_angular_speed");
        o.ccd = flag(validated, "ccd");
        o.sleeping = flag(validated, "sleeping");
        o.category = unsigned(number(validated, "category"));
        o.mask = unsigned(number(validated, "mask"));
        if (number(validated, "allowed_dofs") != std::floor(number(validated, "allowed_dofs")) ||
            number(validated, "category") != std::floor(number(validated, "category")) ||
            number(validated, "mask") != std::floor(number(validated, "mask")))
            return "parameter_must_be_integer";
        if (!backend_ || !backend_->configure(b->id, o))
            return "body_configure_failed";
        it->second.parameters = std::move(validated);
        return nullptr;
    }
    if (validated.count("cells_x") && (validated.at("cells_x") != it->second.parameters.at("cells_x") ||
                                       validated.at("cells_y") != it->second.parameters.at("cells_y")))
        return "damage_geometry_locked";
    if (it->second.model == "core:brittle_fracture")
        for (const auto *key :
             {"fragment_pattern", "border_fraction", "static_fragment", "dynamic_fragment",
              "chip_corner_fragment", "chip_edge_x_fragment", "chip_edge_y_fragment", "spall_depth_fraction",
              "spall_threshold", "spall_backing_fragment", "spall_center_fragment", "spall_corner_fragment",
              "spall_edge_x_fragment", "spall_edge_y_fragment"})
            if (validated.at(key) != it->second.parameters.at(key))
                return "damage_geometry_locked";
    ModelState staged = it->second.state;
    if (auto e = model->initialize(context(*b), validated, staged))
        return e;
    it->second.parameters = std::move(validated);
    return nullptr;
}
const char *Server::removeModel(const std::string &owner, Handle h) {
    auto i = models_.find(h);
    if (i == models_.end())
        return "stale_physics_handle";
    if (i->second.owner != owner)
        return "forbidden";
    if (auto m = registry_.get(i->second.model))
        m->removed(i->second.state);
    if (i->second.model == "core:spring_damper") {
        auto found = i->second.state.values.find("joint_handle");
        if (found != i->second.state.values.end())
            removeJoint(owner, Handle(found->second));
    }
    if (i->second.model == "core:rigid_body" && backend_) {
        BodyOptions o;
        if (auto b = body(i->second.entity)) {
            o.gravity = b->physics.gravity;
            o.mass = b->mass;
        }
        backend_->configure(i->second.entity, o);
    }
    models_.erase(i);
    return nullptr;
}
std::optional<PhysicsModelInstance> Server::getModel(const std::string &owner, Handle h) const {
    auto i = models_.find(h);
    if (i == models_.end() || i->second.owner != owner)
        return {};
    return i->second;
}
std::vector<PhysicsModelInstance> Server::models(const std::string &owner) const {
    std::vector<PhysicsModelInstance> r;
    for (const auto &m : models_)
        if (m.second.owner == owner)
            r.push_back(m.second);
    return r;
}
std::vector<JointInstance> Server::joints(const std::string &owner) const {
    std::vector<JointInstance> result;
    for (const auto &entry : joints_)
        if (entry.second.owner == owner)
            result.push_back(entry.second);
    return result;
}
bool JointFatigue::valid() const {
    return damage >= 0 && damage < 1 && peak >= 0 && peak <= 1 &&
           direction >= -1 && direction <= 1 &&
           (direction == 0 ? peak == 0 : peak >= .25);
}
double JointFatigue::sample(double signedUtilization, double cyclesAtLimit) {
    constexpr double startThreshold = .25, releaseThreshold = .125;
    const int side = signedUtilization < 0 ? -1 : 1;
    const double utilization = std::min(1., std::abs(signedUtilization));
    double completedPeak = 0;
    if (direction && (side != direction || utilization <= releaseThreshold)) {
        completedPeak = peak;
        damage += peak * peak * peak / cyclesAtLimit;
        if (damage >= 1. - 1e-12)
            damage = 1.;
        direction = 0;
        peak = 0;
    }
    if (direction || utilization >= startThreshold) {
        direction = side;
        peak = std::max(peak, utilization);
    }
    return completedPeak;
}
Result Server::createJoint(const std::string &owner, const JointDesc &d) {
    return createJointImpl(owner, d, false);
}
Result Server::createJointImpl(const std::string &owner, const JointDesc &d, bool restoring) {
    if (!backend_)
        return {0, "physics_models_unavailable"};
    if (joints_.size() >= 128)
        return {0, "joint_limit"};
    if (d.a == d.b || !body(d.a, owner) || !body(d.b, owner))
        return {0, "joint_bodies_not_owned"};
    for (auto id : {d.a, d.b}) {
        const auto &entity = world_.entities().at(id);
        if (entity.sheet && !entity.sheet->dynamic) return {0, "sheet_attachment_unsupported"};
    }
    if (d.kind != "fixed" && d.kind != "point" && d.kind != "distance" && d.kind != "spring" &&
        d.kind != "hinge" && d.kind != "slider")
        return {0, "unsupported_joint"};
    if (!validPosition(d.anchorA) || !validPosition(d.anchorB) || !validPosition(d.axis) ||
        length(d.axis) < .001 || !std::isfinite(d.minimum) || !std::isfinite(d.maximum) ||
        !std::isfinite(d.frequency) || !std::isfinite(d.damping) || !std::isfinite(d.motorForce) ||
        !std::isfinite(d.motorSpeed) || !std::isfinite(d.breakForce) || !std::isfinite(d.breakTorque) || !std::isfinite(d.breakMotionFraction) ||
        d.breakMotionFraction < 0 || d.breakMotionFraction > 1 ||
        d.frequency < 0 || d.frequency > 100 || d.damping < 0 || d.damping > 10 || d.motorForce < 0 ||
        d.motorForce > 1e9 || std::abs(d.motorSpeed) > 500 || d.breakForce < 0 || d.breakForce > 1e12 ||
        d.breakTorque < 0 || d.breakTorque > 1e12)
        return {0, "invalid_joint_parameters"};
    if ((d.kind == "hinge" &&
         (d.minimum < -3.141593 || d.minimum > 0 || d.maximum < 0 || d.maximum > 3.141593)) ||
        (d.kind == "slider" && (d.minimum > 0 || d.maximum < 0)) ||
        ((d.kind == "distance" || d.kind == "spring") && d.minimum >= 0 && d.maximum < d.minimum))
        return {0, "invalid_joint_limits"};
    if (d.flexure) {
        if (!d.flexure->valid() || d.kind != "fixed" || d.structural ||
            (d.flexureFrame && (!restoring || !d.flexureFrame->valid(d.flexure->plasticLimit))))
            return {0, "invalid_flexure_section"};
        if (world_.entities().at(d.a).physics.motion != BodyMotion::staticBody ||
            !world_.entities().at(d.b).physics.isDynamic())
            return {0, "flexure_requires_static_anchor_and_dynamic_end"};
        const auto *material = world_.materials().physical(d.flexure->material);
        if (!restoring && (!material || !material->mechanics.count("yield_strength")))
            return {0, "flexure_material_requires_yield_strength"};
    } else if (d.flexureFrame)
        return {0, "invalid_flexure_frame"};
    if (d.structural) {
        if (d.kind != "distance" && d.kind != "spring")
            return {0, "structural_requires_axial_joint"};
        if (!d.structural->valid())
            return {0, "invalid_structural_section"};
        const auto *material = world_.materials().physical(d.structural->material);
        if (!restoring && (!material || (!material->mechanics.count("tensile_strength") &&
                                        !material->mechanics.count("compressive_strength"))))
            return {0, "structural_material_requires_strength"};
    }
    auto h = next_++;
    if (!backend_->joint(h, d))
        return {0, "joint_create_failed"};
    joints_.emplace(h, JointInstance{h, owner, d, {true}});
    return {h, nullptr};
}
const char *Server::removeJoint(const std::string &owner, Handle h) {
    auto i = joints_.find(h);
    if (i == joints_.end())
        return "stale_joint_handle";
    if (i->second.owner != owner)
        return "forbidden";
    if (backend_)
        backend_->removeJoint(h);
    joints_.erase(i);
    return nullptr;
}
const char *Server::motor(const std::string &owner, Handle h, double speed, double maximum, bool enabled) {
    auto i = joints_.find(h);
    if (i == joints_.end() || i->second.owner != owner)
        return "joint_not_owned";
    if (!std::isfinite(speed) || !std::isfinite(maximum) || std::abs(speed) > 500 || maximum < 0 ||
        maximum > 1e9)
        return "invalid_motor";
    if (!backend_ || !backend_->motor(h, speed, maximum, enabled)) return "motor_unavailable";
    i->second.description.motor = enabled;
    i->second.description.motorSpeed = speed;
    i->second.description.motorForce = maximum;
    return nullptr;
}
std::optional<JointInstance> Server::getJoint(const std::string &owner, Handle h) const {
    auto i = joints_.find(h);
    return i == joints_.end() || i->second.owner != owner ? std::nullopt
                                                          : std::optional<JointInstance>(i->second);
}
const char *Server::apply(const std::string &owner, EntityId id, const Force &f) {
    if (!backend_)
        return "physics_models_unavailable";
    auto b = body(id, owner);
    if (!b)
        return "entity_not_owned";
    if (b->motion != BodyMotion::dynamic)
        return "not_dynamic";
    if (!finiteVector(f.value) || !validPosition(f.point) || length(f.value) > 1e8)
        return "invalid_force";
    if (commands_.size() >= 256 || ++commandCounts_[owner] > 64)
        return "physics_command_budget";
    commands_.emplace_back(id, f);
    return nullptr;
}
std::vector<QueryHit> Server::query(const Query &q) const {
    return backend_ ? backend_->query(q) : std::vector<QueryHit>{};
}
const char *Server::setContactRule(const std::string &owner, std::string materialA, std::string materialB,
                                   std::optional<ContactCoefficients> coefficients) {
    if (!backend_ || !backend_->supportsContactPolicy())
        return "contact_policy_unavailable";
    if (!materials::validId(materialA) || !materials::validId(materialB))
        return "invalid_material_id";
    if (materialB < materialA)
        std::swap(materialA, materialB);
    const auto key = std::make_pair(materialA, materialB);
    const auto existing = contactRules_.find(key);
    if (existing != contactRules_.end() && existing->second.owner != owner)
        return "foreign_contact_rule";
    if (!coefficients) {
        contactRules_.erase(key);
        return nullptr;
    }
    materials::Overrides limits;
    limits.friction = coefficients->friction;
    limits.restitution = coefficients->restitution;
    if ((!limits.friction && !limits.restitution) || materials::validate(limits))
        return "invalid_contact_coefficients";
    const auto a = world_.materials().get(materialA), b = world_.materials().get(materialB);
    if (!a || !b)
        return "unknown_contact_material";
    if (owner.empty() || (a->owner != owner && b->owner != owner))
        return "contact_rule_requires_owned_material";
    if (existing == contactRules_.end() &&
        (contactRules_.size() >= 128 ||
         std::count_if(contactRules_.begin(), contactRules_.end(),
                       [&](const auto &entry) { return entry.second.owner == owner; }) >= 16))
        return "contact_rule_limit";
    contactRules_.insert_or_assign(key, ContactRule{owner, *coefficients});
    return nullptr;
}
const char *Server::observeSliding(const std::string &owner, EntityId id, bool enabled) {
    if (!backend_ || !backend_->supportsContactPolicy())
        return "contact_policy_unavailable";
    const auto entity = world_.entities().find(id);
    if (entity == world_.entities().end() || entity->second.owner != owner || owner.empty())
        return "entity_not_owned";
    if (!enabled) {
        slideObservers_.erase(id);
        endSlidesFor(id, false);
        return nullptr;
    }
    if (!entity->second.physics.isDynamic())
        return "slide_observer_requires_dynamic_body";
    if (slideObservers_.count(id))
        return nullptr;
    const auto owned = std::count_if(slideObservers_.begin(), slideObservers_.end(), [&](EntityId observer) {
        return world_.entities().at(observer).owner == owner;
    });
    if (owned >= 4 || slideObservers_.size() >= 16)
        return "slide_observer_limit";
    slideObservers_.insert(id);
    return nullptr;
}
void Server::configureContacts() {
    ContactPolicy policy;
    policy.slideObservers = slideObservers_;
    if (!contactRules_.empty()) {
        std::map<std::string, std::vector<EntityId>> bodies;
        for (const auto &[id, entity] : world_.entities())
            if (!entity.material.id.empty() && world_.materials().exists(entity.material.id))
                bodies[entity.material.id].push_back(id);
        for (const auto &[materials, rule] : contactRules_) {
            const auto a = bodies.find(materials.first), b = bodies.find(materials.second);
            if (a == bodies.end() || b == bodies.end())
                continue;
            for (auto idA : a->second)
                for (auto idB : b->second)
                    if (idA != idB)
                        policy.rules.emplace(std::minmax(idA, idB), rule.coefficients);
        }
    }
    backend_->setContactPolicy(std::move(policy));
}
void Server::publishSlide(const SlideState &state, const char *kind) {
    const auto &sample = state.sample;
    InteractionResult e;
    e.kind = kind;
    e.entity = sample.a;
    e.other = sample.b;
    e.point = sample.point;
    e.normal = sample.normal;
    e.material = state.material;
    e.otherMaterial = state.otherMaterial;
    e.values = {{"tangent_speed_m_s", sample.speed}, {"duration_s", state.lastSeen - state.start},
                {"effective_friction", sample.friction}, {"effective_restitution", sample.restitution},
                {"pair_rule_applied", sample.pairRule ? 1. : 0.}};
    publish(state.owner, std::move(e));
}
void Server::endSlidesFor(EntityId id, bool includePartner) {
    for (auto it = slides_.begin(); it != slides_.end();) {
        if (it->first.first != id && (!includePartner || it->first.second != id)) {
            ++it;
            continue;
        }
        if (it->second.active)
            publishSlide(it->second, "slide_end");
        it = slides_.erase(it);
    }
}
void Server::updateSlidingContacts(SlideContactBatch batch) {
    constexpr double minSustainedTime = .035, contactGrace = .075, updateInterval = .25;
    dropped_ += batch.dropped;
    std::map<BodyPair, SlideContact> samples;
    for (auto sample : batch.contacts) {
        for (int side = 0; side < 2; ++side) {
            if (side) {
                std::swap(sample.a, sample.b);
                sample.normal = mul(sample.normal, -1.);
            }
            if (!slideObservers_.count(sample.a))
                continue;
            auto [it, inserted] = samples.try_emplace({sample.a, sample.b}, sample);
            const auto rank = [](const SlideContact &c) {
                return std::tie(c.speed, c.point.x, c.point.y, c.point.z, c.normal.x, c.normal.y, c.normal.z);
            };
            if (!inserted && rank(sample) > rank(it->second))
                it->second = sample;
        }
    }
    for (auto it = slides_.begin(); it != slides_.end();) {
        const auto seen = samples.find(it->first);
        auto &state = it->second;
        const bool missing = seen == samples.end();
        // An incomplete batch cannot prove that an active contact stopped.
        if (missing && !batch.dropped &&
            (!state.active || time_ - state.lastSeen >= contactGrace)) {
            if (state.active)
                publishSlide(state, "slide_end");
            it = slides_.erase(it);
        } else
            ++it;
    }
    const auto &entities = world_.entities();
    const auto &materials = world_.materials();
    const auto materialOf = [&](const EntityMetadata &entity) {
        return materials.exists(entity.material.id) ? entity.material.id : std::string{};
    };
    for (const auto &[pair, sample] : samples) {
        const auto a = entities.find(pair.first), b = entities.find(pair.second);
        if (a == entities.end() || b == entities.end())
            continue;
        auto it = slides_.find(pair);
        const auto material = materialOf(a->second), otherMaterial = materialOf(b->second);
        if (it != slides_.end() &&
            (it->second.material != material || it->second.otherMaterial != otherMaterial)) {
            if (it->second.active)
                publishSlide(it->second, "slide_end");
            slides_.erase(it);
            it = slides_.end();
        }
        if (it == slides_.end()) {
            if (sample.speed >= .15) {
                if (slides_.size() < 64)
                    slides_.emplace(pair, SlideState{sample, a->second.owner, material, otherMaterial, time_, time_});
                else
                    ++dropped_;
            }
            continue;
        }
        auto &state = it->second;
        state.sample = sample;
        state.lastSeen = time_;
        if (!state.active && time_ - state.start >= minSustainedTime) {
            state.active = true;
            state.nextUpdate = time_ + updateInterval;
            publishSlide(state, "slide_begin");
        } else if (state.active && time_ >= state.nextUpdate) {
            state.nextUpdate = time_ + updateInterval;
            publishSlide(state, "slide_update");
        }
    }
}
void Server::publish(const std::string &owner, InteractionResult e) {
    e.source = "server";
    e.sequence = ++sequence_;
    e.tick = tick_;
    if (events_.size() >= 512) {
        events_.erase(events_.begin());
        ++dropped_;
    }
    events_.emplace_back(owner, std::move(e));
}
const char *Server::setThermal(const std::string &owner, EntityId id, const ThermalBody *settings) {
    const auto entity = world_.entities().find(id);
    if (entity == world_.entities().end() || entity->second.owner != owner || owner.empty())
        return "entity_not_owned";
    if (settings && (!settings->valid() || entity->second.physics.mass <= 0))
        return "invalid_thermal_body";
    if (!settings) {
        removeThermal(id);
        wakeThermalJoints(id);
    } else {
        if (thermalBodies_.count(id)) return "thermal_body_already_configured";
        if (thermalBodies_.size() >= 64) return "thermal_body_limit";
        thermalBodies_.emplace(id, *settings);
        if (settings->strengthFactor() < 1) wakeThermalJoints(id);
    }
    return nullptr;
}
std::optional<ThermalBody> Server::thermal(const std::string &owner, EntityId id) const {
    const auto entity = world_.entities().find(id);
    const auto at = thermalBodies_.find(id);
    if (at == thermalBodies_.end() || entity == world_.entities().end() || entity->second.owner != owner)
        return {};
    return at->second;
}
const char *Server::linkHeat(const std::string &owner, EntityId a, EntityId b, double conductance) {
    if (a == b || !(conductance >= 0 && conductance <= 1e8))
        return "invalid_thermal_link";
    if (!thermal(owner, a) || !thermal(owner, b))
        return "thermal_bodies_not_owned";
    const BodyPair key = std::minmax(a, b);
    if (conductance == 0) {
        thermalLinks_.erase(key);
    } else {
        if (!thermalLinks_.count(key) && thermalLinks_.size() >= 128) return "thermal_link_limit";
        thermalLinks_.insert_or_assign(key, conductance);
    }
    return nullptr;
}
const char *Server::addHeat(const std::string &owner, EntityId id, double joules) {
    const auto current = thermal(owner, id);
    if (!current) return "thermal_body_not_owned";
    if (!std::isfinite(joules) || std::abs(joules) > 1e12) return "invalid_heat";
    auto &body = thermalBodies_.at(id);
    const double kelvin = body.kelvin + joules /
        (world_.entities().at(id).physics.mass * body.specificHeat);
    if (!(kelvin >= 0 && kelvin <= 5000)) return "thermal_temperature_limit";
    body.kelvin = kelvin;
    if (body.strengthFactor() != current->strengthFactor()) wakeThermalJoints(id);
    return nullptr;
}
double Server::thermalStrength(EntityId id) const {
    const auto at = thermalBodies_.find(id);
    return at == thermalBodies_.end() ? 1 : at->second.strengthFactor();
}
void Server::wakeThermalJoints(EntityId id) {
    for (const auto &[handle, joint] : joints_) {
        const auto &d = joint.description;
        if (!joint.state.broken && (d.structural || d.flexure) && (d.a == id || d.b == id)) {
            if (world_.entities().at(d.a).physics.isDynamic()) world_.wake(d.a);
            if (world_.entities().at(d.b).physics.isDynamic()) world_.wake(d.b);
        }
    }
}
void Server::removeThermal(EntityId id) {
    if (!thermalBodies_.erase(id)) return;
    for (auto &[pair, branch] : circuit_)
        if (branch.heatBody == id) branch.heatBody = 0;
    for (auto it = thermalLinks_.begin(); it != thermalLinks_.end();) {
        if (it->first.first == id || it->first.second == id) it = thermalLinks_.erase(it);
        else ++it;
    }
}
void Server::exchangeHeat(double dt) {
    std::set<EntityId> weakened;
    for (const auto &[pair, conductance] : thermalLinks_) {
        auto &a = thermalBodies_.at(pair.first);
        auto &b = thermalBodies_.at(pair.second);
        const double ca = world_.entities().at(pair.first).physics.mass * a.specificHeat;
        const double cb = world_.entities().at(pair.second).physics.mass * b.specificHeat;
        const double sa = a.strengthFactor(), sb = b.strengthFactor();
        // Exact two-body solution over this step, expressed as a shared energy transfer.
        const double inverseCapacity = 1. / ca + 1. / cb;
        const double energy = (a.kelvin - b.kelvin) *
            -std::expm1(-conductance * dt * inverseCapacity) / inverseCapacity;
        a.kelvin = std::clamp(a.kelvin - energy / ca, 0., 5000.);
        b.kelvin = std::clamp(b.kelvin + energy / cb, 0., 5000.);
        if (sa != a.strengthFactor()) weakened.insert(pair.first);
        if (sb != b.strengthFactor()) weakened.insert(pair.second);
    }
    for (auto id : weakened) wakeThermalJoints(id);
}
const char *Server::setCircuit(const std::string &owner, EntityId a, EntityId b, const CircuitBranch *branch) {
    const auto &entities = world_.entities();
    const auto first = entities.find(a), second = entities.find(b);
    if (a == b || owner.empty() || first == entities.end() || second == entities.end() ||
        first->second.owner != owner || second->second.owner != owner)
        return "circuit_endpoints_not_owned";
    const BodyPair key = std::minmax(a, b);
    if (!branch) {
        circuit_.erase(key);
        circuitSamples_.erase(key);
        return nullptr;
    }
    if (!branch->valid() || (branch->heatBody && !thermal(owner, branch->heatBody)))
        return "invalid_circuit_branch";
    if (!circuit_.count(key) && circuit_.size() >= 64) return "circuit_branch_limit";
    auto stored = *branch;
    if (a > b) stored.emf = -stored.emf;
    circuit_.insert_or_assign(key, stored);
    return nullptr;
}
std::optional<CircuitSample> Server::circuit(const std::string &owner, EntityId a, EntityId b) const {
    const BodyPair key = std::minmax(a, b);
    const auto entity = world_.entities().find(a);
    if (!circuit_.count(key) || entity == world_.entities().end() || entity->second.owner != owner)
        return {};
    const auto at = circuitSamples_.find(key);
    auto sample = at == circuitSamples_.end() ? CircuitSample{} : at->second;
    if (a > b) {
        sample.current = -sample.current;
        sample.voltage = -sample.voltage;
    }
    return sample;
}
void Server::removeCircuitBody(EntityId id) {
    for (auto it = circuit_.begin(); it != circuit_.end();) {
        const auto &[pair, branch] = *it;
        if (pair.first == id || pair.second == id) {
            circuitSamples_.erase(pair);
            it = circuit_.erase(it);
        } else {
            if (branch.heatBody == id) it->second.heatBody = 0;
            ++it;
        }
    }
}
void Server::solveCircuits(double dt) {
    if (circuit_.empty()) return;
    const auto &entities = world_.entities();
    std::set<BodyPair> joints;
    for (const auto &[handle, joint] : joints_)
        if (!joint.state.broken) joints.insert(std::minmax(joint.description.a, joint.description.b));
    std::map<EntityId, std::vector<EntityId>> adjacency;
    std::map<BodyPair, CircuitSample> samples;
    for (const auto &[pair, branch] : circuit_) {
        auto &sample = samples[pair];
        sample.closed = branch.enabled && (!branch.requiresJoint || joints.count(pair));
        if (sample.closed) {
            adjacency[pair.first].push_back(pair.second);
            adjacency[pair.second].push_back(pair.first);
        }
    }
    std::map<EntityId, double> potentials;
    for (const auto &[ground, neighbors] : adjacency) {
        if (!potentials.emplace(ground, 0.).second) continue;
        std::vector<EntityId> nodes{ground};
        for (std::size_t i = 0; i < nodes.size(); ++i)
            for (auto peer : adjacency.at(nodes[i]))
                if (potentials.emplace(peer, 0.).second) nodes.push_back(peer);
        const auto count = nodes.size() - 1;
        std::map<EntityId, std::size_t> row;
        for (std::size_t i = 0; i < count; ++i) row[nodes[i + 1]] = i;
        std::vector<std::vector<double>> matrix(count, std::vector<double>(count + 1));
        for (const auto &[pair, branch] : circuit_) {
            if (!samples.at(pair).closed) continue;
            const double g = 1 / branch.resistance;
            const auto a = row.find(pair.first), b = row.find(pair.second);
            if (a != row.end()) {
                matrix[a->second][a->second] += g;
                matrix[a->second][count] -= g * branch.emf;
                if (b != row.end()) matrix[a->second][b->second] -= g;
            }
            if (b != row.end()) {
                matrix[b->second][b->second] += g;
                matrix[b->second][count] += g * branch.emf;
                if (a != row.end()) matrix[b->second][a->second] -= g;
            }
        }
        // Grounding each connected component yields a positive-definite conductance matrix.
        for (std::size_t pivot = 0; pivot < count; ++pivot)
            for (std::size_t i = pivot + 1; i < count; ++i) {
                const double factor = matrix[i][pivot] / matrix[pivot][pivot];
                for (std::size_t j = pivot + 1; j <= count; ++j)
                    matrix[i][j] -= factor * matrix[pivot][j];
            }
        for (std::size_t i = count; i-- > 0;) {
            double rhs = matrix[i][count];
            for (std::size_t j = i + 1; j < count; ++j) rhs -= matrix[i][j] * potentials.at(nodes[j + 1]);
            potentials.at(nodes[i + 1]) = rhs / matrix[i][i];
        }
    }
    for (const auto &[pair, branch] : circuit_) {
        auto &sample = samples.at(pair);
        const auto &owner = entities.at(pair.first).owner;
        if (sample.closed) {
            sample.voltage = potentials.at(pair.first) - potentials.at(pair.second);
            sample.current = (sample.voltage + branch.emf) / branch.resistance;
            if (std::abs(sample.current) < 1e-8) sample.current = 0;
            sample.power = sample.current * sample.current * branch.resistance;
            if (branch.heatBody && sample.power > 0) {
                if (const auto target = thermal(owner, branch.heatBody)) {
                    const double capacity = entities.at(branch.heatBody).physics.mass * target->specificHeat;
                    const double transfer = std::min(sample.power * dt, capacity * (5000. - target->kelvin));
                    if (transfer > 0 && !addHeat(owner, branch.heatBody, transfer)) sample.heat = transfer / dt;
                }
            }
        }
        const auto old = circuitSamples_.find(pair);
        if (old != circuitSamples_.end() && old->second.closed && !sample.closed) {
            InteractionResult event;
            event.kind = "circuit_open";
            event.entity = pair.first;
            event.other = pair.second;
            event.values = {{"previous_current_a", old->second.current},
                            {"joint_disconnected", branch.enabled && branch.requiresJoint ? 1. : 0.}};
            publish(owner, std::move(event));
        }
    }
    circuitSamples_ = std::move(samples);
}
const char *Server::setFluid(const std::string &owner, EntityId id, const FluidVolume *volume) {
    const auto at = world_.entities().find(id);
    if (at == world_.entities().end() || owner.empty() || at->second.owner != owner)
        return "entity_not_owned";
    if (!volume) {
        removeFluid(id);
        return nullptr;
    }
    if (at->second.physics.isDynamic() || !volume->valid())
        return "invalid_fluid_volume";
    if (!fluidVolumes_.count(id) && fluidVolumes_.size() >= 16)
        return "fluid_volume_limit";
    fluidVolumes_.insert_or_assign(id, *volume);
    return nullptr;
}
std::optional<FluidSample> Server::fluid(const std::string &owner, EntityId id) const {
    const auto at = fluidSamples_.find(id);
    const auto entity = world_.entities().find(id);
    if (entity == world_.entities().end() || entity->second.owner != owner)
        return {};
    return at == fluidSamples_.end() ? std::optional<FluidSample>(FluidSample{}) : at->second;
}
void Server::removeFluid(EntityId id) {
    fluidVolumes_.erase(id);
    for (auto it = fluidSamples_.begin(); it != fluidSamples_.end();) {
        if (it->first != id && it->second.volume != id) { ++it; continue; }
        const auto e = world_.entities().find(it->first);
        if (e != world_.entities().end()) {
            InteractionResult event;
            event.kind = "fluid_exit";
            event.entity = it->first;
            event.other = it->second.volume;
            event.point = it->second.center;
            publish(e->second.owner, std::move(event));
        }
        it = fluidSamples_.erase(it);
    }
}
void Server::updateFluidVolumes(double dt) {
    if (fluidVolumes_.empty()) return;
    std::set<EntityId> legacy;
    for (const auto &[handle, model] : models_)
        if (model.model == "core:buoyancy" || model.model == "core:fluid_resistance") legacy.insert(model.entity);
    const auto &entities = world_.entities();
    const auto gravity = backend_->gravity();
    std::map<EntityId, FluidSample> next;
    const auto coverage = [](double lo, double hi, double min, double max) {
        return std::max(0., std::min(hi, max) - std::max(lo, min)) / std::max(hi - lo, 1e-9);
    };
    for (const auto &[id, body] : entities) {
        if (!body.physics.isDynamic() || legacy.count(id)) continue;
        const auto info = backend_->info(id);
        FluidSample best;
        for (const auto &[volumeId, volume] : fluidVolumes_) {
            const auto &anchor = entities.at(volumeId);
            if (anchor.owner != body.owner) continue;
            const auto lo = add(anchor.position, volume.minimum), hi = add(anchor.position, volume.maximum);
            if (info.boundsMin.y >= hi.y || info.boundsMax.y <= lo.y) continue;
            const double horizontal = coverage(info.boundsMin.x, info.boundsMax.x, lo.x, hi.x) *
                                      coverage(info.boundsMin.z, info.boundsMax.z, lo.z, hi.z);
            if (horizontal <= 0) continue;
            const auto top = backend_->info(id, hi.y);
            const auto bottom = info.boundsMin.y < lo.y ? backend_->info(id, lo.y) : BodyInfo{};
            const double submerged = top.submergedVolume - bottom.submergedVolume;
            if (submerged <= 1e-9 || top.totalVolume <= 0) continue;
            const double ratio = std::clamp(horizontal * submerged / top.totalVolume, 0., 1.);
            if (ratio <= std::max(best.fraction, 1e-4)) continue;
            auto center = sub(mul(top.buoyancyCenter, top.submergedVolume),
                              mul(bottom.buoyancyCenter, bottom.submergedVolume));
            center = mul(center, 1 / submerged);
            if (validPosition(center))
                best = {volumeId, ratio, center};
        }
        if (!best.volume) continue;
        next.emplace(id, best);
        const auto &volume = fluidVolumes_.at(best.volume);
        const auto lift = mul(gravity, -info.gravityFactor * volume.density * body.physics.volume * best.fraction);
        const double drag = -std::expm1(-volume.drag * best.fraction * dt);
        const auto flowForce = mul(sub(volume.flow, body.velocity), body.physics.mass * drag / dt);
        if (length(lift) > 1e-8) backend_->force(id, {lift, best.center, true});
        if (length(flowForce) > 1e-8) backend_->force(id, {flowForce});
        if (const auto t = thermal(body.owner, id); t && volume.cooling > 0) {
            const double fraction = -std::expm1(-volume.cooling * best.fraction * dt);
            auto &temperature = thermalBodies_.at(id);
            temperature.kelvin += (volume.temperature - temperature.kelvin) * fraction;
            if (temperature.strengthFactor() != t->strengthFactor()) wakeThermalJoints(id);
        }
    }
    const auto emit = [&](EntityId id, const FluidSample &sample, const char *kind) {
        InteractionResult event;
        event.kind = kind;
        event.entity = id;
        event.other = sample.volume;
        event.point = sample.center;
        event.values = {{"submerged_fraction", sample.fraction}};
        publish(entities.at(id).owner, std::move(event));
    };
    for (const auto &[id, prior] : fluidSamples_)
        if (!next.count(id) || next.at(id).volume != prior.volume) emit(id, prior, "fluid_exit");
    for (const auto &[id, sample] : next)
        if (!fluidSamples_.count(id) || fluidSamples_.at(id).volume != sample.volume) emit(id, sample, "fluid_enter");
    fluidSamples_ = std::move(next);
}
void Server::beforeStep(double dt) {
    if (!backend_ || !std::isfinite(dt) || dt <= 0 || dt > .05)
        return;
    if (pending_)
        throw std::runtime_error("physics_step_not_finished");
    dt_ = dt;
    ++tick_;
    time_ += dt;
    if (pendingSave_) {
        auto saved = std::move(*pendingSave_);
        pendingSave_.reset();
        for (const auto &m : saved.models) {
            auto result = addModel(m.owner, m.entity, m.model, m.parameters);
            if (result) {
                auto model = registry_.get(m.model);
                auto transient = models_.at(result.handle).state.values.find("joint_handle");
                double joint =
                    transient == models_.at(result.handle).state.values.end() ? 0 : transient->second;
                if (!model->restore(m.state, models_.at(result.handle).state)) {
                    InteractionResult e;
                    e.kind = "restore_state_rejected";
                    e.entity = m.entity;
                    publish(m.owner, std::move(e));
                }
                if (joint)
                    models_.at(result.handle).state.values["joint_handle"] = joint;
            }
        }
        for (const auto &[id, state] : saved.thermalBodies) {
            const auto entity = world_.entities().find(id);
            if (entity != world_.entities().end() && !thermalBodies_.count(id))
                setThermal(entity->second.owner, id, &state);
        }
        for (const auto &[id, volume] : saved.fluidVolumes) {
            const auto entity = world_.entities().find(id);
            if (entity != world_.entities().end()) setFluid(entity->second.owner, id, &volume);
        }
        for (const auto &[pair, conductance] : saved.thermalLinks) {
            const auto entity = world_.entities().find(pair.first);
            if (entity != world_.entities().end())
                linkHeat(entity->second.owner, pair.first, pair.second, conductance);
        }
        for (const auto &j : saved.joints) {
            const auto restored = createJointImpl(j.owner, j.description, true);
            if (restored && j.description.structural && j.description.structural->fatigueCyclesAtLimit > 0 &&
                j.fatigue.valid())
                joints_.at(restored.handle).fatigue = j.fatigue;
        }
        for (const auto &[pair, branch] : saved.circuit) {
            const auto entity = world_.entities().find(pair.first);
            if (entity != world_.entities().end()) setCircuit(entity->second.owner, pair.first, pair.second, &branch);
        }
        for (auto release : saved.contactReleases) {
            auto missing = [&](EntityId id) { return !world_.get(id); };
            release.members.erase(std::remove_if(release.members.begin(), release.members.end(), missing),
                                  release.members.end());
            release.pending.erase(std::remove_if(release.pending.begin(), release.pending.end(), missing),
                                  release.pending.end());
            if (!release.pending.empty() && backend_->separateContacts(release.members))
                contactReleases_.push_back(std::move(release));
        }
        for (const auto &d : saved.debris)
            if (body(d.first) && std::isfinite(d.second) && d.second > 0 && d.second <= 120)
                debris_[d.first] = d.second;
        for (auto &[id, cut] : saved.sheetCuts) {
            const auto target = world_.get(id, cut.owner);
            if (target && target->sheet && !target->sheet->dynamic)
                sheetCuts_.try_emplace(id, std::move(cut));
        }
        for (auto &piece : saved.deferredSheets)
            if (world_.isPrefabAvailable(piece.prefab)) deferredSheets_.push_back(std::move(piece));
    }
    solveCircuits(dt);
    exchangeHeat(dt);
    updateFluidVolumes(dt);
    updateContactReleases(dt);
    for (const auto &command : commands_)
        if (world_.get(command.first))
            backend_->force(command.first, command.second);
    commands_.clear();
    commandCounts_.clear();
    std::vector<Handle> order;
    for (const auto &m : models_)
        order.push_back(m.first);
    std::stable_sort(order.begin(), order.end(), [&](auto a, auto b) {
        auto x = registry_.get(models_.at(a).model), y = registry_.get(models_.at(b).model);
        return (x ? x->definition().order : 1000) < (y ? y->definition().order : 1000);
    });
    for (auto h : order) {
        auto &m = models_.at(h);
        auto model = registry_.get(m.model);
        if (!model || model->definition().domain != "force")
            continue;
        auto b = body(m.entity);
        if (!b)
            continue;
        bool wet = m.model == "core:buoyancy" || m.model == "core:fluid_resistance";
        double level = wet ? number(m.parameters, "water_level") : 0;
        if (!wet && (m.model == "core:aerodynamic_drag" || m.model == "core:aerodynamic_lift"))
            for (const auto &peer : models_)
                if (peer.second.entity == m.entity &&
                    (peer.second.model == "core:fluid_resistance" || peer.second.model == "core:buoyancy")) {
                    wet = true;
                    level = number(peer.second.parameters, "water_level");
                    break;
                }
        auto c = context(*b, level, wet);
        if (const auto sample = fluidSamples_.find(m.entity); sample != fluidSamples_.end()) {
            c.submergedVolume = sample->second.fraction * b->volume;
            c.buoyancyCenter = sample->second.center;
        }
        auto r = model->evaluate(c, m.parameters, m.state);
        if (r.forces.size() > 16)
            throw std::runtime_error("native_model_result_budget");
        for (const auto &f : r.forces)
            if (finiteVector(f.value) && validPosition(f.point) && length(f.value) < 1e12)
                backend_->force(m.entity, f);
            else
                throw std::runtime_error("native_model_nonfinite_force");
    }
    if (backend_->supportsContactPolicy())
        configureContacts();
    backend_->beforeStep(dt);
    pending_ = true;
    bool capture = false;
    for (const auto &m : models_) {
        auto def = registry_.get(m.second.model);
        capture |= def && (def->definition().domain == "analysis" || def->definition().domain == "damage");
    }
    backend_->captureContacts(capture);
}
void Server::afterStep() {
    if (!pending_ || !backend_)
        return;
    pending_ = false;
    std::vector<std::tuple<Handle, unsigned, bool>> fractures;
    if (backend_->supportsContactPolicy())
        updateSlidingContacts(backend_->takeSlidingContacts());
    auto contacts = backend_->interactions();
    using Pair = std::pair<EntityId, EntityId>;
    auto pairOf = [](const ContactSample &c) { return std::minmax(c.a, c.b); };
    std::map<Pair, double> pairWeights;
    std::map<Pair, unsigned> recipients;
    std::map<ImpactEnergyLedger *, double> totalWeights;
    std::map<Handle, std::shared_ptr<ImpactEnergyLedger>> fractureLedgers;
    std::map<ImpactEnergyLedger *, std::set<std::string>> ledgerOwners;
    for (const auto &c : contacts) {
        if (!c.energy) continue;
        Pair pair = pairOf(c);
        if (pairWeights.count(pair)) continue; // One event per pair/model, not per manifold.
        unsigned count = 0;
        for (const auto &entry : models_) {
            const auto &m = entry.second;
            if (m.entity != c.a && m.entity != c.b) continue;
            const auto model = registry_.get(m.model);
            if (model && model->definition().domain == "damage") ++count;
        }
        const double weight = count ? c.normalImpulse * std::max(0., dot(c.relativeVelocity, c.normal)) : 0;
        pairWeights[pair] = weight;
        recipients[pair] = count;
        totalWeights[c.energy.get()] += weight;
    }
    std::set<std::tuple<Handle, EntityId, EntityId>> seen;
    std::vector<Handle> order;
    for (const auto &m : models_)
        order.push_back(m.first);
    std::stable_sort(order.begin(), order.end(), [&](auto a, auto b) {
        auto x = registry_.get(models_.at(a).model), y = registry_.get(models_.at(b).model);
        return (x ? x->definition().order : 1000) < (y ? y->definition().order : 1000);
    });
    unsigned processed = 0;
    for (const auto &contact : contacts) {
        if (processed++ >= 64) {
            ++dropped_;
            continue;
        }
        for (auto handle : order) {
            auto &m = models_.at(handle);
            if (m.entity != contact.a && m.entity != contact.b)
                continue;
            auto model = registry_.get(m.model);
            if (!model || model->definition().domain == "force" || model->definition().domain == "adapter")
                continue;
            if (!seen.emplace(m.handle, std::min(contact.a, contact.b), std::max(contact.a, contact.b)).second)
                continue;
            auto b = body(m.entity);
            if (!b)
                continue;
            auto other = body(m.entity == contact.a ? contact.b : contact.a);
            BodySample external;
            if (!other) {
                external.material = {0, 0, 0, 0, 0, false, {}};
                external.physics.motion = BodyMotion::staticBody;
                external.mass = 0;
                external.id = 0;
                other = external;
            }
            auto c = context(*b);
            c.other = &*other;
            c.contact = &contact;
            if (contact.energy) {
                Pair pair = pairOf(contact);
                c.damageEnergyShare = contact.energy->available() * pairWeights[pair] /
                    std::max(1e-12, totalWeights[contact.energy.get()]) / std::max(1u, recipients[pair]);
                ledgerOwners[contact.energy.get()].insert(m.owner);
            }
            auto r = model->evaluate(c, m.parameters, m.state);
            for (auto &e : r.events) {
                e.model = m.handle;
                const auto &entities = world_.entities();
                const auto actor = entities.find(e.entity), partner = entities.find(e.other);
                if (actor != entities.end() && world_.materials().exists(actor->second.material.id))
                    e.material = actor->second.material.id;
                if (partner != entities.end() && world_.materials().exists(partner->second.material.id))
                    e.otherMaterial = partner->second.material.id;
                publish(m.owner, std::move(e));
            }
            if (r.fracture) {
                fractures.emplace_back(m.handle, r.fractureZone, false);
                fractureLedgers[m.handle] = contact.energy;
            } else if (r.spall) {
                fractures.emplace_back(m.handle, r.spallZone, true);
                fractureLedgers[m.handle] = contact.energy;
            }
        }
    }
    for (auto &j : joints_)
        if (!j.second.state.broken) {
            auto state = backend_->jointState(j.first, dt_);
            const auto &d = j.second.description;
            const bool legacyBreak = (d.breakForce > 0 && state.force > d.breakForce) ||
                                     (d.breakTorque > 0 && state.torque > d.breakTorque);
            bool sectionFailed = false;
            double completedFatiguePeak = 0;
            auto &fatigue = j.second.fatigue;
            if (d.structural && state.axialForce) {
                StructuralLoad load;
                load.stress = *state.axialForce / d.structural->area;
                if (const auto *material = world_.materials().physical(d.structural->material)) {
                    const auto strength = material->mechanics.find(
                        load.stress < 0 ? "compressive_strength" : "tensile_strength");
                    if (strength != material->mechanics.end()) {
                        load.strength = strength->second * std::min(thermalStrength(d.a), thermalStrength(d.b));
                        sectionFailed = std::abs(load.stress) > *load.strength;
                    }
                    if (!sectionFailed && d.structural->fatigueCyclesAtLimit > 0) {
                        const double utilization = load.strength ? load.stress / *load.strength : 0;
                        completedFatiguePeak = fatigue.sample(utilization, d.structural->fatigueCyclesAtLimit);
                    }
                }
                state.structural = load;
            }
            if (d.flexure && state.jointMoment) {
                if (const auto frame = backend_->flexureFrame(j.first)) {
                    const auto &section = *d.flexure;
                    const auto moment = *state.jointMoment;
                    FlexureLoad load;
                    load.twistMoment = dot(moment, frame->axis);
                    load.bendingMoment = length(sub(moment, mul(frame->axis, load.twistMoment)));
                    constexpr double pi = 3.141592653589793;
                    const double sectionFactor = pi * section.radius * section.radius * section.radius;
                    load.bendingStress = 4 * load.bendingMoment / sectionFactor;
                    load.shearStress = 2 * load.twistMoment / sectionFactor;
                    load.equivalentStress = std::hypot(load.bendingStress, std::sqrt(3.) * load.shearStress);
                    if (const auto *material = world_.materials().physical(section.material)) {
                        const auto strength = material->mechanics.find("yield_strength");
                        if (strength != material->mechanics.end()) {
                            load.yieldStrength = strength->second * std::min(thermalStrength(d.a), thermalStrength(d.b));
                            const double excess = std::clamp(load.equivalentStress / *load.yieldStrength - 1., 0., 1.);
                            const double angle = std::min(section.plasticLimit - frame->plasticTravel,
                                                          section.plasticRate * dt_ * excess);
                            if (!legacyBreak && angle >= 1e-7 && backend_->advanceFlexure(j.first, mul(normalized(moment), angle))) {
                                state.plasticTravel += angle;
                                state.yielding = true;
                                if (!j.second.state.yielding) {
                                    InteractionResult e;
                                    e.kind = "joint_yield";
                                    e.entity = d.a;
                                    e.other = d.b;
                                    e.model = j.first;
                                    e.material = section.material;
                                    e.values = {{"bending_moment_nm", load.bendingMoment}, {"twist_moment_nm", load.twistMoment},
                                                {"equivalent_stress_pa", load.equivalentStress}, {"yield_strength_pa", *load.yieldStrength}};
                                    publish(j.second.owner, std::move(e));
                                }
                            }
                        }
                    }
                    state.flexure = load;
                }
            }
            j.second.state = state;
            const bool fatigueFailed = fatigue.damage >= 1;
            if (state.exists && (sectionFailed || fatigueFailed || legacyBreak)) {
                j.second.state.broken = true;
                auto &retired = j.second.state.breakEnergy;
                retired.recorded = true;
                retired.tick = tick_;
                // Sampled after the final solve, before removal; never reuse U_before.
                // Optional recoil spends only this retired store, never the contact ledger.
                retired.available = (d.kind == "spring" || d.kind == "distance") &&
                    state.energy.available && std::isfinite(state.energy.potentialAfter) &&
                    state.energy.potentialAfter >= 0 && std::isfinite(state.energy.stiffness) &&
                    state.energy.stiffness > 0;
                if (retired.available) {
                    retired.retiredPotential = state.energy.potentialAfter;
                    if (d.breakMotionFraction > 0)
                        retired.release = backend_->releaseJointEnergy(j.first,retired.retiredPotential*d.breakMotionFraction);
                    retired.unresolvedLoss = retired.retiredPotential-retired.release.motion;
                } else if (d.breakMotionFraction > 0)
                    retired.release.status = JointReleaseStatus::unsupported;
                backend_->removeJoint(j.first);
                if (retired.release.status == JointReleaseStatus::applied) {
                    world_.synchronizePhysics(d.a);world_.synchronizePhysics(d.b);
                }
                InteractionResult event;
                event.kind = "joint_broken";
                event.entity = d.a;
                event.other = d.b;
                event.model = j.first;
                event.values = {{"force", state.force}, {"torque", state.torque},
                    {"break_energy_available", retired.available ? 1. : 0.},
                    {"break_energy_estimated", 1.}, {"break_retired_potential", retired.retiredPotential},
                    {"break_unresolved_loss", retired.unresolvedLoss}, {"break_released_motion", retired.release.motion},
                    {"break_requested_motion",retired.release.requested},{"break_release_status",double(retired.release.status)},
                    {"break_release_impulse",retired.release.impulse},{"break_kinetic_before",retired.release.kineticBefore},
                    {"break_kinetic_after",retired.release.kineticAfter},
                    {"break_support_impulse_x",retired.release.supportImpulse.x},
                    {"break_support_impulse_y",retired.release.supportImpulse.y},
                    {"break_support_impulse_z",retired.release.supportImpulse.z},
                    {"break_fracture_work", 0.}, {"break_damage_allocation", 0.}};
                if (state.structural) {
                    event.material = d.structural->material;
                    event.values["axial_force_n"] = *state.axialForce;
                    event.values["axial_stress_pa"] = state.structural->stress;
                    event.values["area_m2"] = d.structural->area;
                    if (state.structural->strength)
                        event.values["strength_pa"] = *state.structural->strength;
                    if (sectionFailed)
                        event.values["structural_failure"] = state.structural->stress < 0 ? -1. : 1.;
                    if (d.structural->fatigueCyclesAtLimit > 0)
                        event.values["fatigue_damage"] = fatigue.damage;
                    if (fatigueFailed) {
                        event.values["fatigue_failure"] = 1.;
                        event.values["fatigue_peak_utilization"] = completedFatiguePeak;
                    }
                }
                publish(j.second.owner, std::move(event));
            }
        }
    for (const auto &f : fractures) {
        fractureEnergy_ = fractureLedgers[std::get<0>(f)];
        fracture(std::get<0>(f), std::get<1>(f), std::get<2>(f));
        fractureEnergy_.reset();
    }
    // Publish after debris creation, when actual linear + angular release is known.
    for (const auto &entry : ledgerOwners)
        for (const auto &owner : entry.second) {
            InteractionResult event;
            event.kind = "impact_energy";
            event.values = entry.first->values();
            publish(owner, std::move(event));
        }
    std::vector<EntityId> expired;
    for (auto &d : debris_)
        if ((d.second -= dt_) <= 0)
            expired.push_back(d.first);
    for (auto id : expired) {
        debris_.erase(id);
        world_.remove(id);
    }
    updateSheetCuts();
}
void Server::rejectFractureBudget(Handle h, bool partial, unsigned requested, unsigned available) {
    auto &model = models_.at(h);
    model.state.values[partial ? "spalled" : "fractured"] = 0;
    InteractionResult event;
    event.kind = "fracture_budget_exceeded";
    event.entity = model.entity;
    event.model = h;
    event.values = {{"requested_debris", double(requested)}, {"available_debris", double(available)},
                    {"existing_debris", double(debris_.size())}};
    publish(model.owner, std::move(event));
}
void Server::fracture(Handle h, unsigned zone, bool partial) {
    if (auto m = models_.find(h);
        m != models_.end() && text(m->second.parameters, "fragment_pattern") == "prepared") {
        fracturePrepared(h, zone, partial);
        return;
    }
    auto i = models_.find(h);
    if (i == models_.end())
        return;
    const auto model = i->second;
    auto source = world_.get(model.entity);
    if (!source)
        return;
    const auto &box = source->physics.colliders[0];
    const int nx = int(number(model.parameters, "cells_x")), ny = int(number(model.parameters, "cells_y"));
    const bool chipped = text(model.parameters, "fragment_pattern") == "edge_chips";
    const unsigned extra = partial ? 9 : chipped ? 8 : 0;
    const auto budget = std::size_t(number(model.parameters, "debris_budget"));
    const auto available = budget - std::min(budget, debris_.size());
    const unsigned moving = partial ? 8 : chipped ? 9 : 1;
    if (moving > available || std::size_t(nx * ny) + extra > world_.physicalSpawnSlots(model.entity)) {
        rejectFractureBudget(h, partial, moving, unsigned(available));
        return;
    }
    struct Piece {
        std::string prefab;
        Position position, direction;
        bool detached;
    };
    std::vector<Piece> pieces;
    const Position normal{model.state.values.at("normal_x"), model.state.values.at("normal_y"),
                          model.state.values.at("normal_z")};
    Position opening;
    auto addPiece = [&](const char *key, Position local, bool detached, Position spread = Position{}) {
        pieces.push_back({text(model.parameters, key), add(source->position, rotate(source->rotation, local)),
                          normalized(add(normal, rotate(source->rotation, spread))), detached});
    };
    for (int y = 0; y < ny; ++y)
        for (int x = 0; x < nx; ++x) {
            const bool detached = unsigned(y * nx + x) == zone;
            Position center{box.offset.x - box.size.x * .5 + (x + .5) * box.size.x / nx,
                            box.offset.y - box.size.y * .5 + (y + .5) * box.size.y / ny, box.offset.z};
            if (!detached) {
                addPiece("static_fragment", center, false);
                continue;
            }
            opening = add(source->position, rotate(source->rotation, center));
            if (!chipped) {
                addPiece("dynamic_fragment", center, true);
                continue;
            }
            // This 3x3 partition exactly tiles the detached cell. No extra material
            // is invented for the smaller chips. The centre is the large fragment.
            const double w = box.size.x / nx, hh = box.size.y / ny,
                         r = number(model.parameters, "border_fraction");
            const double depth =
                partial ? box.size.z * number(model.parameters, "spall_depth_fraction") : box.size.z;
            const double side = unrotate(source->rotation, normal).z > 0 ? -1 : 1;
            if (partial) {
                Position backing = center;
                backing.z -= side * depth * .5;
                addPiece("spall_backing_fragment", backing, false);
                center.z += side * (box.size.z - depth) * .5;
            }
            const double widths[3] = {w * r, w * (1 - 2 * r), w * r},
                         heights[3] = {hh * r, hh * (1 - 2 * r), hh * r};
            double py = -hh * .5;
            for (int cy = 0; cy < 3; ++cy) {
                double px = -w * .5;
                for (int cx = 0; cx < 3; ++cx) {
                    const bool middle = cx == 1 && cy == 1;
                    const auto key = middle    ? (partial ? "spall_center_fragment" : "dynamic_fragment")
                                     : cx == 1 ? (partial ? "spall_edge_x_fragment" : "chip_edge_x_fragment")
                                     : cy == 1 ? (partial ? "spall_edge_y_fragment" : "chip_edge_y_fragment")
                                               : (partial ? "spall_corner_fragment" : "chip_corner_fragment");
                    const Position offset{px + widths[cx] * .5, py + heights[cy] * .5, 0};
                    if (partial && !middle) {
                        // Surface chips leave the impact face. The backing and
                        // central patch stay attached and continue blocking rays/bodies.
                        auto direction = normalized(add(
                            mul(normal, -1), rotate(source->rotation, {(cx - 1) * .35, (cy - 1) * .35, 0})));
                        pieces.push_back(
                            {text(model.parameters, key),
                             add(source->position, rotate(source->rotation, add(center, offset))), direction,
                             true});
                    } else
                        addPiece(key, add(center, offset), !partial || !middle,
                                 {(cx - 1) * .35, (cy - 1) * .35, 0});
                    px += widths[cx];
                }
                py += heights[cy];
            }
        }
    for (const auto &p : pieces)
        if (!validPosition(p.position))
            return;
    const double border = number(model.parameters, "border_fraction");
    const double detachedFraction =
        partial ? number(model.parameters, "spall_depth_fraction") * (1 - (1 - 2 * border) * (1 - 2 * border))
                : 1;
    const double detachedMass = source->physics.mass / (nx * ny) * detachedFraction;
    const double energy = std::min(fractureEnergy_ ? fractureEnergy_->motionAllowance() : 0.,
                          std::max(0., model.state.values.at("release_energy")) *
                          (partial ? number(model.parameters, "spall_energy_fraction") : 1));
    const double impulse =
        std::min(model.state.values.at("release_impulse"), std::sqrt(2 * detachedMass * energy));
    const double speed = impulse / std::max(detachedMass, 1e-9);
    world_.remove(model.entity, model.owner);
    unsigned detachedCount = 0;
    for (const auto &p : pieces) {
        auto spawned = world_.spawn({p.prefab, p.position, model.owner});
        if (!spawned)
            throw std::runtime_error("fracture_spawn_failed");
        world_.setRotation(spawned.id, source->rotation, model.owner);
        if (auto error = world_.setMaterial(spawned.id, source->material, model.owner))
            throw std::runtime_error(error);
        if (p.detached) {
            ++detachedCount;
            debris_[spawned.id] = number(model.parameters, "debris_lifetime");
            const double mass = world_.get(spawned.id)->physics.mass;
            Force f;
            f.value = mul(p.direction, mass * speed);
            f.impulse = true;
            backend_->force(spawned.id, f);
        }
    }
    InteractionResult event;
    event.kind = partial ? "spall" : "fracture";
    event.entity = model.entity;
    event.point = opening;
    event.normal = normal;
    event.values = {{"fragments", double(pieces.size())},
                    {"detached_fragments", double(detachedCount)},
                    {"zone", double(zone)},
                    {"hole", partial ? 0. : 1.},
                    {"max_damage", model.state.values.at("max_damage")},
                    {"x", opening.x},
                    {"y", opening.y},
                    {"z", opening.z},
                    {"detached_mass", detachedMass},
                    {"release_energy", .5 * detachedMass * speed * speed}};
    if (fractureEnergy_) {
        fractureEnergy_->motion(event.values.at("release_energy"));
        const auto audit = fractureEnergy_->values();
        event.values.insert(audit.begin(), audit.end());
    }
    publish(model.owner, std::move(event));
}
void Server::fracturePrepared(Handle handle, unsigned zone, bool partial) {
    const auto at = models_.find(handle);
    if (at == models_.end())
        return;
    const auto model = at->second;
    const auto source = world_.get(model.entity);
    if (!source)
        return;
    const auto *prefab = world_.prefabs().find(source->prefabId);
    if (!prefab)
        return;
    const auto &recipes = prefab->fracture;
    const Position hitLocal{model.state.values.at("hit_local_x"), model.state.values.at("hit_local_y"),
                            model.state.values.at("hit_local_z")};
    const Position normal{model.state.values.at("normal_x"), model.state.values.at("normal_y"),
                          model.state.values.at("normal_z")};
    const double radius = .4 + .65 * std::sqrt(model.state.values.at("max_damage"));
    std::vector<bool> detached(recipes.size(), false), damaged(recipes.size(), false),
        supported(recipes.size(), false);
    std::size_t nearest = 0;
    double best = 1e30;
    for (std::size_t i = 0; i < recipes.size(); ++i) {
        const auto delta = sub(recipes[i].position, hitLocal);
        const auto distance = std::hypot(delta.x, delta.y);
        if (distance < best) {
            best = distance;
            nearest = i;
        }
        const auto localDamage = model.state.zones[recipes[i].zone];
        damaged[i] = distance < radius &&
                     (localDamage >= number(model.parameters, "crack_threshold") || recipes[i].zone == zone);
    }
    damaged[nearest] = true;
    detached = damaged;
    if (!partial) {
        std::vector<std::size_t> frontier;
        for (std::size_t i = 0; i < recipes.size(); ++i)
            if (!detached[i] && recipes[i].anchored) {
                supported[i] = true;
                frontier.push_back(i);
            }
        for (std::size_t k = 0; k < frontier.size(); ++k)
            for (auto neighbor : recipes[frontier[k]].neighbors)
                if (!detached[neighbor] && !supported[neighbor]) {
                    supported[neighbor] = true;
                    frontier.push_back(neighbor);
                }
        for (std::size_t i = 0; i < recipes.size(); ++i)
            if (!supported[i])
                detached[i] = true;
    }
    const auto requested = std::size_t(std::count(detached.begin(), detached.end(), true));
    const auto budget = std::size_t(number(model.parameters, "debris_budget"));
    const auto available = budget - std::min(budget, debris_.size());
    const auto entitySlots = world_.physicalSpawnSlots(source->id);
    const auto sourceModels = std::count_if(models_.begin(), models_.end(),
        [&](const auto &entry) { return entry.second.entity == source->id; });
    const auto modelSlots = 256 - (models_.size() - sourceModels);
    std::size_t movingBodies = requested, bodyCount = recipes.size() + (partial ? requested : 0);
    const auto fits = [&] { return movingBodies <= available && movingBodies <= modelSlots && bodyCount <= entitySlots; };
    std::vector<bool> grouped(recipes.size());
    std::vector<const FractureGroupRecipe *> groups;
    if (!partial) {
        for (const auto &group : prefab->fractureGroups) {
            if (fits())
                break;
            if (std::all_of(group.members.begin(), group.members.end(), [&](auto i) { return detached[i]; })) {
                groups.push_back(&group);
                const auto saved = group.members.size() - 1;
                movingBodies -= saved;
                bodyCount -= saved;
                for (auto index : group.members)
                    grouped[index] = true;
            }
        }
    }
    if (!fits()) {
        rejectFractureBudget(handle, partial, unsigned(requested), unsigned(std::min(available, modelSlots)));
        return;
    }
    struct Piece {
        std::string prefab;
        Position local;
        bool moving, energized;
    };
    std::vector<Piece> pieces;
    const double thickness = source->physics.colliders.front().size.z;
    const double depth = thickness * number(model.parameters, "spall_depth_fraction");
    const double side = unrotate(source->rotation, normal).z > 0 ? -1 : 1;
    for (std::size_t i = 0; i < recipes.size(); ++i) {
        if (grouped[i])
            continue;
        const auto &r = recipes[i];
        if (partial && detached[i]) {
            auto backing = r.position, face = r.position;
            backing.z -= side * depth * .5;
            face.z += side * (thickness - depth) * .5;
            pieces.push_back({r.backing, backing, false, false});
            pieces.push_back({r.surface, face, true, true});
        } else
            pieces.push_back({detached[i] ? r.detached : r.fixed, r.position, detached[i], damaged[i]});
    }
    for (const auto *group : groups) {
        const bool driven = std::any_of(group->members.begin(), group->members.end(),
                                        [&](auto i) { return damaged[i]; });
        pieces.push_back({group->detached, group->position, true, driven});
    }
    for (const auto &p : pieces)
        if (!validPosition(add(source->position, rotate(source->rotation, p.local))))
            return;
    const double energy = std::min(fractureEnergy_ ? fractureEnergy_->motionAllowance() : 0.,
                          std::max(0., model.state.values.at("release_energy")) *
                          (partial ? number(model.parameters, "spall_energy_fraction") : 1));
    double drivenMass = 0, detachedMass = 0;
    unsigned detachedCount = 0, looseCount = 0;
    for (const auto &p : pieces)
        if (p.moving) {
            const auto volume = world_.prefabs().find(p.prefab)->physics.volume;
            const auto mass = source->physics.mass * volume / source->physics.volume;
            detachedMass += mass;
            if (p.energized)
                drivenMass += mass;
            else
                ++looseCount;
        }
    const auto speed = std::sqrt(2 * energy / std::max(drivenMass, 1e-9));
    world_.remove(source->id, model.owner);
    struct Impulse {
        EntityId id;
        Force command;
        double linearEnergy, angularEnergy;
    };
    Save::ContactRelease release;
    release.origin = source->position;
    release.normal = mul(normal, partial ? -1 : 1);
    release.halfDepth = thickness * .5;
    release.remaining = 1;
    std::vector<Impulse> impulses;
    double linearEnergy = 0, angularEnergy = 0, impulseSum = 0;
    for (const auto &p : pieces) {
        const auto pos = add(source->position, rotate(source->rotation, p.local));
        auto body = world_.spawn({p.prefab, pos, model.owner});
        if (!body)
            throw std::runtime_error("fracture_spawn_failed");
        world_.setRotation(body.id, source->rotation, model.owner);
        auto material = source->material;
        if (material.overrides.mass)
            material.overrides.mass =
                source->physics.mass * world_.get(body.id)->physics.volume / source->physics.volume;
        if (auto error = world_.setMaterial(body.id, material, model.owner))
            throw std::runtime_error(error);
        release.members.push_back(body.id);
        if (p.moving)
            release.pending.push_back(body.id);
        if (!p.moving)
            continue;
        ++detachedCount;
        debris_[body.id] = number(model.parameters, "debris_lifetime");
        // Persist the solver settings and inertia together with real debris.
        // Fracture-sibling contacts are handled separately during crack opening.
        auto rigid = addModel(model.owner, body.id, "core:rigid_body",
                              {{"ccd", false},
                               {"quality", std::string("advanced")},
                               {"linear_damping", .035},
                               {"angular_damping", .15}});
        if (!rigid)
            throw std::runtime_error(rigid.error);
        if (!p.energized)
            continue;
        const auto b = this->body(body.id);
        if (!b)
            throw std::runtime_error("fracture_body_missing");
        const auto delta = sub(p.local, hitLocal);
        Force force;
        force.impulse = true;
        force.atPoint = true;
        const double attenuation = .55 + .45 / (1 + std::hypot(delta.x, delta.y));
        const auto radial = rotate(source->rotation, normalized({delta.x, delta.y, 0}));
        const auto direction = normalized(add(release.normal, mul(radial, .12)));
        force.value = mul(direction, b->mass * speed * attenuation);
        const auto &shape = b->physics.colliders.front();
        const auto offset =
            rotate(source->rotation, {std::clamp(-delta.x, -shape.size.x * .08, shape.size.x * .08),
                                      std::clamp(-delta.y, -shape.size.y * .08, shape.size.y * .08), 0});
        force.point = add(b->centerOfMass, offset);
        const auto angular = cross(offset, force.value);
        const auto &m = b->inverseInertia;
        const Position inv{m[0] * angular.x + m[1] * angular.y + m[2] * angular.z,
                           m[3] * angular.x + m[4] * angular.y + m[5] * angular.z,
                           m[6] * angular.x + m[7] * angular.y + m[8] * angular.z};
        const double le = .5 * dot(force.value, force.value) / b->mass,
                     ae = std::max(0., .5 * dot(angular, inv));
        linearEnergy += le;
        angularEnergy += ae;
        impulseSum += length(force.value);
        impulses.push_back({body.id, force, le, ae});
    }
    if (!backend_->separateContacts(release.members))
        throw std::runtime_error("fracture_contact_release_unavailable");
    contactReleases_.push_back(std::move(release));
    const double scale = std::min({1., std::sqrt(energy / std::max(linearEnergy + angularEnergy, 1e-9)),
                                   model.state.values.at("release_impulse") / std::max(impulseSum, 1e-9)});
    for (auto &impulse : impulses) {
        impulse.command.value = mul(impulse.command.value, scale);
        backend_->force(impulse.id, impulse.command);
    }
    InteractionResult event;
    event.entity = source->id;
    event.kind = partial ? "spall" : "fracture";
    event.point = add(source->position, rotate(source->rotation, hitLocal));
    event.normal = normal;
    event.values = {{"fragments", double(pieces.size())},
                    {"detached_fragments", double(detachedCount)},
                    {"loose_fragments", double(looseCount)},
                    {"detached_pieces", double(requested)},
                    {"grouped_debris", double(groups.size())},
                    {"retained_debris", double(debris_.size())},
                    {"release_impulse_sum", impulseSum * scale},
                    {"release_impulse_limit", model.state.values.at("release_impulse")},
                    {"detached_mass", detachedMass},
                    {"release_energy", (linearEnergy + angularEnergy) * scale * scale},
                    {"angular_energy", angularEnergy * scale * scale},
                    {"zone", double(zone)},
                    {"hole", partial ? 0. : 1.},
                    {"max_damage", model.state.values.at("max_damage")},
                    {"irregular", 1},
                    {"x", event.point.x},
                    {"y", event.point.y},
                    {"z", event.point.z}};
    if (fractureEnergy_) {
        fractureEnergy_->motion(event.values.at("release_energy"));
        const auto audit = fractureEnergy_->values();
        event.values.insert(audit.begin(), audit.end());
    }
    publish(model.owner, std::move(event));
}
void Server::updateContactReleases(double dt) {
    for (auto at = contactReleases_.begin(); at != contactReleases_.end();) {
        auto &release = *at;
        release.remaining -= dt;
        for (auto it = release.pending.begin(); it != release.pending.end();) {
            const auto entity = world_.get(*it);
            bool clear = !entity;
            if (entity) {
                double minimum = 1e30;
                for (const auto &shape : entity->physics.colliders) {
                    if (shape.shape == ColliderShape::convexPrism) {
                        for (const auto &p : shape.polygon)
                            for (double z : {-.5, .5}) {
                                const auto local = add(shape.offset, {p.x, p.y, z * shape.size.z});
                                const auto point = add(entity->position, rotate(entity->rotation, local));
                                minimum = std::min(minimum, dot(sub(point, release.origin), release.normal));
                            }
                    } else
                        minimum =
                            std::min(minimum, dot(sub(entity->position, release.origin), release.normal) -
                                                  length(shape.size) * .5);
                }
                clear = minimum > release.halfDepth + .02;
            }
            if (clear) {
                backend_->restoreContacts(*it);
                release.members.erase(std::remove(release.members.begin(), release.members.end(), *it),
                                      release.members.end());
                it = release.pending.erase(it);
            } else
                ++it;
        }
        if (release.pending.empty() || release.remaining <= 0) {
            for (auto id : release.members)
                backend_->restoreContacts(id);
            at = contactReleases_.erase(at);
        } else
            ++at;
    }
}
void Server::removeBody(EntityId id) {
    sheetCuts_.erase(id);
    sheetSamples_.erase(id);
    removeThermal(id);
    removeCircuitBody(id);
    removeFluid(id);
    slideObservers_.erase(id);
    endSlidesFor(id, true);
    for (auto &release : contactReleases_) {
        release.members.erase(std::remove(release.members.begin(), release.members.end(), id),
                              release.members.end());
        release.pending.erase(std::remove(release.pending.begin(), release.pending.end(), id),
                              release.pending.end());
    }
    std::vector<Handle> erase;
    for (const auto &m : models_)
        if (m.second.entity == id)
            erase.push_back(m.first);
    for (auto h : erase)
        removeModel(models_.at(h).owner, h);
    erase.clear();
    for (const auto &j : joints_)
        if (j.second.description.a == id || j.second.description.b == id)
            erase.push_back(j.first);
    for (auto h : erase)
        removeJoint(joints_.at(h).owner, h);
    debris_.erase(id);
}
void Server::cleanup(const std::string &owner) {
    deferredSheets_.erase(std::remove_if(deferredSheets_.begin(), deferredSheets_.end(),
        [&](const auto &piece) { return piece.owner == owner; }), deferredSheets_.end());
    for (auto it = thermalBodies_.begin(); it != thermalBodies_.end();) {
        const auto id = it++->first;
        if (world_.entities().at(id).owner == owner) removeThermal(id);
    }
    for (auto it = contactRules_.begin(); it != contactRules_.end();) {
        if (it->second.owner == owner)
            it = contactRules_.erase(it);
        else
            ++it;
    }
    for (auto it = slideObservers_.begin(); it != slideObservers_.end();) {
        if (world_.entities().at(*it).owner == owner) {
            endSlidesFor(*it, false);
            it = slideObservers_.erase(it);
        } else
            ++it;
    }
    std::vector<Handle> erase;
    for (const auto &m : models_)
        if (m.second.owner == owner ||
            (registry_.get(m.second.model) && registry_.get(m.second.model)->definition().owner == owner))
            erase.push_back(m.first);
    for (auto h : erase)
        removeModel(models_.at(h).owner, h);
    erase.clear();
    for (const auto &j : joints_)
        if (j.second.owner == owner)
            erase.push_back(j.first);
    for (auto h : erase)
        removeJoint(owner, h);
    registry_.removeOwner(owner);
}
std::vector<InteractionResult> Server::events(const std::string &owner, std::uint64_t after) const {
    std::vector<InteractionResult> r;
    for (const auto &e : events_)
        if (e.second.sequence > after && (owner.empty() || e.first == owner) && r.size() < 128)
            r.push_back(e.second);
    return r;
}
ReplicationFrame Server::snapshot(const std::string &owner) const {
    ReplicationFrame r;
    r.tick = tick_;
    r.time = time_;
    r.origin = origin_;
    for (const auto &e : world_.entities())
        if (owner.empty() || e.second.owner == owner) {
            const auto &b = e.second;
            ReplicaBody out{b.id,       b.position,    b.velocity, b.angularVelocity,
                            b.rotation, b.material.id, b.sleeping};
            for (const auto &m : models_)
                if (m.second.entity == b.id && !m.second.state.zones.empty())
                    out.damage = m.second.state.zones;
            out.prefab = b.prefabId;
            r.bodies.push_back(std::move(out));
        }
    r.events = events(owner, sequence_ > 128 ? sequence_ - 128 : 0);
    return r;
}
Inspection Server::inspect(EntityId id) const {
    Inspection out;
    out.entity = id; out.tick = tick_; out.body = body(id);
    if (auto entity = world_.get(id)) {
        out.owner = entity->owner; out.prefab = entity->prefabId;
        out.material = entity->material.id; out.sleeping = entity->sleeping;
    }
    for (const auto &entry : models_) if (entry.second.entity == id) out.models.push_back(entry.second);
    for (const auto &entry : joints_) {
        if (entry.second.description.a == id || entry.second.description.b == id) out.joints.push_back(entry.second);
    }
    std::set<double> ledgers;
    for (const auto &entry : events_) {
        const auto &event = entry.second;
        if (event.entity != id && event.other != id) continue;
        auto ledger = event.values.find("impact_ledger_id");
        if (ledger != event.values.end()) ledgers.insert(ledger->second);
    }
    for (auto it = events_.rbegin(); it != events_.rend() && out.events.size() < 48; ++it) {
        const auto &event = it->second;
        auto ledger = event.values.find("impact_ledger_id");
        if (event.entity == id || event.other == id ||
            (event.kind == "impact_energy" && ledger != event.values.end() && ledgers.count(ledger->second)))
            out.events.push_back(event);
    }
    std::reverse(out.events.begin(), out.events.end());
    return out;
}
Save Server::save() const {
    Save s;
    s.debris = debris_;
    s.thermalBodies = thermalBodies_;
    s.thermalLinks = thermalLinks_;
    s.fluidVolumes = fluidVolumes_;
    s.circuit = circuit_;
    s.sheetCuts = sheetCuts_;
    s.deferredSheets = deferredSheets_;
    s.contactReleases = contactReleases_;
    std::set<Handle> implicitJoints;
    for (const auto &m : models_)
        if (m.second.model == "core:spring_damper") {
            auto i = m.second.state.values.find("joint_handle");
            if (i != m.second.state.values.end())
                implicitJoints.insert(Handle(i->second));
        }
    for (const auto &m : models_) {
        auto copy = m.second;
        if (auto definition = registry_.get(copy.model))
            copy.state = definition->serialize(copy.state);
        s.models.push_back(std::move(copy));
    }
    for (const auto &j : joints_)
        if (!j.second.state.broken && !implicitJoints.count(j.first)) {
            auto &copy = s.joints.emplace_back(j.second);
            if (copy.description.flexure && backend_)
                copy.description.flexureFrame = backend_->flexureFrame(j.first);
        }
    return s;
}
void Server::restore(Save s) { pendingSave_ = std::move(s); }
std::optional<ReplicaBody> Replica::interpolate(EntityId id, double alpha) const {
    alpha = std::clamp(alpha, 0., 1.);
    auto found = std::find_if(current_.bodies.begin(), current_.bodies.end(),
                              [&](const auto &b) { return b.id == id; });
    if (found == current_.bodies.end())
        return {};
    auto result = *found;
    auto old = std::find_if(previous_.bodies.begin(), previous_.bodies.end(),
                            [&](const auto &b) { return b.id == id; });
    if (old != previous_.bodies.end()) {
        const auto oldPosition = add(old->position, sub(previous_.origin, current_.origin));
        result.position = add(mul(oldPosition, 1 - alpha), mul(result.position, alpha));
        double sign = 0;
        for (int i = 0; i < 4; ++i)
            sign += old->rotation[i] * result.rotation[i];
        double n = 0;
        for (int i = 0; i < 4; ++i) {
            result.rotation[i] =
                old->rotation[i] * (1 - alpha) + result.rotation[i] * alpha * (sign < 0 ? -1 : 1);
            n += result.rotation[i] * result.rotation[i];
        }
        for (auto &v : result.rotation)
            v /= std::sqrt(n);
    }
    return result;
}
} // namespace nc::physics
