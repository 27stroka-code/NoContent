#include "LuaPhysics.h"
#include "EventSchema.h"
#include "lua.hpp"
#include <cstring>
#include <string_view>
namespace nc::physics {
namespace {
void field(lua_State *L, int t, const char *k) {
    lua_pushstring(L, k);
    lua_rawget(L, t);
}
bool known(lua_State *L, int t, std::initializer_list<const char *> names) {
    if (lua_type(L, t) != LUA_TTABLE)
        return false;
    t = lua_absindex(L, t);
    lua_pushnil(L);
    while (lua_next(L, t)) {
        size_t n = 0;
        const auto *k = lua_type(L, -2) == LUA_TSTRING ? lua_tolstring(L, -2, &n) : nullptr;
        bool ok = false;
        if (k)
            for (auto name : names)
                ok |= std::string_view(k, n) == name;
        lua_pop(L, 1);
        if (!ok) {
            lua_pop(L, 1);
            return false;
        }
    }
    return true;
}
bool num(lua_State *L, int t, const char *k, double &v) {
    field(L, t, k);
    bool ok = lua_isnil(L, -1);
    if (lua_type(L, -1) == LUA_TNUMBER) {
        v = lua_tonumber(L, -1);
        ok = std::isfinite(v);
    }
    lua_pop(L, 1);
    return ok;
}
bool boolean(lua_State *L, int t, const char *k, bool &v) {
    field(L, t, k);
    bool ok = lua_isnil(L, -1) || lua_isboolean(L, -1);
    if (!lua_isnil(L, -1))
        v = lua_toboolean(L, -1) != 0;
    lua_pop(L, 1);
    return ok;
}
bool str(lua_State *L, int t, const char *k, std::string &v) {
    field(L, t, k);
    bool ok = lua_isnil(L, -1);
    if (lua_type(L, -1) == LUA_TSTRING) {
        size_t n = 0;
        auto *s = lua_tolstring(L, -1, &n);
        ok = n <= 128 && !std::memchr(s, 0, n);
        if (ok)
            v.assign(s, n);
    }
    lua_pop(L, 1);
    return ok;
}
bool vectorField(lua_State *L, int t, const char *k, Position &v, bool *present = nullptr) {
    field(L, t, k);
    bool exists = !lua_isnil(L, -1);
    if (present)
        *present = exists;
    bool ok = !exists || readVector(L, lua_absindex(L, -1), v);
    lua_pop(L, 1);
    return ok;
}
void text(lua_State *L, const char *k, const std::string &v) {
    lua_pushlstring(L, v.data(), v.size());
    lua_setfield(L, -2, k);
}
void number(lua_State *L, const char *k, double v) {
    lua_pushnumber(L, v);
    lua_setfield(L, -2, k);
}
void integer(lua_State *L, const char *k, std::uint64_t v) {
    lua_pushinteger(L, lua_Integer(v));
    lua_setfield(L, -2, k);
}
void vec(lua_State *L, const char *k, Position v) {
    lua_createtable(L, 0, 3);
    number(L, "x", v.x);
    number(L, "y", v.y);
    number(L, "z", v.z);
    lua_setfield(L, -2, k);
}
void parameter(lua_State *L, const Parameter &v) {
    if (auto n = std::get_if<double>(&v))
        lua_pushnumber(L, *n);
    else if (auto b = std::get_if<bool>(&v))
        lua_pushboolean(L, *b);
    else {
        const auto &s = std::get<std::string>(v);
        lua_pushlstring(L, s.data(), s.size());
    }
}
void values(lua_State *L, const char *k, const std::map<std::string, double> &v) {
    lua_createtable(L, 0, int(v.size()));
    for (const auto &i : v)
        number(L, i.first.c_str(), i.second);
    lua_setfield(L, -2, k);
}
} // namespace
bool readVector(lua_State *L, int t, Position &v) {
    t = lua_absindex(L, t);
    if (lua_type(L, t) != LUA_TTABLE)
        return false;
    if (lua_rawlen(L, t) == 3) {
        double *n[] = {&v.x, &v.y, &v.z};
        for (int i = 0; i < 3; ++i) {
            lua_rawgeti(L, t, i + 1);
            bool ok = lua_type(L, -1) == LUA_TNUMBER;
            if (ok)
                *n[i] = lua_tonumber(L, -1);
            lua_pop(L, 1);
            if (!ok)
                return false;
        }
    } else if (!known(L, t, {"x", "y", "z"}) || !num(L, t, "x", v.x) || !num(L, t, "y", v.y) ||
               !num(L, t, "z", v.z))
        return false;
    return finiteVector(v);
}
const char *readParameters(lua_State *L, int t, PhysicsModelParameters &p) {
    p.clear();
    if (lua_type(L, t) != LUA_TTABLE)
        return "invalid_model_parameters";
    t = lua_absindex(L, t);
    lua_pushnil(L);
    while (lua_next(L, t)) {
        size_t n = 0;
        const auto *k = lua_type(L, -2) == LUA_TSTRING ? lua_tolstring(L, -2, &n) : nullptr;
        bool ok = k && n <= 48 && !std::memchr(k, 0, n) && p.size() < 48;
        if (ok) {
            if (lua_type(L, -1) == LUA_TNUMBER) {
                double v = lua_tonumber(L, -1);
                ok = std::isfinite(v);
                if (ok)
                    p.emplace(std::string(k, n), v);
            } else if (lua_isboolean(L, -1))
                p.emplace(std::string(k, n), lua_toboolean(L, -1) != 0);
            else if (lua_type(L, -1) == LUA_TSTRING) {
                size_t size = 0;
                auto *v = lua_tolstring(L, -1, &size);
                ok = size <= 128 && !std::memchr(v, 0, size);
                if (ok)
                    p.emplace(std::string(k, n), std::string(v, size));
            } else
                ok = false;
        }
        lua_pop(L, 1);
        if (!ok) {
            lua_pop(L, 1);
            return "invalid_model_parameters";
        }
    }
    return nullptr;
}
const char *readCircuit(lua_State *L, int t, CircuitBranch &b) {
    if (!known(L, t, {"resistance_ohm", "emf_v", "heat_body", "enabled", "requires_joint"}) ||
        !num(L, t, "resistance_ohm", b.resistance) || !num(L, t, "emf_v", b.emf) ||
        !boolean(L, t, "enabled", b.enabled) || !boolean(L, t, "requires_joint", b.requiresJoint))
        return "invalid_circuit_branch";
    field(L, t, "heat_body");
    const bool valid = lua_isnil(L, -1) || (lua_isinteger(L, -1) && lua_tointeger(L, -1) > 0);
    if (valid && !lua_isnil(L, -1)) b.heatBody = lua_tointeger(L, -1);
    lua_pop(L, 1);
    return valid && b.valid() ? nullptr : "invalid_circuit_branch";
}
const char *readFluid(lua_State *L, int t, FluidVolume &v) {
    bool min = false, max = false;
    if (!known(L, t, {"min", "max", "flow", "density", "drag_per_s", "temperature_k", "cooling_per_s"}) ||
        !vectorField(L, t, "min", v.minimum, &min) || !vectorField(L, t, "max", v.maximum, &max) || !min || !max ||
        !vectorField(L, t, "flow", v.flow) || !num(L, t, "density", v.density) || !num(L, t, "drag_per_s", v.drag) ||
        !num(L, t, "temperature_k", v.temperature) || !num(L, t, "cooling_per_s", v.cooling) || !v.valid())
        return "invalid_fluid_volume";
    return nullptr;
}
const char *readContactRule(lua_State *L, int t, std::optional<ContactCoefficients> &rule) {
    rule.reset();
    if (lua_isnil(L, t))
        return nullptr;
    if (!known(L, t, {"friction", "restitution"}))
        return "invalid_contact_rule";
    rule.emplace();
    for (const auto &[key, result] : {std::pair{"friction", &rule->friction},
                                      std::pair{"restitution", &rule->restitution}}) {
        field(L, t, key);
        const auto type = lua_type(L, -1);
        if (type == LUA_TNUMBER)
            *result = lua_tonumber(L, -1);
        lua_pop(L, 1);
        if (type != LUA_TNUMBER && type != LUA_TNIL)
            return "invalid_contact_coefficients";
    }
    return nullptr;
}
const char *readJoint(lua_State *L, int t, JointDesc &d) {
    t = lua_absindex(L, t);
    d = {};
    if (!known(L, t,
               {"type", "a", "b", "anchor_a", "anchor_b", "axis", "minimum", "maximum", "frequency",
                "damping", "motor", "motor_speed", "motor_force", "break_force", "break_torque", "break_motion_fraction", "structural", "flexure"}) ||
        !str(L, t, "type", d.kind))
        return "invalid_joint_spec";
    double a = 0, b = 0;
    if (!num(L, t, "a", a) || !num(L, t, "b", b) || a < 1 || b < 1 || a > 1e12 || b > 1e12 ||
        a != std::floor(a) || b != std::floor(b))
        return "invalid_joint_bodies";
    d.a = EntityId(a);
    d.b = EntityId(b);
    if (d.kind == "hinge") {
        d.minimum = -3.141592653589793;
        d.maximum = 3.141592653589793;
    }
    if (d.kind == "slider") {
        d.minimum = -10;
        d.maximum = 10;
    }
    bool pa = false, pb = false;
    if (!vectorField(L, t, "anchor_a", d.anchorA, &pa) || !vectorField(L, t, "anchor_b", d.anchorB, &pb) ||
        !vectorField(L, t, "axis", d.axis))
        return "invalid_joint_vector";
    if (pa || pb) {
        if (!pa || !pb)
            return "both_anchors_required";
        d.automatic = false;
    }
    if (!num(L, t, "minimum", d.minimum) || !num(L, t, "maximum", d.maximum) ||
        !num(L, t, "frequency", d.frequency) || !num(L, t, "damping", d.damping) ||
        !num(L, t, "motor_speed", d.motorSpeed) || !num(L, t, "motor_force", d.motorForce) ||
        !num(L, t, "break_force", d.breakForce) || !num(L, t, "break_torque", d.breakTorque) || !num(L,t,"break_motion_fraction",d.breakMotionFraction) ||
        !boolean(L, t, "motor", d.motor))
        return "invalid_joint_parameters";
    field(L, t, "structural");
    if (!lua_isnil(L, -1)) {
        const int section = lua_gettop(L);
        auto &spec = d.structural.emplace();
        const bool valid = known(L, section, {"material", "area_m2", "fatigue_cycles_at_limit"}) &&
            str(L, section, "material", spec.material) && num(L, section, "area_m2", spec.area) &&
            num(L, section, "fatigue_cycles_at_limit", spec.fatigueCyclesAtLimit) &&
            spec.valid();
        lua_pop(L, 1);
        if (!valid)
            return "invalid_structural_section";
    } else
        lua_pop(L, 1);
    field(L, t, "flexure");
    if (!lua_isnil(L, -1)) {
        const int section = lua_gettop(L);
        auto &spec = d.flexure.emplace();
        const bool valid = known(L, section, {"material", "radius_m", "plastic_rate_rad_s", "plastic_limit_rad"}) &&
            str(L, section, "material", spec.material) && num(L, section, "radius_m", spec.radius) &&
            num(L, section, "plastic_rate_rad_s", spec.plasticRate) &&
            num(L, section, "plastic_limit_rad", spec.plasticLimit) && spec.valid();
        lua_pop(L, 1);
        if (!valid)
            return "invalid_flexure_section";
    } else
        lua_pop(L, 1);
    return nullptr;
}
const char *readQuery(lua_State *L, int t, Query &q) {
    t = lua_absindex(L, t);
    q = {};
    std::string kind = "box";
    if (!known(L, t, {"kind", "shape", "size", "origin", "direction", "distance", "ignore", "mask"}) ||
        !str(L, t, "kind", q.kind) || !str(L, t, "shape", kind) || !vectorField(L, t, "size", q.shape.size) ||
        !vectorField(L, t, "origin", q.origin) || !vectorField(L, t, "direction", q.direction) ||
        !num(L, t, "distance", q.distance))
        return "invalid_query";
    double ignore = 0, mask = 65535;
    if (!num(L, t, "ignore", ignore) || !num(L, t, "mask", mask) || ignore < 0 || ignore > 1e12 ||
        ignore != std::floor(ignore) || mask < 0 || mask > 65535 || mask != std::floor(mask) ||
        q.distance <= 0 || q.distance > 1000 || !validPosition(q.origin) ||
        (q.kind != "ray" && q.kind != "cast" && q.kind != "overlap") || length(q.direction) < .001)
        return "invalid_query";
    if (kind == "sphere")
        q.shape.shape = ColliderShape::sphere;
    else if (kind == "cylinder")
        q.shape.shape = ColliderShape::cylinder;
    else if (kind != "box")
        return "unsupported_query_shape";
    for (double n : {q.shape.size.x, q.shape.size.y, q.shape.size.z})
        if (!std::isfinite(n) || n < .02 || n > 20)
            return "invalid_query_size";
    if (kind != "box" &&
        (q.shape.size.x != q.shape.size.z || (kind == "sphere" && q.shape.size.x != q.shape.size.y)))
        return "invalid_query_size";
    q.ignore = EntityId(ignore);
    q.mask = unsigned(mask);
    return nullptr;
}
void pushDefinition(lua_State *L, const PhysicsModelDefinition &d) {
    lua_createtable(L, 0, 10);
    text(L, "id", d.id);
    text(L, "owner", d.owner);
    text(L, "description", d.description);
    text(L, "domain", d.domain);
    text(L, "complexity", d.complexity);
    text(L, "limitation", d.limitation);
    lua_pushboolean(L, d.supported);
    lua_setfield(L, -2, "supported");
    integer(L, "experimental_version", 0);
    lua_createtable(L, 0, int(d.parameters.size()));
    for (const auto &p : d.parameters) {
        lua_createtable(L, 0, 4);
        parameter(L, p.second.defaultValue);
        lua_setfield(L, -2, "default");
        number(L, "minimum", p.second.minimum);
        number(L, "maximum", p.second.maximum);
        text(L, "units", p.second.units);
        lua_setfield(L, -2, p.first.c_str());
    }
    lua_setfield(L, -2, "parameters");
}
void pushInstance(lua_State *L, const PhysicsModelInstance &m) {
    lua_createtable(L, 0, 7);
    integer(L, "handle", m.handle);
    integer(L, "entity", m.entity);
    text(L, "model", m.model);
    text(L, "owner", m.owner);
    lua_createtable(L, 0, int(m.parameters.size()));
    for (const auto &p : m.parameters) {
        parameter(L, p.second);
        lua_setfield(L, -2, p.first.c_str());
    }
    lua_setfield(L, -2, "parameters");
    values(L, "state", m.state.values);
    lua_getfield(L, -1, "state");
    lua_createtable(L, int(m.state.zones.size()), 0);
    int i = 0;
    for (auto d : m.state.zones) {
        lua_pushnumber(L, d);
        lua_rawseti(L, -2, ++i);
    }
    lua_setfield(L, -2, "zones");
    lua_setfield(L, -2, "state");
}
void pushJoint(lua_State *L, const JointInstance &j) {
    lua_createtable(L, 0, 8);
    integer(L, "handle", j.handle);
    text(L, "type", j.description.kind);
    integer(L, "a", j.description.a);
    integer(L, "b", j.description.b);
    number(L, "force", j.state.force);
    number(L, "torque", j.state.torque);
    number(L, "coordinate", j.state.coordinate);
    lua_createtable(L, 0, 8);
    lua_pushboolean(L, j.state.energy.available); lua_setfield(L, -2, "available");
    lua_pushboolean(L, true); lua_setfield(L, -2, "estimated");
    number(L, "potential_before", j.state.energy.potentialBefore);
    number(L, "potential_after", j.state.energy.potentialAfter);
    number(L, "stiffness", j.state.energy.stiffness);
    number(L, "motor_work", j.state.energy.motorWork);
    number(L, "damping_loss", j.state.energy.dampingLoss);
    number(L, "support_work", j.state.energy.supportWork);
    text(L, "loss_status", jointLossStatusName(j.state.energy.lossStatus));
    lua_pushboolean(L, j.state.energy.lossStatus==JointLossStatus::closedAxial); lua_setfield(L,-2,"loss_breakdown_available");
    number(L, "numerical_loss", j.state.energy.numericalLoss);
    number(L, "balance_residual", j.state.energy.balanceResidual);
    text(L,"contact_partition_status",jointContactStatusName(j.state.energy.contactStatus));
    lua_pushboolean(L,j.state.energy.contactStatus==JointContactStatus::midpointEstimate);lua_setfield(L,-2,"contact_partition_available");
    lua_pushboolean(L,true);lua_setfield(L,-2,"contact_partition_estimated");
    integer(L,"contact_partner",j.state.energy.contactPartner);
    number(L,"spring_impulse",j.state.energy.springImpulse);number(L,"net_contact_impulse",j.state.energy.netContactImpulse);
    number(L,"spring_kinetic_work",j.state.energy.springKineticWork);number(L,"contact_kinetic_work",j.state.energy.contactKineticWork);
    number(L,"spring_channel_balance",j.state.energy.springChannelBalance);number(L,"mechanical_loss",j.state.energy.mechanicalLoss);
    number(L,"partition_residual",j.state.energy.partitionResidual);number(L,"contact_position_residual",j.state.energy.contactPositionResidual);
    lua_pushboolean(L,j.state.energy.solverWorkAvailable);lua_setfield(L,-2,"solver_work_available");
    lua_pushboolean(L,j.state.energy.solverWorkLimited);lua_setfield(L,-2,"solver_work_limited");
    number(L,"solver_warm_start_work",j.state.energy.solverWarmWork);number(L,"solver_velocity_work",j.state.energy.solverVelocityWork);
    number(L,"solver_position_kinetic_work",j.state.energy.solverPositionKineticWork);
    integer(L,"solver_warm_start_calls",j.state.energy.solverWarmCalls);integer(L,"solver_velocity_calls",j.state.energy.solverVelocityCalls);
    integer(L,"solver_position_calls",j.state.energy.solverPositionCalls);
    lua_pushboolean(L,j.state.energy.contactRemainderAvailable);lua_setfield(L,-2,"contact_remainder_available");
    number(L,"contact_remainder_work",j.state.energy.contactRemainderWork);number(L,"traced_spring_channel_balance",j.state.energy.tracedSpringChannelBalance);
    lua_pushboolean(L, j.state.energy.supportWorkAvailable); lua_setfield(L, -2, "support_work_available");
    lua_setfield(L, -2, "energy");
    lua_createtable(L, 0, 9);
    lua_pushboolean(L,j.state.breakEnergy.recorded);lua_setfield(L,-2,"recorded");
    lua_pushboolean(L,j.state.breakEnergy.available);lua_setfield(L,-2,"available");
    lua_pushboolean(L,true);lua_setfield(L,-2,"estimated");
    integer(L,"tick",j.state.breakEnergy.tick);
    number(L,"retired_potential",j.state.breakEnergy.retiredPotential);
    number(L,"unresolved_loss",j.state.breakEnergy.unresolvedLoss);
    number(L,"released_motion",j.state.breakEnergy.release.motion);number(L,"fracture_work",0);number(L,"damage_allocation",0);
    const auto &release=j.state.breakEnergy.release;
    text(L,"release_status",jointReleaseStatusName(release.status));
    number(L,"requested_motion",release.requested);number(L,"release_impulse",release.impulse);
    number(L,"kinetic_before",release.kineticBefore);number(L,"kinetic_after",release.kineticAfter);
    vec(L,"impulse_on_a",release.impulseA);vec(L,"impulse_on_b",release.impulseB);vec(L,"support_impulse",release.supportImpulse);
    lua_setfield(L,-2,"break_energy");
    lua_pushboolean(L, j.description.motor); lua_setfield(L, -2, "motor_enabled");
    number(L, "motor_speed", j.description.motorSpeed);
    number(L, "motor_force", j.description.motorForce);
    text(L, "owner", j.owner);
    number(L, "break_force", j.description.breakForce);
    number(L, "break_torque", j.description.breakTorque);
    if (const auto &spec = j.description.structural) {
        lua_createtable(L, 0, 8);
        text(L, "material", spec->material);
        number(L, "area_m2", spec->area);
        if (spec->fatigueCyclesAtLimit > 0) {
            number(L, "fatigue_cycles_at_limit", spec->fatigueCyclesAtLimit);
            number(L, "fatigue_damage", j.fatigue.damage);
        }
        lua_pushboolean(L, j.state.structural.has_value()); lua_setfield(L, -2, "sample_available");
        if (const auto &load = j.state.structural) {
            number(L, "axial_force_n", *j.state.axialForce);
            number(L, "axial_stress_pa", load->stress);
            text(L, "mode", load->stress > 0 ? "tension" : load->stress < 0 ? "compression" : "unloaded");
            if (load->strength) {
                number(L, "strength_pa", *load->strength);
                number(L, "utilization", std::abs(load->stress) / *load->strength);
            }
        }
        lua_setfield(L, -2, "structural");
    }
    if (const auto &section = j.description.flexure) {
        lua_createtable(L, 0, 10);
        text(L, "material", section->material);
        number(L, "radius_m", section->radius);
        number(L, "plastic_travel_rad", j.state.plasticTravel);
        lua_pushboolean(L, j.state.yielding); lua_setfield(L, -2, "yielding");
        if (const auto &load = j.state.flexure) {
            number(L, "bending_moment_nm", load->bendingMoment);
            number(L, "twist_moment_nm", load->twistMoment);
            number(L, "bending_stress_pa", load->bendingStress);
            number(L, "shear_stress_pa", load->shearStress);
            number(L, "equivalent_stress_pa", load->equivalentStress);
            if (load->yieldStrength)
                number(L, "yield_strength_pa", *load->yieldStrength);
        }
        lua_setfield(L, -2, "flexure");
    }
    number(L,"break_motion_fraction",j.description.breakMotionFraction);
    number(L, "frequency", j.description.frequency);
    number(L, "damping", j.description.damping);
    lua_pushboolean(L, j.state.broken);
    lua_setfield(L, -2, "broken");
}
void pushBody(lua_State *L, const BodySample &b) {
    lua_createtable(L, 0, 12);
    integer(L, "entity", b.id);
    text(L, "motion", motionName(b.motion));
    number(L, "mass", b.mass);
    number(L, "volume", b.volume);
    vec(L, "position", b.position);
    vec(L, "center_of_mass", b.centerOfMass);
    vec(L, "velocity", b.velocity);
    vec(L, "angular_velocity", b.angularVelocity);
    lua_createtable(L, 4, 0);
    for (int i = 0; i < 4; ++i) {
        lua_pushnumber(L, b.rotation[i]);
        lua_rawseti(L, -2, i + 1);
    }
    lua_setfield(L, -2, "rotation");
    lua_createtable(L, 9, 0);
    for (int i = 0; i < 9; ++i) {
        lua_pushnumber(L, b.inverseInertia[i]);
        lua_rawseti(L, -2, i + 1);
    }
    lua_setfield(L, -2, "inverse_inertia");
    number(L, "torque_work", b.sampledTorqueWork);
    number(L, "energy_sample_dt", b.energySampleDt);
    lua_pushboolean(L, b.torqueWorkAvailable); lua_setfield(L, -2, "torque_work_available");
    lua_pushboolean(L, b.torqueWorkSupported); lua_setfield(L, -2, "torque_work_supported");
    text(L, "authority", "server");
}
void pushEvent(lua_State *L, const InteractionResult &e) {
    lua_createtable(L, 0, 14);
    integer(L, "event_version", eventSchemaVersion);
    integer(L, "presentation_seed", presentationSeed(e.sequence));
    integer(L, "sequence", e.sequence);
    integer(L, "tick", e.tick);
    integer(L, "entity", e.entity);
    integer(L, "other", e.other);
    integer(L, "model", e.model);
    text(L, "kind", e.kind);
    text(L, "source", e.source);
    vec(L, "point", e.point);
    vec(L, "normal", e.normal);
    if (!e.material.empty()) text(L, "material", e.material);
    if (!e.otherMaterial.empty()) text(L, "other_material", e.otherMaterial);
    values(L, "values", e.values);
}
void pushInspection(lua_State *L, const Inspection &s) {
    lua_createtable(L, 0, 10);
    integer(L, "experimental_version", 0); integer(L, "entity", s.entity); integer(L, "tick", s.tick);
    text(L, "owner", s.owner); text(L, "prefab", s.prefab); text(L, "material", s.material);
    lua_pushboolean(L, s.sleeping); lua_setfield(L, -2, "sleeping");
    if (s.body) {
        pushBody(L, *s.body);
        vec(L, "sampled_force", s.body->sampledForce); vec(L, "sampled_torque", s.body->sampledTorque);
        lua_pushboolean(L, s.body->forceSampleAvailable); lua_setfield(L, -2, "force_sample_available");
        lua_setfield(L, -2, "body");
    }
    lua_createtable(L, int(s.models.size()), 0); int n = 0;
    for (const auto &m : s.models) { pushInstance(L, m); lua_rawseti(L, -2, ++n); }
    lua_setfield(L, -2, "models");
    lua_createtable(L, int(s.joints.size()), 0); n = 0;
    for (const auto &j : s.joints) { pushJoint(L, j); lua_rawseti(L, -2, ++n); }
    lua_setfield(L, -2, "joints");
    lua_createtable(L, int(s.events.size()), 0); n = 0;
    for (const auto &e : s.events) { pushEvent(L, e); lua_rawseti(L, -2, ++n); }
    lua_setfield(L, -2, "events");
}
void pushFrame(lua_State *L, const ReplicationFrame &f) {
    lua_createtable(L, 0, 5);
    integer(L, "tick", f.tick);
    number(L, "time", f.time);
    vec(L, "origin", f.origin);
    text(L, "authority", "server");
    lua_createtable(L, int(f.bodies.size()), 0);
    int i = 0;
    for (const auto &b : f.bodies) {
        lua_createtable(L, 0, 6);
        integer(L, "entity", b.id);
        vec(L, "position", b.position);
        vec(L, "velocity", b.velocity);
        text(L, "material", b.material);
        text(L, "prefab", b.prefab);
        lua_createtable(L, int(b.damage.size()), 0);
        int j = 0;
        for (auto d : b.damage) {
            lua_pushnumber(L, d);
            lua_rawseti(L, -2, ++j);
        }
        lua_setfield(L, -2, "damage");
        lua_rawseti(L, -2, ++i);
    }
    lua_setfield(L, -2, "bodies");
    lua_createtable(L, int(f.events.size()), 0);
    i = 0;
    for (const auto &e : f.events) {
        pushEvent(L, e);
        lua_rawseti(L, -2, ++i);
    }
    lua_setfield(L, -2, "events");
}
} // namespace nc::physics
