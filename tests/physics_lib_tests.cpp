#include "server/ReplicationPhysics.h"
#include "server/ReplicationSnapshot.h"
#include "client/ClientBridge.h"
#include "mods/ModRegistry.h"
#include "physics/HeadlessJolt.h"
#include "server/World.h"
#include "session/PhysicsJson.h"
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
namespace {
using namespace nc;
using namespace nc::physics;
unsigned checks = 0;
void check(bool b, const char *m) {
    ++checks;
    if (!b)
        throw std::runtime_error(m);
}
void near(double a, double b, double eps, const char *m) { check(std::abs(a - b) <= eps, m); }
double actualKinetic(const BodySample &body, const PhysicsState &state) {
    const auto &a = body.inverseInertia;
    const auto d = a[0]*(a[4]*a[8]-a[5]*a[7])-a[1]*(a[3]*a[8]-a[5]*a[6])+a[2]*(a[3]*a[7]-a[4]*a[6]);
    check(d > 0, "physical_fragment_inertia_invertible");
    const auto w = state.angularVelocity;
    const Position iw{((a[4]*a[8]-a[5]*a[7])*w.x+(a[2]*a[7]-a[1]*a[8])*w.y+(a[1]*a[5]-a[2]*a[4])*w.z)/d,
                      ((a[5]*a[6]-a[3]*a[8])*w.x+(a[0]*a[8]-a[2]*a[6])*w.y+(a[2]*a[3]-a[0]*a[5])*w.z)/d,
                      ((a[3]*a[7]-a[4]*a[6])*w.x+(a[1]*a[6]-a[0]*a[7])*w.y+(a[0]*a[4]-a[1]*a[3])*w.z)/d};
    return .5*body.mass*dot(state.velocity,state.velocity)+.5*dot(w,iw);
}
struct Script : ModFileSystem {
    std::string s, name = "physics-api-test";
    explicit Script(std::string t) : s(std::move(t)) {}
    bool exists(const std::string &) const override { return true; }
    std::vector<std::uint8_t> readBytes(const std::string &) const override { return {s.begin(), s.end()}; }
    std::vector<std::string> files() const override { return {}; }
    const std::string &source() const override { return name; }
};

struct Rig {
    PrefabRegistry prefabs;
    HeadlessJolt backend;
    std::unique_ptr<World> world;
    explicit Rig(bool audit=true,unsigned workers=1) : backend(workers,audit) {}
    void prefab(const char *id, BodyMotion motion, Position size, double mass = 2,
                ColliderShape shape = ColliderShape::box) {
        PhysicsProperties p;
        p.motion = motion;
        p.mass = mass;
        p.friction = 0;
        p.restitution = 0;
        p.gravity = 0;
        p.colliders = {{shape, {}, size}};
        check(prefabs.add({id, id, p}).empty(), "test_prefab");
    }
    void start(std::size_t limit = 64) {
        world = std::make_unique<World>(prefabs, limit);
        world->attachPhysics(backend);
    }
    ~Rig() {
        if (world)
            world->detachPhysics();
    }
    EntityId spawn(const char *id, Position p) {
        auto r = world->spawn({id, p, "test"});
        check(bool(r), "spawn");
        return r.id;
    }
    void zero(EntityId id) {
        auto r = world->physicsModels().addModel(
            "test", id, "core:rigid_body",
            {{"gravity_factor", 0.}, {"linear_damping", 0.}, {"angular_damping", 0.}, {"sleeping", false}});
        check(bool(r), r.error ? r.error : "zero");
    }
    void step(unsigned n, double dt = 1. / 60) {
        for (unsigned i = 0; i < n; ++i) {
            world->beforePhysicsStep(dt);
            backend.step(dt);
            world->update(dt);
        }
    }
};
void sheetCutting() {
    namespace cut = nc::physics::sheet;
    const cut::Material card{95, 32000, 14000, .44, 0, 1.35};
    const auto along = cut::requiredWork(card, {{0, 0}, {5000, 0}}, .028, .024);
    const auto across = cut::requiredWork(card, {{0, 0}, {0, 5000}}, .028, .024);
    check(across.total() > along.total() && along.friction > 0 && along.indentation > 0 &&
        along.separation > 0 && along.shear > 0, "sheet_separate_work_channels_and_grain");
    near(cut::requiredWork(card, {{0, 0}, {5000, 0}}, .056, .024).total(),
        2 * along.total(), 1e-10, "sheet_thickness_increases_work");
    const auto fast = cut::sweep({{0, 0, 1}, {1, 0, 1}}, {{0, 0, -1}, {1, 0, -2}}, 1. / 60);
    check(!fast.empty() && fast.front().localSpeed > 120, "sheet_fast_edge_crosses_between_ticks");

    double referenceArea = 0;
    for (unsigned trial = 0; trial < 3; ++trial) {
        const unsigned hz = trial == 1 ? 120 : 60;
        Rig r(true, hz == 60 ? 2 : 4);
        r.prefab("test.card", BodyMotion::staticBody, {3.8, 2.6, .028});
        r.start(trial == 2 ? 2 : 64);
        auto &server = r.world->physicsModels();
        materials::Definition selection;
        selection.id = "test:card";
        selection.physics.density = 170;
        selection.physics.mechanics = {{"fracture_energy", 95}, {"shear_yield_strength", 32000},
                                       {"compressive_strength", 14000}, {"cross_grain_factor", 1.35}};
        check(!r.world->registerMaterial(selection, "test"), "sheet_material_registered");
        const auto id = r.spawn("test.card", {0, 3, 0});
        const auto filler = trial == 2 ? r.spawn("test.card", {5, 3, 0}) : 0;
        check(!r.world->setMaterial(id, {selection.id, {}}, "test"), "sheet_material_bound");
        check(!server.setSheet("test", id), "sheet_marked");
        const auto before = r.world->get(id)->physics.mass;
        const auto dt = 1. / hz;
        const auto tool = [](double x, double y) { return cut::Pose{{x, y + 3, .3}, {x, y + 3, -.3}}; };
        const auto loop = [&](unsigned i) {
            const auto a = 2 * 3.141592653589793 * double(i) / hz;
            const auto radius = .57 + .065 * std::sin(3 * a);
            return tool(radius * std::cos(a), radius * std::sin(a));
        };
        check(!server.beginSheetCut("test", id, {400, 1500, 1000, .024}, loop(0)), "sheet_begin");
        const auto clock = std::chrono::steady_clock::now();
        for (unsigned i = 1; i <= hz; ++i) {
            check(!server.sampleSheetCut("test", id, loop(i), i == hz), "sheet_sample");
            r.step(1, dt);
        }
        const auto elapsed = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - clock).count();
        const auto fixed = r.world->get(id);
        if (fixed->sheet->revision == 1) {
            std::uint64_t cursor = 0;
            while (true) {
                const auto events = server.events("test", cursor);
                if (events.empty()) break;
                for (const auto &e : events) {
                    cursor = e.sequence;
                    if (e.kind == "sheet_cut_rejected")
                        std::cout << "[SHEET] rejected stage=" << e.values.at("reject_stage")
                                  << " segments=" << e.values.at("segments") << '\n';
                }
            }
        }
        check(fixed->sheet->contours.size() == 2 && fixed->sheet->revision == 2, "sheet_closed_contour_has_hole");
        if (filler) {
            const auto queued = physicsSaveRead(physicsSaveJson(server.save()));
            check(queued.deferredSheets.size() == 1 && queued.deferredSheets.front().geometry.parent == id,
                "sheet_topology_commits_with_full_body_budget");
            r.world->remove(filler);
            r.step(1, dt);
            check(server.save().deferredSheets.empty(), "sheet_deferred_fragment_activated");
        }
        check(r.world->entities().size() == 2, "sheet_fragment_activated");
        const auto &part = r.world->entities().rbegin()->second;
        check(part.sheet && part.sheet->dynamic && part.sheet->parent == id && part.physics.isDynamic(),
            "sheet_generated_piece_is_dynamic");
        const auto removedMass = before - fixed->physics.mass - part.physics.mass;
        check(removedMass > 0, "sheet_finite_kerf");
        bool accounted = false;
        std::uint64_t cursor = 0;
        while (true) {
            const auto events = server.events("test", cursor);
            if (events.empty()) break;
            for (const auto &e : events) {
                cursor = e.sequence;
                if (e.kind == "sheet_through_cut") {
                    near(e.values.at("discarded_mass_kg"), removedMass, 1e-8, "sheet_mass_conservation");
                    accounted = true;
                }
            }
        }
        check(accounted, "sheet_committed_event_seen");
        const auto filledArea = fixed->physics.volume / fixed->sheet->thickness;
        if (referenceArea != 0) near(filledArea, referenceArea, .004, "sheet_60_120_area_agree");
        else referenceArea = filledArea;
        const auto native = r.backend.read(part.id);
        Workspace workspace(*r.world);
        workspace.setActive(true);
        workspace.cursorRay = [&](double, double) { return CursorRay{add(native.position, {0, 0, 3}), {0, 0, -1}}; };
        workspace.raycast = [&](Position from, Position direction, double d, EntityId ignore) {
            Query query;
            query.origin = from; query.direction = direction; query.distance = d; query.ignore = ignore;
            const auto hits = server.query(query);
            if (hits.empty()) return AimHit{};
            const auto &hit = hits.front();
            return AimHit{true, hit.entity, hit.point, hit.distance, hit.normal};
        };
        workspace.key(69, true);
        workspace.button(0, true);
        check(workspace.held() == part.id, "workspace_e_grabs_sheet_fragment");
        workspace.key(69, false);
        workspace.drop();
        check(!server.beginSheetCut("test", id, {.001, 1500, 1000, .024}, tool(-1.2, .8)), "sheet_weak_begin");
        check(!server.sampleSheetCut("test", id, tool(-.8, .8), true), "sheet_weak_sample");
        r.step(1, dt);
        check(r.world->get(id)->sheet->revision == 2 && !server.sheetCut("test", id)->partial.empty(),
            "sheet_insufficient_work_only_partial");
        const auto saved = physicsSaveRead(physicsSaveJson(server.save()));
        check(saved.sheetCuts.at(id).partial.size() == server.sheetCut("test", id)->partial.size(),
            "sheet_partial_state_round_trip");
        const auto shape = sheetGeometryRead(sheetGeometryJson(*fixed->sheet));
        check(shape.contours == fixed->sheet->contours && shape.parent == id && shape.revision == 2,
            "sheet_contours_round_trip");
        std::cout << "[SHEET] hz=" << hz << " mass_loss_kg=" << removedMass << " area_m2=" << filledArea
                  << " mean_step_ms=" << elapsed / hz << " fragment=" << part.id << '\n';
    }
    const auto rectangle = cut::rectangle(3.8, 2.6, .028, 170);
    const auto open = cut::subtract(rectangle.contours, {{{-1000, 0}, {1000, 3000}}}, .024);
    check(open && open->components.size() == 1 && open->components[0].size() == 2 &&
        open->discardedArea > 0, "sheet_open_interior_slit_has_finite_kerf");
    const auto second = cut::subtract(open->components[0], {{{-19100, 0}, {19100, 0}}}, .024);
    check(second && second->components.size() == 2, "sheet_second_cut_uses_existing_hole");
}
void electricalCircuit() {
    for (double dt : {1. / 60., 1. / 120.}) {
        Rig rig;
        rig.prefab("test.terminal", BodyMotion::staticBody, {.3, .3, .3});
        rig.prefab("test.wire", BodyMotion::dynamic, {.5, .5, .5});
        rig.start();
        rig.backend.setGravity({0, 0, 0});
        auto &server = rig.world->physicsModels();
        const auto a = rig.spawn("test.terminal", {0, 3, 0});
        const auto b = rig.spawn("test.wire", {2, 3, 0});
        const auto c = rig.spawn("test.terminal", {0, 3, -3});
        rig.zero(b);
        JointDesc desc;
        desc.kind = "distance";
        desc.a = a; desc.b = b;
        desc.minimum = desc.maximum = 2;
        desc.structural = StructuralSection{"core:concrete", .0002};
        const auto joint = server.createJoint("test", desc);
        check(bool(joint), "circuit_joint");
        const ThermalBody wire{293.15, 100, 294.2, 295.2, .2};
        check(!server.setThermal("test", b, &wire), "circuit_wire_temperature");
        CircuitBranch generator{1, 60, 0, false, false};
        CircuitBranch conductor{2, 0, b, true, true};
        CircuitBranch resistor{3};
        check(server.setCircuit("foreign", a, b, &conductor), "circuit_ownership");
        check(!server.setCircuit("test", c, a, &generator) && !server.setCircuit("test", a, b, &conductor) &&
              !server.setCircuit("test", b, c, &resistor), "circuit_triangle");
        rig.step(1, dt);
        near(server.circuit("test", a, b)->current, 0, 1e-9, "disabled_source_opens_loop");
        generator.enabled = true;
        check(!server.setCircuit("test", c, a, &generator), "circuit_switch_on");
        auto stepLoaded = [&] {
            check(!server.apply("test", b, {{450, 0, 0}}), "load_heated_link");
            rig.step(1, dt);
        };
        stepLoaded();
        const auto sample = *server.circuit("test", a, b);
        near(sample.current, 10, 1e-9, "dc_ohm_loop");
        near(sample.voltage, 20, 1e-9, "dc_voltage_drop");
        near(sample.heat, 200, 1e-9, "joule_heating");
        near(server.circuit("test", b, a)->current, -10, 1e-9, "measured_reverse_polarity");
        near(server.thermal("test", b)->kelvin, 293.15 + dt, 1e-9, "measured_deposited_energy");
        auto state = physicsSaveRead(physicsSaveJson(server.save()));
        check(state.circuit.size() == 3 && state.circuit.at({a,c}).emf == -60, "dc_save_polarity");
        check(!server.setCircuit("test", c, a, nullptr), "remove_dc_branch");
        state.joints.clear(); // The rig still has the original mechanical link.
        server.restore(state);
        stepLoaded();
        near(server.circuit("test", a, b)->current, 10, 1e-9, "dc_saved_circuit_restored");
        for (unsigned tick = 0; tick < unsigned(3/dt); ++tick)
            stepLoaded();
        check(server.getJoint("test", joint.handle)->state.broken, "joule_heat_breaks_loaded_joint");
        check(!server.circuit("test", a, b)->closed && server.circuit("test", a, b)->heat == 0,
              "broken_joint_opens_circuit");
        near(server.circuit("test", b, c)->current, 0, 1e-9, "all_loop_current_ceases");
        const double t = server.thermal("test", b)->kelvin;
        rig.step(5, dt);
        near(server.thermal("test", b)->kelvin, t, 1e-9, "open_loop_no_further_heating");
        const auto events = server.events("test", 0);
        check(events.size() == 2 && events[0].kind == "joint_broken" && events[1].kind == "circuit_open" &&
              events[1].values.at("joint_disconnected") == 1, "mechanical_then_electrical_event_order");
    }
    std::cout << "Circuit: DC solve, Joule heat, joint opening, save/restore PASS\n";
}
void boundedFluid() {
    for (double dt : {1. / 60., 1. / 120.}) {
        Rig rig;
        rig.prefab("test.water", BodyMotion::staticBody, {.1, .1, .1});
        rig.prefab("test.raft", BodyMotion::dynamic, {1, 1, 1});
        rig.start();
        rig.backend.setGravity({0, 0, 0});
        auto &server = rig.world->physicsModels();
        const auto water = rig.spawn("test.water", {0, 0, 0});
        const auto raft = rig.spawn("test.raft", {0, .25, 2});
        rig.zero(raft);
        const FluidVolume pool{{-4,-2,-4}, {4,0,4}, {1,0,0}, 1000, 4, 293.15, 2};
        const ThermalBody warm{343.15, 500};
        check(server.setFluid("foreign", water, &pool) && server.setFluid("test", raft, &pool), "fluid_owner_and_anchor");
        check(!server.setFluid("test", water, &pool) && !server.setThermal("test", raft, &warm), "fluid_setup");
        rig.step(unsigned(std::round(1/dt)), dt);
        const auto wet = *server.fluid("test", raft);
        check(wet.volume == water, "volume_identity");
        near(wet.fraction, .25, 2e-3, "quarter_submerged");
        near(rig.backend.read(raft).velocity.x, 1 - std::exp(-1.), .003, "measured_current_drag");
        near(server.thermal("test", raft)->kelvin, 293.15 + 50 * std::exp(-.5), .05, "fluid_cooling");
        auto state = physicsSaveRead(physicsSaveJson(server.save()));
        check(state.fluidVolumes.size() == 1, "volume_save");
        check(!server.setFluid("test", water, nullptr), "remove_volume");
        server.restore(state);
        rig.step(1, dt);
        check(server.fluid("test", raft)->volume == water, "volume_restored");
        rig.world->setPosition(raft, {4.25, .25, 2}, "test");
        rig.step(1, dt);
        near(server.fluid("test", raft)->fraction, .0625, .002, "clipped_side");
        rig.world->setPosition(raft, {1, -2.25, 2}, "test");
        rig.step(1, dt);
        near(server.fluid("test", raft)->fraction, .25, .002, "clipped_bottom");
        rig.world->setPosition(raft, {6, .25, 2}, "test");
        rig.step(1, dt);
        check(server.fluid("test", raft)->volume == 0, "dry_outside_bounds");
        const auto events = server.events("test", 0);
        check(events.size() == 4 && events[0].kind == "fluid_enter" && events[1].kind == "fluid_exit" &&
              events[2].kind == "fluid_enter" && events[3].kind == "fluid_exit", "fluid_transitions_once");
    }
    std::cout << "Fluid: bounded immersion, current, cooling and save/restore PASS\n";
}
void thermalExchange() {
    for (double dt : {1. / 60., 1. / 120.}) {
        Rig rig;
        rig.prefab("test.heater", BodyMotion::staticBody, {.5, .5, .5}, 4);
        rig.prefab("test.thermal", BodyMotion::dynamic, {.5, .5, .5}, 2);
        rig.start();
        rig.backend.setGravity({0, 0, 0});
        auto &server = rig.world->physicsModels();
        const auto anchor = rig.spawn("test.heater", {0, 3, 0});
        const auto load = rig.spawn("test.thermal", {2, 3, 0});
        const auto heater = rig.spawn("test.heater", {4, 3, 0});
        rig.zero(load);
        JointDesc desc;
        desc.kind = "distance";
        desc.a = anchor; desc.b = load;
        desc.minimum = desc.maximum = 2;
        desc.structural = StructuralSection{"core:concrete", .0002};
        const auto joint = server.createJoint("test", desc);
        check(bool(joint), "thermal_structural_joint");
        const ThermalBody hot{293.15, 500};
        const ThermalBody cold{293.15, 500, 400, 550, .25};
        check(!server.setThermal("test", heater, &hot) && !server.setThermal("test", load, &cold), "thermal_setup");
        check(server.addHeat("foreign", heater, 1.) && server.linkHeat("foreign", heater, load, 500.),
              "thermal_ownership");
        check(!server.linkHeat("test", heater, load, 1000.), "thermal_link_pair");
        check(!server.apply("test", load, {{400, 0, 0}}), "cold_load");
        rig.step(1, dt);
        check(!server.getJoint("test", joint.handle)->state.broken, "cold_link_holds");
        check(!server.addHeat("test", heater, 800000.), "explicit_heat_input");
        for (int i = 0; i < int(3 / dt); ++i) {
            check(!server.apply("test", load, {{400, 0, 0}}), "hot_load");
            rig.step(1, dt);
        }
        const auto a = *server.thermal("test", heater);
        const auto b = *server.thermal("test", load);
        near(2000 * a.kelvin + 1000 * b.kelvin, 3000 * 293.15 + 800000, 1e-5, "thermal_energy_conserved");
        near(a.kelvin - b.kelvin, 400 * std::exp(-4.5), 1e-6, "analytic_heat_exchange");
        check(server.getJoint("test", joint.handle)->state.broken, "same_load_breaks_hot_link");
        const auto saved = physicsSaveRead(physicsSaveJson(server.save()));
        check(saved.thermalLinks.size() == 1 && saved.thermalBodies.size() == 2, "thermal_save_shape");
        near(saved.thermalBodies.at(load).kelvin, b.kelvin, 1e-12, "thermal_save_temperature");
        check(!server.setThermal("test", heater, nullptr) && !server.setThermal("test", load, nullptr), "remove_thermal_state");
        server.restore(saved);
        rig.step(1, dt);
        check(server.save().thermalLinks.size() == 1, "thermal_restore_links");
        check(server.thermal("test", load)->kelvin > b.kelvin, "restored_exchange_continues");
        rig.world->remove(heater, "test");
        check(server.save().thermalLinks.empty(), "removed_body_releases_thermal_link");
    }
    std::cout << "Thermal: energy conservation, heat weakening and save/restore PASS\n";
}
void beamFlexure() {
    for (const double dt : {1./60., 1./120.}) {
        Rig rig;
        rig.prefab("test.mount", BodyMotion::staticBody, {.4, .4, .4});
        rig.prefab("test.beam", BodyMotion::dynamic, {2, .4, .4}, 20);
        rig.start();
        rig.backend.setGravity({0, 0, 0});
        auto &server = rig.world->physicsModels();
        JointDesc joint;
        joint.kind = "fixed";
        joint.axis = {1, 0, 0};
        joint.automatic = false;
        joint.flexure = FlexureSection{"core:steel", .006, .40, .22};
        auto makeLink = [&](double z) {
            joint.a = rig.spawn("test.mount", {-.6, 3, z});
            joint.b = rig.spawn("test.beam", {1, 3, z});
            joint.anchorA = joint.anchorB = {0, 3, z};
            rig.zero(joint.b);
            const auto link = server.createJoint("test", joint);
            check(bool(link), "flexure_fixed_support");
            return std::make_pair(link.handle, joint.b);
        };
        const auto [thin, thinBody] = makeLink(0);
        joint.flexure->radius = .012;
        const auto [thick, thickBody] = makeLink(3);
        for (int i = 0; i < 20; ++i) {
            check(!server.apply("test", thickBody, {{0, -90, 0}, {0, 3, 3}, true}), "load_at_pivot");
            rig.step(1, dt);
        }
        near(server.getJoint("test", thick)->state.flexure->bendingMoment, 0, .1, "no_bending_at_zero_lever");
        for (int i = 0; i < int(1. / dt); ++i) {
            for (auto b : {thinBody, thickBody}) {
                check(!server.apply("test", b, {{0, -90, 0}}), "load_bending_arm");
                check(!server.apply("test", b, {{50, 0, 0}, {}, false, true}), "apply_twist");
            }
            rig.step(1, dt);
        }
        const auto weak = server.getJoint("test", thin)->state;
        const auto strong = server.getJoint("test", thick)->state;
        check(weak.flexure && strong.flexure, "read_flexure_sample");
        near(strong.flexure->bendingMoment, 90, 1, "lever_supplies_bending_moment");
        near(strong.flexure->twistMoment, 50, 1, "signed_torsion_moment");
        check(weak.flexure->equivalentStress > 250e6 && strong.flexure->equivalentStress < 250e6,
              "doubled_radius_reduces_stress");
        near(weak.plasticTravel, .22, 1e-5, "bounded_plastic_turn");
        check(strong.plasticTravel == 0, "no_permanent_set_below_yield");
        rig.step(35, dt);
        const auto after = rig.backend.read(thinBody);
        check(after.position.y < 2.88 && rotate(after.rotation, {1, 0, 0}).y < -.12, "bent_pose_after_unload");
        near(rig.backend.read(thickBody).position.y, 3, .002, "thick_pose_after_unload");
        const auto events = server.events("test", 0);
        check(events.size() == 1 && events[0].kind == "joint_yield" && events[0].model == thin, "single_yield_event");
        auto saved = physicsSaveRead(physicsSaveJson(server.save()));
        check(saved.joints[0].description.flexureFrame.has_value(), "saved_fixed_frame");
        near(saved.joints[0].description.flexureFrame->plasticTravel, .22, 1e-5, "saved_plastic_travel");
        check(!server.removeJoint("test", thin) && !server.removeJoint("test", thick), "remove_old_flexures");
        server.restore(saved);
        rig.step(35, dt);
        near(rig.backend.read(thinBody).position.y, after.position.y, .005, "restored_bent_pose");
        near(server.joints("test")[0].state.plasticTravel, .22, 1e-5, "restored_travel");
    }
    std::cout << "Beam flexure: signed torsion, lever, residual pose, 60/120 Hz, save/restore PASS\n";
}
void jointFatigue() {
    JointFatigue reversed;
    reversed.sample(-.8, 3);
    near(reversed.sample(.8, 3), .8, 1e-9, "sign_reversal_finishes_compression");
    near(reversed.sample(.1, 3), .8, 1e-9, "release_finishes_tension");
    JointFatigue tenCycles;
    for (int cycle = 0; cycle < 10; ++cycle) {
        tenCycles.sample(1, 10);
        tenCycles.sample(0, 10);
        check((tenCycles.damage == 1) == (cycle == 9), "full_limit_calibration");
    }
    for (double dt : {1. / 60., 1. / 120.}) {
        Rig rig;
        rig.prefab("test.fatigue_anchor", BodyMotion::staticBody, {1, 1, 1});
        rig.prefab("test.fatigue_load", BodyMotion::dynamic, {1, 1, 1});
        rig.start();
        rig.backend.setGravity({0, 0, 0});
        auto &server = rig.world->physicsModels();
        const auto a = rig.spawn("test.fatigue_anchor", {0, 2, 0});
        const auto b = rig.spawn("test.fatigue_load", {2, 2, 0});
        const auto c = rig.spawn("test.fatigue_anchor", {0, 2, 4});
        const auto d = rig.spawn("test.fatigue_load", {2, 2, 4});
        rig.zero(b);
        rig.zero(d);
        JointDesc joint;
        joint.kind = "distance";
        joint.a = a; joint.b = b;
        joint.minimum = joint.maximum = 2;
        joint.structural = StructuralSection{"core:concrete", .0002, 3};
        auto repeated = server.createJoint("test", joint);
        joint.a = c; joint.b = d;
        auto held = server.createJoint("test", joint);
        check(repeated && held, "fatigue_pair");
        const auto load = [&](double force, unsigned steps = 3) {
            for (unsigned frame = 0; frame < steps; ++frame) {
                check(!server.apply("test", b, {{force, 0, 0}}), "cyclic_load");
                check(!server.apply("test", d, {{480, 0, 0}}), "constant_load");
                rig.step(1, dt);
            }
        };
        constexpr double increment = .8 * .8 * .8 / 3;
        load(480);
        load(0);
        near(server.getJoint("test", repeated.handle)->fatigue.damage, increment, 1e-4, "one_complete_cycle");
        load(480);
        auto saved = physicsSaveRead(physicsSaveJson(server.save()));
        check(saved.joints[0].fatigue.direction == 1, "unfinished_cycle_saved");
        near(saved.joints[0].fatigue.peak, .8, 1e-4, "saved_peak");
        check(!server.removeJoint("test", repeated.handle) && !server.removeJoint("test", held.handle),
              "replace_with_saved_joints");
        server.restore(saved);
        load(480);
        auto links = server.joints("test");
        repeated.handle = links[0].handle;
        held.handle = links[1].handle;
        near(links[0].fatigue.damage, increment, 1e-4, "reloading_does_not_count_cycle_twice");
        load(0);
        near(server.getJoint("test", repeated.handle)->fatigue.damage, 2 * increment, 1e-4, "restored_cycle_completes");
        for (unsigned cycle = 3; cycle <= 6; ++cycle) {
            load(480);
            load(0);
            const auto state = server.getJoint("test", repeated.handle);
            check(state->state.broken == (cycle == 6), "exact_failure_cycle");
        }
        const auto constant = server.getJoint("test", held.handle);
        check(!constant->state.broken && constant->fatigue.damage == 0, "constant_load_no_cycles");
        const auto events = server.events("test", 0);
        check(events.size() == 1 && events[0].kind == "joint_broken" &&
              events[0].values.at("fatigue_failure") == 1 && !events[0].values.count("structural_failure"),
              "single_fatigue_break_reason");
        near(events[0].values.at("fatigue_peak_utilization"), .8, 1e-4, "break_carries_peak_utilization");
    }
    std::cout << "Fatigue: six cycles vs steady load, 60/120 Hz, saved open cycle PASS\n";
}
void structuralSections() {
    for (double dt : {1. / 60., 1. / 120.}) {
        for (bool tension : {true, false}) {
            Rig rig;
            rig.prefab("test.anchor", BodyMotion::staticBody, {1, 1, 1});
            rig.prefab("test.load", BodyMotion::dynamic, {1, 1, 1});
            rig.start();
            rig.backend.setGravity({0, 0, 0});
            auto &server = rig.world->physicsModels();
            const auto anchor = rig.spawn("test.anchor", {0, 2, 0});
            const auto thin = rig.spawn("test.load", {2, 2, 0});
            const auto otherAnchor = rig.spawn("test.anchor", {0, 2, 3});
            const auto thick = rig.spawn("test.load", {2, 2, 3});
            rig.zero(thin);
            rig.zero(thick);
            JointDesc joint;
            joint.kind = "distance";
            joint.a = anchor;
            joint.b = thin;
            joint.minimum = joint.maximum = 2;
            // Core concrete has a tenfold difference between nominal tensile and compressive strength.
            joint.structural = StructuralSection{"core:concrete", .0001};
            const auto thinLink = server.createJoint("test", joint);
            check(bool(thinLink), "thin_section_joint");
            joint.a = otherAnchor;
            joint.b = thick;
            joint.structural->area = .0004;
            const auto thickLink = server.createJoint("test", joint);
            check(bool(thickLink), "thick_section_joint");
            const auto force = tension ? 500. : -500.;
            for (unsigned i = 0; i < 5; ++i) {
                check(!server.apply("test", thin, {{force, 0, 0}}), "load_thin");
                check(!server.apply("test", thick, {{force, 0, 0}}), "load_thick");
                rig.step(1, dt);
            }
            const auto weak = server.getJoint("test", thinLink.handle)->state;
            const auto strong = server.getJoint("test", thickLink.handle)->state;
            check(weak.broken == tension && !strong.broken && weak.structural && strong.structural,
                  "axial_strength_uses_correct_mode");
            near(*weak.axialForce, force, 1, "force_from_signed_impulse");
            near(weak.structural->stress, force / .0001, 1e4, "thin_axial_stress");
            near(strong.structural->stress, force / .0004, 2.5e3, "thick_axial_stress");
            near(*strong.structural->strength, tension ? 3e6 : 30e6, .1, "material_strength");
            auto events = server.events("test", 0);
            if (tension) {
                check(events.size() == 1 && events.front().kind == "joint_broken" &&
                      events.front().values.at("structural_failure") == 1 &&
                      events.front().material == "core:concrete", "single_section_failure_event");
                check(rig.backend.read(thin).velocity.x > 0, "released_body_still_simulates");
            } else {
                check(events.empty(), "compression_500_n_safe");
                check(!server.apply("test", thin, {{-4000, 0, 0}}), "compressive_overload");
                rig.step(1, dt);
                events = server.events("test", 0);
                check(events.size() == 1 && events.front().values.at("structural_failure") == -1,
                      "compression_failure_separate_from_tension");
            }
            const auto saveJson = physicsSaveJson(server.save());
            const auto saved = physicsSaveRead(saveJson);
            check(saved.joints.size() == 1 && saved.joints[0].description.structural &&
                  saved.joints[0].description.structural->material == "core:concrete", "save_section_and_omit_broken");
            near(saved.joints[0].description.structural->area, .0004, 1e-12, "restore_section_area");
            auto legacy = saveJson;
            legacy["joints"][0].erase("structural");
            check(!physicsSaveRead(legacy).joints[0].description.structural, "legacy_joint_save");
            check(!server.removeJoint("test", thickLink.handle), "remove_section_before_restore");
            server.restore(saved);
            rig.step(1, dt);
            const auto restored = server.joints("test");
            check(restored.size() == 2 && restored.back().description.structural &&
                  !restored.back().state.broken, "restored_section_joint_active");
        }
    }
    std::cout << "Structural sections: tension/compression, 60/120 Hz, save/restore PASS\n";
}
void materialContactRules() {
    Rig r(true, 2);
    r.prefab("test.ramp", BodyMotion::staticBody, {14, .4, 3});
    r.prefab("test.box", BodyMotion::dynamic, {.8, .8, .8});
    r.start();
    auto &server = r.world->physicsModels();
    auto rubber = *r.world->materials().get("core:steel");
    rubber.id = "test:rubber_pad";
    check(!r.world->registerMaterial(rubber, "test"), "register_pad_material");
    auto ramp = r.spawn("test.ramp", {0, 3.8, 0});
    constexpr double angle = -.35;
    const std::array<double, 4> rotation{std::cos(angle / 2), 0, 0, std::sin(angle / 2)};
    const auto downhill = rotate(rotation, {1, 0, 0});
    const auto origin = add({0, 3.8, 0}, rotate(rotation, {-4, .605, 0}));
    auto box = r.spawn("test.box", origin);
    check(r.world->setRotation(ramp, rotation) == EntityError::none &&
          r.world->setRotation(box, rotation) == EntityError::none, "ramp_pose");
    materials::Instance steel; steel.id = "core:steel";
    materials::Instance pad; pad.id = rubber.id;
    check(!r.world->setMaterial(ramp, pad, "test") && !r.world->setMaterial(box, steel, "test"),
          "assign_pair");
    check(bool(server.addModel("test", box, "core:rigid_body", {{"gravity_factor", 1.}, {"linear_damping", 0.}})),
          "enable_gravity");
    check(!server.observeSliding("test", box, true) && server.observeSliding("foreign", box, true),
          "observer_ownership");
    check(server.setContactRule("foreign", steel.id, pad.id, ContactCoefficients{.03, {}}) &&
          server.setContactRule("test", steel.id, "core:wood", ContactCoefficients{.03, {}}) &&
          server.setContactRule("test", steel.id, pad.id, ContactCoefficients{-1., {}}),
          "reject_unsigned_or_invalid_rule");
    check(!server.setContactRule("test", steel.id, pad.id, ContactCoefficients{.9, {}}), "grip_rule");
    r.step(90);
    const auto heldDistance = dot(sub(r.backend.read(box).position, origin), downhill);
    check(std::abs(heldDistance) < .03 && server.events("test", 0).empty(), "grip_at_rest");
    check(r.backend.read(box).sleeping, "sleeps_on_grip");
    check(!server.setContactRule("test", pad.id, steel.id, ContactCoefficients{.03, .02}),
          "symmetric_rule_live_update");
    r.step(90);
    const auto slideDistance = dot(sub(r.backend.read(box).position, origin), downhill);
    check(slideDistance > 2.8, "live_rule_moves_sleeping_box");
    const auto during = server.events("test", 0);
    check(during.size() >= 2 && during.size() <= 7 && during[0].kind == "slide_begin",
          "slide_report_is_coalesced");
    for (const auto &e : during) {
        check(e.entity == box && e.other == ramp && e.material == steel.id && e.otherMaterial == pad.id,
              "oriented_slide_pair");
        near(e.values.at("effective_friction"), .03, 1e-6, "actual_friction");
        near(e.values.at("effective_restitution"), .02, 1e-6, "actual_restitution");
        check(e.values.at("pair_rule_applied") == 1 && dot(e.normal, rotate(rotation, {0, -1, 0})) > .98,
              "slide_solver_data");
    }
    auto frame = physicsFrameRead(physicsFrameJson(server.snapshot("test")));
    check(frame.events[0].material == steel.id && frame.events[0].otherMaterial == pad.id,
          "slide_material_roundtrip");
    check(r.world->remove(ramp, "test") == EntityError::none, "remove_slide_partner");
    const auto end = server.events("test", during.back().sequence);
    check(end.size() == 1 && end[0].kind == "slide_end", "close_slide_on_removal");
    r.step(20);
    check(server.events("test", end.back().sequence).empty(), "slide_end_only_once");
    check(!server.setContactRule("test", steel.id, pad.id, std::nullopt), "remove_contact_override");
    const auto fallbackRamp = r.spawn("test.ramp", {0, 3.8, 0});
    check(r.world->setRotation(fallbackRamp, rotation) == EntityError::none &&
          r.world->setRotation(box, rotation) == EntityError::none &&
          r.world->setPosition(box, origin, "test") == EntityError::none &&
          !r.world->setMaterial(fallbackRamp, pad, "test"), "reset_fallback_ramp");
    r.step(90);
    near(dot(sub(r.backend.read(box).position, origin), downhill), 0, .03, "default_jolt_friction_restored");
    check(server.events("test", end.back().sequence).empty(), "fallback_no_false_slide");
    std::cout << "Ramp held=" << heldDistance << " m, slide=" << slideDistance
              << " m, events=" << during.size() + end.size() << "\n";
}
void dynamics() {
    Rig r;
    r.prefab("test.body", BodyMotion::dynamic, {1, 1, 1});
    r.start();
    r.backend.setGravity({0, 0, 0});
    auto id = r.spawn("test.body", {0, 0, 0});
    r.zero(id);
    for (int i = 0; i < 60; ++i) {
        check(!r.world->physicsModels().apply("test", id, {{4, 0, 0}}), "force_command");
        r.step(1);
    }
    near(r.world->get(id)->velocity.x, 2, .02, "F=ma");
    check(!r.world->physicsModels().apply("test", id, {{2, 0, 0}, {}, false, false, true}),
          "impulse_command");
    r.step(1);
    near(r.world->get(id)->velocity.x, 3, .02, "J=delta_p");
    Force torque;
    torque.value = {0, 0, 2};
    torque.torque = true;
    for (int i = 0; i < 60; ++i) {
        r.world->physicsModels().apply("test", id, torque);
        r.step(1);
    }
    near(r.world->get(id)->angularVelocity.z, 6, .12, "torque_inertia");
    auto sample = r.world->physicsModels().body(id);
    check(sample && sample->inverseInertia[8] > 2.9, "inertia_exposed");
    auto snap = r.world->physicsModels().snapshot();
    Replica replica;
    check(replica.accept(snap), "replica_accept");
    check(!replica.accept(snap), "reject_stale_replica");
    snap.bodies[0].position.x = 999;
    near(r.world->get(id)->position.x, sample->position.x, 1e-9, "client_copy_cannot_move_server");
    r.step(1);
    check(replica.accept(r.world->physicsModels().snapshot()), "replica_next");
    check(bool(replica.interpolate(id, .5)), "client_interpolation");
    check(r.world->physicsModels().apply("other", id, {{1, 0, 0}}) != nullptr, "force_ownership");
    std::cout << "[PHYSICS] Newton impulse inertia ownership and passive replication PASS\n";
}
void collisions() {
    for (double restitution : {0., 1.}) {
        Rig r;
        r.prefab("test.body", BodyMotion::dynamic, {.5, .5, .5});
        r.start();
        r.backend.setGravity({0, 0, 0});
        auto a = r.spawn("test.body", {-1, 0, 0}), b = r.spawn("test.body", {1, 0, 0});
        r.zero(a);
        r.zero(b);
        materials::Definition m;
        m.id = "test:collision";
        m.physics.density = 16;
        m.physics.friction = 0;
        m.physics.restitution = restitution;
        check(!r.world->registerMaterial(m, "test"), "collision_material");
        for (auto id : {a, b}) {
            check(!r.world->setMaterial(id, {m.id}, "test"), "collision_assign");
            check(bool(r.world->physicsModels().addModel("test", id, "core:impact", {})), "impact_bind");
        }
        r.world->setVelocity(a, {3, 0, 0}, "test");
        r.world->setVelocity(b, {-1, 0, 0}, "test");
        r.step(80);
        const auto va = r.world->get(a)->velocity.x, vb = r.world->get(b)->velocity.x;
        near(2 * va + 2 * vb, 4, .08, "momentum_conservation");
        near(va, restitution > 0 ? -1 : 1, .12, "collision_velocity_a");
        near(vb, restitution > 0 ? 3 : 1, .12, "collision_velocity_b");
        auto events = r.world->physicsModels().events("test", 0);
        check(!events.empty(), "contact_registered");
        const auto &e = events.front();
        near(e.values.at("normal_speed"), 4, .1, "closing_speed");
        near(e.values.at("normal_impulse"), restitution > 0 ? 8 : 4, .5, "collision_impulse_estimate");
        near(e.values.at("damage_energy_available"), restitution > 0 ? 0 : 8, .2,
             "dissipated_relative_energy");
        std::cout << "[PHYSICS] collision e=" << restitution << " va=" << va << " vb=" << vb
                  << " J_est=" << e.values.at("normal_impulse") << " PASS\n";
    }
}
void energyLedgerCases() {
    ImpactEnergyLedger ledger;
    ledger.kineticBefore = 100; ledger.kineticAfter = 30;
    ledger.externalWork = 5; ledger.dampingLoss = 10;
    near(ledger.available(), 65, 1e-9, "ledger_measured_loss");
    near(ledger.allocate(65, .5), 32.5, 1e-9, "allocation_is_separate_from_loss");
    near(ledger.allocate(65, 1), 32.5, 1e-9, "second_consumer_cannot_double_spend");
    ledger.surfaceWork(15); ledger.motion(20);
    near(ledger.values().at("unresolved_loss"), 30, 1e-9, "ledger_reconciles_all_expenses");
    near(ledger.kineticAfter + ledger.fragmentMotion + ledger.fractureWork + ledger.dampingLoss +
         ledger.values().at("unresolved_loss"), ledger.kineticBefore + ledger.externalWork, 1e-9,
         "debris_not_extra_energy_after_solver");
    ledger.complete = false;
    near(ledger.allocate(1000, 1), 0, 1e-9, "unknown_energy_fails_closed");
    ImpactEnergyLedger gain; gain.kineticAfter = 5;
    near(gain.available(), 0, 1e-9, "numerical_gain_not_damage");
    near(gain.values().at("numerical_gain"), 5, 1e-9, "numerical_gain_reported");
    // One cube simultaneously hits two distinct supported panels. Both damage
    // models must share ONE actual loss, even with multiple contact manifolds.
    Rig r;
    r.prefab("test.cube", BodyMotion::dynamic, {.7, .7, .7}, 100);
    r.prefab("test.panel", BodyMotion::staticBody, {1, 3, .3}, 100);
    r.start(); r.backend.setGravity({0, 0, 0});
    auto cube = r.spawn("test.cube", {0, 0, 1}); r.zero(cube);
    materials::Definition concrete; concrete.id = "test:weak";
    concrete.physics.density = 2400;
    concrete.physics.mechanics = {{"young_modulus", 30e9}, {"tensile_strength", 1},
                                  {"compressive_strength", 1}, {"fracture_energy", 100}};
    check(!r.world->registerMaterial(concrete, "test"), "ledger_material");
    for (double x : {-.5, .5}) {
        auto panel = r.spawn("test.panel", {x, 0, 0});
        r.world->setMaterial(panel, {concrete.id}, "test");
        check(bool(r.world->physicsModels().addModel("test", panel, "core:damage_accumulation", {})),
              "two_wall_damage_models");
    }
    r.world->setVelocity(cube, {0, 0, -10}, "test");
    const auto initial = .5 * r.world->get(cube)->physics.mass * 100;
    r.step(30);
    std::map<double, double> allocations;
    unsigned consumers = 0, auditEvents = 0;
    for (const auto &e : r.world->physicsModels().events("test", 0)) {
        if (e.kind == "damage" && e.values.at("damage_allocation") > 0) {
            ++consumers;
            allocations[e.values.at("impact_ledger_id")] += e.values.at("damage_allocation");
        }
        if (e.kind == "impact_energy") {
            ++auditEvents;
            const auto &v = e.values;
            near(allocations[v.at("impact_ledger_id")], v.at("damage_allocation"), .01,
                 "shared_allocation_report_matches_consumers");
            check(v.at("damage_allocation") <= initial + .01, "multi_contact_loss_not_counted_twice");
            near(v.at("kinetic_before") + v.at("external_work") + v.at("numerical_gain"),
                 v.at("kinetic_after") + v.at("damping_loss") + v.at("fracture_work") +
                 v.at("fragment_motion") + v.at("other_loss") + v.at("unresolved_loss"), .02, "native_ledger_balance");
        }
    }
    check(consumers == 2 && auditEvents > 0, "both_panels_share_real_collision_budget");
    // A spinning sphere hits a wall while an external tangential force acts.
    // Audit must include retained spin and actual F dot displacement, not merely
    // the projectile's incident translational energy.
    Rig spinning;
    spinning.prefab("test.ball", BodyMotion::dynamic, {.5, .5, .5}, 2, ColliderShape::sphere);
    spinning.prefab("test.wall", BodyMotion::staticBody, {4, 4, .3}, 100);
    spinning.start(); spinning.backend.setGravity({0, 0, 0});
    const auto ball = spinning.spawn("test.ball", {0, 0, 1});
    spinning.spawn("test.wall", {}); spinning.zero(ball);
    spinning.world->physicsModels().addModel("test", ball, "core:impact", {});
    spinning.world->setVelocity(ball, {2, 0, -10}, "test");
    Force spin; spin.value = {0, 0, .5}; spin.impulse = true; spin.torque = true;
    spinning.world->physicsModels().apply("test", ball, spin);
    bool measured = false;
    for (unsigned i = 0; i < 20 && !measured; ++i) {
        const auto before = *spinning.world->get(ball);
        spinning.world->physicsModels().apply("test", ball, {{1, 0, 0}});
        spinning.step(1);
        for (const auto &event : spinning.world->physicsModels().events("test", 0)) {
            if (event.kind != "impact_energy") continue;
            const auto &v = event.values;
            const auto inertia = .4 * before.physics.mass * .25 * .25;
            const auto ke = .5 * before.physics.mass * dot(before.velocity, before.velocity) +
                            .5 * inertia * dot(before.angularVelocity, before.angularVelocity);
            near(v.at("kinetic_before"), ke, .02, "retained_rotation_in_before_energy");
            near(v.at("external_work"), spinning.world->get(ball)->position.x - before.position.x,
                 1e-5, "actual_force_displacement_work");
            check(v.at("external_work") > 0 && v.at("kinetic_after") > 1, "work_and_retained_motion_not_damage");
            measured = true;
        }
    }
    check(measured, "spinning_real_contact_audited");
    std::cout << "[ENERGY] shared contacts, single expense, numerical gain and debris accounting PASS\n";
}
double slide(double friction) {
    Rig r;
    r.prefab("test.floor", BodyMotion::staticBody, {20, .2, 20}, 100);
    r.prefab("test.body", BodyMotion::dynamic, {1, 1, 1});
    r.start();
    r.spawn("test.floor", {0, -.1, 0});
    auto b = r.spawn("test.body", {0, .55, 0});
    materials::Definition d;
    d.id = "test:slide";
    d.physics.density = 2;
    d.physics.friction = friction;
    d.physics.restitution = 0;
    r.world->registerMaterial(d, "test");
    r.world->setMaterial(b, {d.id}, "test");
    d.id = "test:floor";
    d.physics.friction = 1;
    r.world->registerMaterial(d, "test");
    r.world->setMaterial(1, {d.id}, "test");
    check(bool(r.world->physicsModels().addModel(
              "test", b, "core:rigid_body",
              {{"gravity_factor", 1.}, {"linear_damping", 0.}, {"angular_damping", 0.}})),
          "slide_model");
    r.step(60);
    r.world->setVelocity(b, {5, 0, 0}, "test");
    r.step(45);
    return std::abs(r.world->get(b)->velocity.x);
}





void springRecoil() {
    for(bool anchored:{false,true})for(bool compressed:{false,true})for(double speed:{-2.,2.}) {
        Rig r;r.prefab("test.anchor",anchored?BodyMotion::staticBody:BodyMotion::dynamic,{.2,.2,.2},2);
        r.prefab("test.load",BodyMotion::dynamic,{.2,.2,.2},5);r.start();r.backend.setGravity({0,0,0});
        const double x=compressed?1.75:2.25, fraction=anchored?.5:1.;
        const auto a=r.spawn("test.anchor",{}),b=r.spawn("test.load",{x,0,0});
        const auto ca=r.spawn("test.anchor",{0,10,0}),cb=r.spawn("test.load",{x,10,0});r.zero(b);r.zero(cb);
        if(!anchored){r.zero(a);r.zero(ca);r.world->setVelocity(a,{1,0,0},"test");r.world->setVelocity(ca,{1,0,0},"test");}
        r.world->setVelocity(b,{speed,0,0},"test");r.world->setVelocity(cb,{speed,0,0},"test");
        JointDesc d;d.kind="spring";d.a=a;d.b=b;d.minimum=d.maximum=2;d.frequency=1;d.damping=.1;d.breakForce=.001;d.breakMotionFraction=fraction;
        const auto h=r.world->physicsModels().createJoint("test",d);check(bool(h),"recoil_spring_created");
        auto saved=physicsSaveJson(r.world->physicsModels().save());auto round=physicsSaveRead(saved);
        near(round.joints[0].description.breakMotionFraction,fraction,0,"recoil_fraction_persisted");
        saved["joints"][0].erase("break_motion_fraction");near(physicsSaveRead(saved).joints[0].description.breakMotionFraction,0,0,"legacy_save_defaults_no_recoil");
        saved["joints"][0]["break_motion_fraction"]=2;bool invalid=false;try{physicsSaveRead(saved);}catch(...){invalid=true;}check(invalid,"invalid_saved_fraction_rejected");
        d.a=ca;d.b=cb;d.breakMotionFraction=0;check(bool(r.world->physicsModels().createJoint("test",d)),"no_recoil_control_created");
        r.step(1,1./120);
        const auto state=r.world->physicsModels().getJoint("test",h.handle)->state;const auto q=state.breakEnergy;const auto release=q.release;
        check(state.broken&&q.available,"real_threshold_retires_spring");
        const bool opposed=dot(sub(r.backend.read(ca).velocity,r.backend.read(cb).velocity),{compressed?-1.:1.,0,0})<0;
        if(opposed) {
            check(release.status==JointReleaseStatus::opposedMotion,"opposed_load_never_instantly_reversed");
            near(release.motion,0,0,"opposed_path_no_spending");
            near(length(sub(r.backend.read(b).velocity,r.backend.read(cb).velocity)),0,1e-6,"opposed_path_unchanged_velocity");
            near(q.unresolvedLoss,q.retiredPotential,0,"opposed_path_retired_store_unresolved");
            std::cout<<"[SPRING RECOIL] fixed="<<anchored<<" compressed="<<compressed<<" speed="<<speed<<" opposed_motion rejected PASS\n";
            continue;
        }
        check(release.status==JointReleaseStatus::applied,"real_threshold_applies_recoil");
        check(release.motion>0&&release.motion<=release.requested&&release.requested<=q.retiredPotential,"motion_spends_only_retired_store_fraction");
        near(release.requested,q.retiredPotential*fraction,1e-8,"requested_fraction_exact");
        near(release.motion+q.unresolvedLoss,q.retiredPotential,1e-8,"retirement_ledger_closes_once");
        auto K=[&](EntityId id){return r.world->physicsModels().body(id)->motion==BodyMotion::dynamic?actualKinetic(*r.world->physicsModels().body(id),r.backend.read(id)):0.;};
        near(K(a)+K(b)-K(ca)-K(cb),release.motion,2e-5,"actual_K_gain_matches_spent_energy");
        near(release.kineticAfter-release.kineticBefore,release.motion,2e-7,"transaction_kinetic_samples_close");
        const auto momentum=sub(add(mul(r.backend.read(a).velocity,anchored?0:2),mul(r.backend.read(b).velocity,5)),
            add(mul(r.backend.read(ca).velocity,anchored?0:2),mul(r.backend.read(cb).velocity,5)));
        near(length(add(momentum,release.supportImpulse)),0,3e-5,"dynamic_momentum_plus_support_reaction_conserved");
        if(!anchored)near(length(release.supportImpulse),0,0,"two_free_bodies_no_external_reaction");
        else check(length(release.supportImpulse)>0,"fixed_anchor_reaction_explicit");
        near(length(sub(r.world->get(b)->velocity,r.backend.read(b).velocity)),0,0,"world_and_lua_state_refreshed_same_tick");
        for(const auto &e:r.world->physicsModels().events("test",0))if(e.model==h.handle&&e.kind=="joint_broken") {
            near(e.values.at("break_released_motion"),release.motion,0,"event_reports_real_release_not_zero");
            near(e.values.at("break_damage_allocation"),0,0,"recoil_not_extra_fracture_budget");
        }
        ClientBridge reader(*r.world);
        Script inspect("local j=assert(nc.physics.inspect("+std::to_string(b)+")).joints[1];local q=j.break_energy;assert(j.break_motion_fraction=="+std::to_string(fraction)+" and q.release_status=='applied' and q.released_motion>0 and q.released_motion<=q.requested_motion and q.unresolved_loss>=0 and q.damage_allocation==0);return {}");
        const auto error=reader.loadMod("reader",inspect,"client/main.lua",{},{"physics_debug"});check(error.empty(),error.c_str());
        const auto stored=release.motion;r.step(30,1./120);near(r.world->physicsModels().getJoint("test",h.handle)->state.breakEnergy.release.motion,stored,0,"recoil_not_repeated_on_broken_handle");
        std::cout<<"[SPRING RECOIL] fixed="<<anchored<<" compressed="<<compressed<<" speed="<<speed<<" store="<<q.retiredPotential<<" requested="<<release.requested<<" gained="<<release.motion<<" PASS\n";
    }
    for(int rejection:{0,1,2,3}) {
        Rig r;r.prefab("test.anchor",BodyMotion::staticBody,{.1,.1,.1});r.prefab("test.load",BodyMotion::dynamic,{.4,.4,.4},2);
        r.start();r.backend.setGravity({0,0,0});auto a=r.spawn("test.anchor",{}),b=r.spawn("test.load",{rejection==2?10.:2.25,0,0});r.zero(b);
        JointDesc d;d.kind="spring";d.a=a;d.b=b;d.minimum=d.maximum=2;d.frequency=1;d.damping=.1;d.breakForce=.001;d.breakMotionFraction=1;
        if(rejection==0){d.automatic=false;d.anchorA={0,0,0};d.anchorB={2.25,.15,0};}
        if(rejection==2){r.world->setVelocity(b,{-1,0,0},"test");}
        if(rejection==2)check(!r.world->physicsModels().updateModel("test",r.world->physicsModels().models("test")[0].handle,{{"max_linear_speed",5.}}),"limit_fixture");
        if(rejection==3){r.prefab("test.wall",BodyMotion::staticBody,{.4,2,2});r.spawn("test.wall",{2.5,0,0});}
        const auto h=r.world->physicsModels().createJoint("test",d);check(bool(h),"rejected_recoil_spring");
        if(rejection==1){d.breakForce=0;d.breakMotionFraction=0;check(bool(r.world->physicsModels().createJoint("test",d)),"shared_constraint_fixture");}
        d.breakMotionFraction=1.1;check(!r.world->physicsModels().createJoint("test",d),"invalid_new_fraction_rejected");
        r.step(1,1./120);const auto q=r.world->physicsModels().getJoint("test",h.handle)->state.breakEnergy;
        check(q.recorded&&q.available,"rejection_still_retires_spring");
        const auto expected=rejection==0?JointReleaseStatus::unsupported:rejection==1?JointReleaseStatus::sharedConstraint:rejection==2?JointReleaseStatus::speedLimit:JointReleaseStatus::contact;
        check(q.release.status==expected,"recoil_rejection_reason_correct");near(q.release.motion,0,0,"rejected_release_spends_nothing");near(q.unresolvedLoss,q.retiredPotential,0,"rejected_store_stays_unresolved");
    }
    {
        Rig r;r.prefab("test.anchor",BodyMotion::staticBody,{.1,.1,.1});r.prefab("test.load",BodyMotion::dynamic,{.2,.2,.2},2);r.start();
        auto a=r.spawn("test.anchor",{}),b=r.spawn("test.load",{2,0,0});
        ClientBridge client(*r.world);
        Script create("local h=assert(nc.physics.create_joint{type='spring',a="+std::to_string(a)+",b="+std::to_string(b)+",minimum=2,maximum=2,frequency=1,break_force=10,break_motion_fraction=0.75});local j=nc.physics.get_joints()[1];assert(j.break_motion_fraction==0.75);assert(nc.physics.remove_joint(h));assert(not nc.physics.create_joint{type='spring',a="+std::to_string(a)+",b="+std::to_string(b)+",frequency=1,break_motion_fraction=2});return {}");
        const auto error=client.loadMod("test",create,"client/main.lua",{},{"physics_models"});check(error.empty(),error.c_str());
    }
    {
        Rig r;r.prefab("test.anchor",BodyMotion::staticBody,{.1,.1,.1});r.prefab("test.load",BodyMotion::dynamic,{.2,.2,.2},2);
        r.start();r.backend.setGravity({0,0,0});auto a=r.spawn("test.anchor",{}),b=r.spawn("test.load",{2.25,0,0});r.zero(b);
        JointDesc d;d.kind="spring";d.a=a;d.b=b;d.minimum=d.maximum=2;d.frequency=1;d.damping=.1;
        const auto h=r.world->physicsModels().createJoint("test",d);check(bool(h),"host_release_once_fixture");r.step(1,1./120);
        const double store=r.world->physicsModels().getJoint("test",h.handle)->state.energy.potentialAfter;
        auto *backend=r.backend.models();
        near(backend->releaseJointEnergy(h.handle,store*2).motion,0,0,"overbudget_host_release_rejected");
        auto first=backend->releaseJointEnergy(h.handle,store*.5);check(first.status==JointReleaseStatus::applied,"host_release_once_applied");
        const auto velocity=r.backend.read(b).velocity;
        auto second=backend->releaseJointEnergy(h.handle,store*.5);check(second.status!=JointReleaseStatus::applied,"cannot_spend_store_twice_before_removal");
        near(length(sub(velocity,r.backend.read(b).velocity)),0,0,"second_host_release_has_no_effect");
        check(!r.world->physicsModels().removeJoint("test",h.handle),"host_release_transaction_remove");
    }
    std::cout<<"[SPRING RECOIL] retired-store spending, momentum, support reaction and rejection guards PASS\n";
}

void breakEnergy() {
    for(double dt:{1./30,1./60,1./120})for(bool rotating:{false,true}) {
        Rig r;r.prefab("test.anchor",BodyMotion::staticBody,{.1,.1,.1});
        r.prefab("test.load",BodyMotion::dynamic,{.4,.4,.4},2);r.start();r.backend.setGravity({0,0,0});
        const auto a=r.spawn("test.anchor",{}),b=r.spawn("test.load",{2.25,0,0});r.zero(b);
        const auto ca=r.spawn("test.anchor",{0,10,0}),cb=r.spawn("test.load",{2.25,10,0});r.zero(cb);
        JointDesc d;d.kind="spring";d.a=a;d.b=b;d.minimum=d.maximum=2;d.frequency=1;d.damping=.1;d.breakForce=.001;
        if(rotating){d.automatic=false;d.anchorA={0,0,0};d.anchorB={2.25,.15,0};}
        const auto h=r.world->physicsModels().createJoint("test",d);check(bool(h),"break_spring_created");
        d.a=ca;d.b=cb;d.breakForce=0;d.anchorA.y+=10;d.anchorB.y+=10;
        const auto control=r.world->physicsModels().createJoint("test",d);check(bool(control),"unbroken_removal_control");
        check(!r.world->physicsModels().getJoint("test",h.handle)->state.breakEnergy.recorded,"unbroken_not_retired");
        r.step(1,dt);
        const auto j=*r.world->physicsModels().getJoint("test",h.handle);const auto e=j.state.energy;const auto q=j.state.breakEnergy;
        check(j.state.broken&&q.recorded&&q.available&&q.tick==r.world->physicsModels().tick(),"threshold_break_has_current_record");
        check(q.retiredPotential>0,"loaded_spring_has_nonzero_retired_store");
        near(q.retiredPotential,e.potentialAfter,0,"retire_postsolve_not_prestep_potential");
        near(q.unresolvedLoss,q.retiredPotential,0,"all_retired_store_unresolved_not_fabricated_material_work");
        const auto bstate=r.backend.read(b),cstate=r.backend.read(cb);
        near(length(sub(bstate.velocity,cstate.velocity)),0,1e-6,"break_does_not_inject_linear_impulse");
        near(length(sub(bstate.angularVelocity,cstate.angularVelocity)),0,1e-6,"break_does_not_inject_angular_impulse");
        near(actualKinetic(*r.world->physicsModels().body(b),bstate),e.solverWarmWork+e.solverVelocityWork+e.solverPositionKineticWork,3e-4,"break_frame_K_only_actual_solver_work");
        check(!r.world->physicsModels().removeJoint("test",control.handle),"control_explicit_remove");
        const double before=actualKinetic(*r.world->physicsModels().body(b),r.backend.read(b));
        r.step(60,dt);
        near(actualKinetic(*r.world->physicsModels().body(b),r.backend.read(b)),before,3e-4,"separated_part_keeps_motion_no_delayed_recoil");
        near(length(sub(r.backend.read(b).velocity,r.backend.read(cb).velocity)),0,1e-6,"detached_motion_matches_explicit_removal_control");
        const auto frozen=r.world->physicsModels().getJoint("test",h.handle)->state.breakEnergy;
        check(frozen.tick==q.tick&&frozen.retiredPotential==q.retiredPotential,"break_record_not_recounted_each_step");
        unsigned count=0;for(const auto &event:r.world->physicsModels().events("test",0))if(event.kind=="joint_broken") {
            ++count;check(event.model==h.handle,"explicit_remove_not_gameplay_break");
            near(event.values.at("break_retired_potential"),q.retiredPotential,0,"event_retired_energy");
            near(event.values.at("break_unresolved_loss"),q.unresolvedLoss,0,"event_unresolved_energy");
            near(event.values.at("break_damage_allocation"),0,0,"no_second_damage_budget");
            near(event.values.at("break_released_motion"),0,0,"no_fabricated_recoil");
        }
        check(count==1,"one_threshold_break_event_only");
        ClientBridge reader(*r.world);
        Script probe("local d=assert(nc.physics.inspect("+std::to_string(b)+"));local j=d.joints[1];local q=j.break_energy;assert(j.broken and q.recorded and q.available and q.estimated and q.tick<d.tick and q.retired_potential>0 and q.unresolved_loss==q.retired_potential and q.released_motion==0 and q.fracture_work==0 and q.damage_allocation==0);return {}");
        const auto error=reader.loadMod("reader",probe,"client/main.lua",{},{"physics_debug"});check(error.empty(),error.c_str());
        std::cout<<"[BREAK ENERGY] dt="<<dt<<" offset="<<rotating<<" retired="<<q.retiredPotential<<" unresolved="<<q.unresolvedLoss<<" K="<<before<<" PASS\n";
    }
    {
        Rig r;r.prefab("test.anchor",BodyMotion::staticBody,{.1,.1,.1});r.prefab("test.load",BodyMotion::dynamic,{.2,.2,.2},2);
        r.start();r.backend.setGravity({0,0,0});const auto a=r.spawn("test.anchor",{}),b=r.spawn("test.load",{1,0,0});r.zero(b);
        JointDesc d;d.kind="fixed";d.a=a;d.b=b;d.breakForce=.001;
        const auto h=r.world->physicsModels().createJoint("test",d);check(bool(h),"unsupported_fixed_break_created");r.world->setVelocity(b,{2,0,0},"test");r.step(1);
        const auto q=r.world->physicsModels().getJoint("test",h.handle)->state;
        check(q.broken&&q.breakEnergy.recorded&&!q.breakEnergy.available,"unsupported_energy_unknown_not_measured_zero");
    }
    std::cout<<"[BREAK ENERGY] threshold retirement, no recoil, single event and Lua diagnostics PASS\n";
}

void constraintWork() {
    struct Pose {Position position,velocity,angular;};
    struct Run {std::vector<Pose> poses;double warm=0;bool contact=false,different=false,broken=false,published=false;};
    auto run=[&](bool audit,unsigned workers,bool wall,bool chain) {
        Rig r(audit,workers);r.prefab("test.anchor",BodyMotion::staticBody,{.1,.1,.1});
        r.prefab("test.load",BodyMotion::dynamic,{.2,.2,.2},2,ColliderShape::sphere);
        r.prefab("test.wall",BodyMotion::staticBody,{.2,2,2});r.start();r.backend.setGravity({0,0,0});
        EntityId last=r.spawn("test.anchor",{});std::vector<EntityId> bodies;std::vector<Handle> joints;
        const unsigned count=chain?8:1;
        for(unsigned i=0;i<count;++i) {
            const auto b=r.spawn("test.load",{chain?1.2*(i+1):wall?2.:2.25,0,0});r.zero(b);bodies.push_back(b);
            JointDesc d;d.kind="spring";d.a=last;d.b=b;d.minimum=d.maximum=chain?1:2;d.frequency=wall?2:1;d.damping=.1;
            if(chain && i==3)d.breakForce=1;
            const auto h=r.world->physicsModels().createJoint("test",d);check(bool(h),"trace_constraint_created");joints.push_back(h.handle);last=b;
        }
        if(wall) {r.spawn("test.wall",{2.5,0,0});r.world->setVelocity(bodies[0],{8,0,0},"test");
            check(bool(r.world->physicsModels().addModel("test",bodies[0],"core:impact",{})),"trace_contact_analysis");}
        Run result;
        for(unsigned step=0;step<120;++step) {
            double before=0;for(auto id:bodies)before+=actualKinetic(*r.world->physicsModels().body(id),r.backend.read(id));
            std::vector<Handle> active;for(auto h:joints){const auto j=r.world->physicsModels().getJoint("test",h);if(j&&!j->state.broken)active.push_back(h);}
            r.step(1,wall?1./30:1./120);
            double after=0,work=0;for(auto id:bodies){after+=actualKinetic(*r.world->physicsModels().body(id),r.backend.read(id));const auto b=r.backend.read(id);result.poses.push_back({b.position,b.velocity,b.angularVelocity});}
            for(auto h:active) {
                const auto j=*r.world->physicsModels().getJoint("test",h);const auto &e=j.state.energy;
                result.broken|=j.state.broken;
                if(!audit) {check(!e.solverWorkAvailable,"host_raw_control_has_no_trace");continue;}
                check(e.solverWorkAvailable && e.solverVelocityCalls>0,"real_solver_callbacks_observed");
                check(!e.solverWorkLimited,"trace_not_speed_clamped_in_fixture");
                work+=e.solverWarmWork+e.solverVelocityWork+e.solverPositionKineticWork;result.warm+=std::abs(e.solverWarmWork);
                if(e.contactRemainderAvailable) {
                    if(!result.contact)std::cout<<"[CONSTRAINT SAMPLE] warm="<<e.solverWarmWork<<" velocity="<<e.solverVelocityWork
                        <<" position="<<e.solverPositionKineticWork<<" remainder="<<e.contactRemainderWork<<" midpoint="<<e.contactKineticWork
                        <<" calls="<<e.solverVelocityCalls<<"\n";
                    result.contact=true;
                    near(e.contactRemainderWork+e.solverWarmWork+e.solverVelocityWork+e.solverPositionKineticWork,after-before,2e-4,
                         "measured_constraint_plus_remainder_matches_real_kinetic_change");
                    near(e.tracedSpringChannelBalance-e.contactRemainderWork,e.mechanicalLoss,2e-4,"trace_contact_mechanical_channels_reconcile");
                    result.different|=std::abs(e.contactRemainderWork-e.contactKineticWork)>.01;
                    bool published=false;for(const auto &event:r.world->physicsModels().events("test",0))if(event.kind=="impact_energy"&&event.tick==r.world->physicsModels().tick()) {
                        const auto &v=event.values;
                        check(v.at("joint_solver_work_samples")>0 && v.at("joint_contact_remainder_samples")>0,"measured_work_reaches_real_ledger");
                        near(v.at("damage_allocation"),0,0,"measured_trace_does_not_open_incomplete_damage_budget");published=true;
                    }
                    result.published |= published;
                }
            }
            if(audit&&!wall)near(work,after-before,2e-4,"sum_of_actual_constraint_updates_matches_whole_island_kinetic_delta");
        }
        return result;
    };
    for(bool chain:{false,true})for(bool wall:{false,true}) {
        if(chain&&wall)continue;
        const auto raw=run(false,1,wall,chain),measured=run(true,1,wall,chain);
        check(raw.poses.size()==measured.poses.size(),"raw_and_wrapped_same_sample_count");
        double maximum=0;
        for(std::size_t i=0;i<raw.poses.size();++i) {
            maximum=std::max({maximum,length(sub(raw.poses[i].position,measured.poses[i].position)),
                length(sub(raw.poses[i].velocity,measured.poses[i].velocity)),length(sub(raw.poses[i].angular,measured.poses[i].angular))});
        }
        near(maximum,0,1e-6,"observer_does_not_change_actual_trajectories");
        check(measured.warm>0,"warm_start_work_not_omitted");
        if(wall)check(measured.contact&&measured.different&&measured.published,"actual_constraint_work_distinguishes_midpoint_estimate_and_publishes");
        if(chain)check(measured.broken&&raw.broken,"raw_and_measured_chain_both_break_attachment");
        std::cout<<"[CONSTRAINT WORK] wall="<<wall<<" chain="<<chain<<" raw_vs_audit_max="<<maximum<<" warm_abs="<<measured.warm<<" PASS\n";
    }
    {
        Rig r;r.prefab("test.anchor",BodyMotion::staticBody,{.1,.1,.1});r.prefab("test.rotating",BodyMotion::dynamic,{.4,.4,.4},2);
        r.start();r.backend.setGravity({0,0,0});const auto a=r.spawn("test.anchor",{}),b=r.spawn("test.rotating",{2,0,0});r.zero(b);
        JointDesc d;d.kind="spring";d.a=a;d.b=b;d.automatic=false;d.anchorA={0,0,0};d.anchorB={2,.15,0};
        d.minimum=d.maximum=1;d.frequency=1;d.damping=.1;
        const auto h=r.world->physicsModels().createJoint("test",d);check(bool(h),"offset_trace_constraint");
        bool rotating=false;double maximum=0;
        for(unsigned i=0;i<60;++i) {
            const auto before=actualKinetic(*r.world->physicsModels().body(b),r.backend.read(b));r.step(1,1./120);
            const auto after=actualKinetic(*r.world->physicsModels().body(b),r.backend.read(b));
            const auto e=r.world->physicsModels().getJoint("test",h.handle)->state.energy;
            check(e.solverWorkAvailable,"offset_constraint_real_trace_available");
            const auto measured=e.solverWarmWork+e.solverVelocityWork+e.solverPositionKineticWork;
            maximum=std::max(maximum,std::abs(measured-(after-before)));
            near(measured,after-before,3e-4,"actual_rotational_and_translational_constraint_work");
            rotating|=length(r.world->get(b)->angularVelocity)>.1;
        }
        check(rotating,"offset_trace_fixture_actually_rotates");
        std::cout<<"[CONSTRAINT WORK] rotating offset anchor K closure max="<<maximum<<" PASS\n";
    }
    const auto threaded=run(true,2,false,true);check(threaded.broken,"work_audit_with_multiple_workers");
    std::cout<<"[CONSTRAINT WORK] actual solver work, warm start, raw trajectory controls and broken-chain accounting PASS\n";
}

void springContact() {
    struct Sample {double contactWork=0,totalLoss=0,impulse=0;};
    auto run=[&](double dt,double frequency,double restitution,bool reverse=false,bool external=false,bool movingWall=false) {
        Rig r;r.prefab("test.anchor",BodyMotion::staticBody,{.1,.1,.1});
        r.prefab("test.load",BodyMotion::dynamic,{.2,.2,.2},2,ColliderShape::sphere);
        r.prefab("test.wall",movingWall?BodyMotion::dynamic:BodyMotion::staticBody,{.2,2,2},100);
        r.start();r.backend.setGravity({0,0,0});
        const auto a=r.spawn("test.anchor",{}),b=r.spawn("test.load",{2,0,0}),wall=r.spawn("test.wall",{2.5,0,0});r.zero(b);
        if(movingWall)r.zero(wall);
        auto properties=r.world->get(b)->physics;properties.friction=0;properties.restitution=restitution;
        check(r.backend.setMaterialProperties(b,properties),"spring_contact_restitution");
        JointDesc d;d.kind="spring";d.a=reverse?b:a;d.b=reverse?a:b;d.minimum=d.maximum=2;d.frequency=frequency;d.damping=.05;
        const auto h=r.world->physicsModels().createJoint("test",d);check(bool(h),"spring_contact_joint");
        check(bool(r.world->physicsModels().addModel("test",b,"core:impact",{})),"spring_contact_analysis");
        check(r.world->setVelocity(b,{8,0,0},"test")==EntityError::none,"spring_contact_launch");
        Sample result;bool found=false;
        for(unsigned step=0;step<120;++step) {
            const auto before=actualKinetic(*r.world->physicsModels().body(b),r.backend.read(b));
            if(external){Force f;f.value={1,0,0};check(!r.world->physicsModels().apply("test",b,f),"spring_contact_external_force");}
            r.step(1,dt);const auto state=*r.world->physicsModels().getJoint("test",h.handle);const auto &e=state.state.energy;
            if(e.lossStatus!=JointLossStatus::contact)continue;
            found=true;
            if(external || movingWall) {
                check(e.contactStatus!=JointContactStatus::midpointEstimate,"unsupported_contact_partition_declined");
                near(e.contactKineticWork,0,0,"unsupported_contact_has_no_fake_work");break;
            }
            check(e.contactStatus==JointContactStatus::midpointEstimate,"axial_contact_partition_available");
            check(e.contactPartner==wall,"contact_partition_actual_partner");
            const auto after=actualKinetic(*r.world->physicsModels().body(b),r.backend.read(b));
            near(e.springKineticWork+e.contactKineticWork,after-before,2e-4,"midpoint_channels_match_measured_kinetic_delta");
            near(e.mechanicalLoss,before+e.potentialBefore-after-e.potentialAfter,2e-4,"contact_total_loss_matches_real_states");
            near(e.springChannelBalance-e.contactKineticWork+e.partitionResidual,e.mechanicalLoss,2e-7,"contact_partition_reconciles_measured_total_with_explicit_residual");
            near(std::abs(e.springImpulse),state.state.force*dt,2e-5,"spring_lambda_comes_from_real_constraint");
            near(e.numericalLoss,0,0,"contact_not_mislabelled_closed_solver_loss");
            bool ledgerFound=false;
            for(const auto &event:r.world->physicsModels().events("test",0))if(event.kind=="impact_energy") {
                const auto &v=event.values;ledgerFound=true;
                check(v.at("energy_complete")==0&&(unsigned(v.at("energy_limitations"))&32),"spring_contact_damage_gate_stays_closed");
                near(v.at("damage_allocation"),0,0,"midpoint_estimate_not_spendable_damage");
                near(v.at("joint_contact_midpoint_work"),e.contactKineticWork,2e-4,"contact_work_reaches_shared_ledger");
            }
            check(ledgerFound,"real_contact_energy_event");
            ClientBridge reader(*r.world);
            Script probe("local d=assert(nc.physics.inspect("+std::to_string(b)+"));local e=d.joints[1].energy;assert(e.contact_partition_available and e.contact_partition_estimated and not e.loss_breakdown_available and e.contact_partition_status=='midpoint_estimate' and e.solver_work_available and e.contact_remainder_available and e.solver_velocity_calls>0 and math.abs(e.partition_residual)<0.001);return {}");
            const auto error=reader.loadMod("reader",probe,"client/main.lua",{},{"physics_debug"});check(error.empty(),error.c_str());
            result.contactWork=e.contactKineticWork;result.totalLoss=e.mechanicalLoss;result.impulse=e.netContactImpulse;
            std::cout<<"[SPRING CONTACT] dt="<<dt<<" f="<<frequency<<" restitution="<<restitution<<" reversed="<<reverse<<" step="<<step
                     <<" Js="<<e.springImpulse<<" Jc="<<e.netContactImpulse<<" Ws="<<e.springKineticWork<<" Wc="<<e.contactKineticWork
                     <<" spring_channel="<<e.springChannelBalance<<" total_loss="<<e.mechanicalLoss<<" position_residual="<<e.contactPositionResidual<<"\n";
            break;
        }
        check(found,"spring_load_actually_hits_wall");return result;
    };
    for(double dt:{1./30,1./60,1./120})for(double frequency:{1.,2.}) {
        const auto inelastic=run(dt,frequency,0),elastic=run(dt,frequency,1);
        check(inelastic.contactWork<0,"inelastic_wall_removes_load_kinetic_energy");
        check(elastic.totalLoss<inelastic.totalLoss,"elastic_hit_retains_more_measured_mechanical_energy");
    }
    run(1./120,1,0,true);run(1./120,1,0,false,true);run(1./120,1,0,false,false,true);
    std::cout<<"[SPRING CONTACT] actual spring-wall impacts, midpoint partition and conservative damage gate PASS\n";
}

void springLosses() {
    struct Totals {double physical=0,numerical=0,error=0;};
    const double pi=3.14159265358979323846,omega=2*pi,initial=.5*2*omega*omega*.25*.25;
    auto run=[&](double dt,double damping,bool twoDynamic=false) {
        Rig r;r.prefab("test.anchor",twoDynamic?BodyMotion::dynamic:BodyMotion::staticBody,{.1,.1,.1},2);
        r.prefab("test.body",BodyMotion::dynamic,{.2,.2,.2},2);r.start();r.backend.setGravity({0,0,0});
        const auto a=r.spawn("test.anchor",{}),b=r.spawn("test.body",{2.25,0,0});r.zero(b);if(twoDynamic)r.zero(a);
        JointDesc d;d.kind="spring";d.a=a;d.b=b;d.minimum=d.maximum=2;d.frequency=1;d.damping=damping;
        const auto h=r.world->physicsModels().createJoint("test",d);check(bool(h),"loss_spring_created");
        Totals out;
        for(unsigned step=0;step<unsigned(std::round(.5/dt));++step) {
            double before=actualKinetic(*r.world->physicsModels().body(b),r.backend.read(b));
            if(twoDynamic)before+=actualKinetic(*r.world->physicsModels().body(a),r.backend.read(a));
            r.step(1,dt);
            const auto e=r.world->physicsModels().getJoint("test",h.handle)->state.energy;
            check(e.lossStatus==JointLossStatus::closedAxial,"closed_axial_split_available");
            double after=actualKinetic(*r.world->physicsModels().body(b),r.backend.read(b));
            if(twoDynamic)after+=actualKinetic(*r.world->physicsModels().body(a),r.backend.read(a));
            near(before+e.potentialBefore-after-e.potentialAfter,e.dampingLoss+e.numericalLoss,2e-5,"split_matches_measured_total_energy_loss");
            check(e.dampingLoss>=0 && e.numericalLoss>=0,"split_losses_nonnegative");
            out.physical+=e.dampingLoss;out.numerical+=e.numericalLoss;
        }
        if(damping==0)near(out.physical,0,0,"zero_damping_has_no_fabricated_physical_loss");
        else {
            const double wd=omega*std::sqrt(1-damping*damping), decay=std::exp(-damping*omega*.5);
            const double x=.25*decay*(std::cos(wd*.5)+damping*omega/wd*std::sin(wd*.5));
            const double v=-.25*decay*omega*omega/wd*std::sin(wd*.5);
            const double physicalExpected=initial-(v*v+omega*omega*x*x);
            out.error=std::abs(out.physical-physicalExpected);
        }
        check(out.numerical>0,"real_implicit_solver_loss_is_separate");
        std::cout<<"[SPRING LOSS] dt="<<dt<<" zeta="<<damping<<" physical="<<out.physical<<" numerical="<<out.numerical<<" analytic_physical_error="<<out.error<<"\n";
        return out;
    };
    for(double damping:{0.,.3}) {
        const auto a=run(1./30,damping),b=run(1./60,damping),c=run(1./120,damping);
        check(c.numerical<b.numerical && b.numerical<a.numerical,"numerical_damping_converges_down_with_smaller_step");
        if(damping>0)check(c.error<b.error && b.error<a.error,"physical_dissipation_converges_to_analytic_solution");
    }
    run(1./120,0,true);
    // Contact detection must work even when ordinary impact-event capture is off.
    {
        Rig r;r.prefab("test.anchor",BodyMotion::staticBody,{.1,.1,.1});r.prefab("test.wall",BodyMotion::staticBody,{.2,2,2});
        r.prefab("test.body",BodyMotion::dynamic,{.2,.2,.2},2);r.start();r.backend.setGravity({0,0,0});
        const auto a=r.spawn("test.anchor",{}),b=r.spawn("test.body",{2.4,0,0});r.zero(b);r.spawn("test.wall",{2.7,0,0});
        JointDesc d;d.kind="spring";d.a=a;d.b=b;d.minimum=d.maximum=3;d.frequency=1;d.damping=.2;
        const auto h=r.world->physicsModels().createJoint("test",d);check(bool(h),"loss_contact_spring");r.step(120,1./120);
        const auto e=r.world->physicsModels().getJoint("test",h.handle)->state.energy;
        check(e.lossStatus==JointLossStatus::contact,"persisted_contact_blocks_split_without_analysis_model");
        near(e.numericalLoss,0,0,"no_claimed_solver_loss_during_contact");
    }
    for(unsigned scenario=0;scenario<4;++scenario) {
        Rig r;r.prefab("test.anchor",BodyMotion::staticBody,{.1,.1,.1});r.prefab("test.body",BodyMotion::dynamic,{.2,.2,.2},2);
        r.start();r.backend.setGravity({0,0,0});const auto a=r.spawn("test.anchor",{}),b=r.spawn("test.body",{2.25,0,0});r.zero(b);
        JointDesc d;d.kind="spring";d.a=a;d.b=b;d.minimum=d.maximum=2;d.frequency=1;d.damping=.1;
        if(scenario==0){d.minimum=1;d.maximum=2;}
        if(scenario==1){d.automatic=false;d.anchorA={0,0,0};d.anchorB={2.25,.05,0};}
        const auto h=r.world->physicsModels().createJoint("test",d);check(bool(h),"loss_unsupported_fixture");
        if(scenario==2){Force force;force.value={1,0,0};r.world->physicsModels().apply("test",b,force);}
        if(scenario==3){JointDesc extra;extra.a=a;extra.b=b;check(bool(r.world->physicsModels().createJoint("test",extra)),"shared_body_second_joint");}
        r.step(1);
        const auto e=r.world->physicsModels().getJoint("test",h.handle)->state.energy;
        const auto expected=scenario==0?JointLossStatus::rangedLimit:scenario==1?JointLossStatus::offsetAnchor:
            scenario==2?JointLossStatus::externalInput:JointLossStatus::sharedConstraint;
        check(e.lossStatus==expected,"unsupported_split_has_specific_reason");
        near(e.numericalLoss,0,0,"unsupported_split_never_reports_certified_loss");
    }
    ImpactEnergyLedger ledger;ledger.kineticBefore=100;ledger.solverLoss=60;
    near(ledger.available(),40,0,"verified_solver_loss_not_available_to_damage");
    ledger.complete=false;ledger.limitations=32;near(ledger.allocate(100,1),0,0,"joint_gate_not_opened_by_loss_diagnostics");
    std::cout<<"[SPRING LOSS] physical and numerical split, convergence, rejection guards PASS\n";
}

void externalWork() {
    // Test actual per-step kinetic increments of a freely rotating isotropic body.
    // Unlike after-contact omega, force-stage omega cannot double-count a collision.
    for(double dt:{1./30,1./60,1./120}) {
        Rig r;r.prefab("test.rotor",BodyMotion::dynamic,{1,1,1},2);r.start();r.backend.setGravity({0,0,0});
        const auto id=r.spawn("test.rotor",{});r.zero(id);
        check(!r.world->physicsModels().body(id)->torqueWorkAvailable,"no_torque_work_before_first_step");
        double total=0;
        for(unsigned step=0;step<unsigned(std::round(.5/dt));++step) {
            const auto before=actualKinetic(*r.world->physicsModels().body(id),r.backend.read(id));
            Force torque;torque.torque=true;torque.value={1,2,.5};
            check(!r.world->physicsModels().apply("test",id,torque),"rotor_torque_apply");r.step(1,dt);
            const auto body=r.world->physicsModels().body(id);
            const auto after=actualKinetic(*body,r.backend.read(id));
            check(body->torqueWorkAvailable&&body->torqueWorkSupported,"isotropic_torque_account_supported");
            near(body->sampledTorqueWork,after-before,2e-5,"torque_input_matches_real_kinetic_increment");
            total+=body->sampledTorqueWork;
        }
        const auto &velocity=r.world->get(id)->angularVelocity;
        near(velocity.x,1.5,1e-4,"analytic_rotor_omega_x");near(velocity.y,3,1e-4,"analytic_rotor_omega_y");
        near(total,1.96875,1e-4,"rotor_integrated_work_independent_of_step");
        Force brake;brake.torque=true;brake.value={-1,-2,-.5};
        check(!r.world->physicsModels().apply("test",id,brake),"rotor_brake_apply");r.step(1,dt);
        check(r.world->physicsModels().body(id)->sampledTorqueWork<0,"rotor_braking_work_negative");
        r.step(1,dt);near(r.world->physicsModels().body(id)->sampledTorqueWork,0,0,"no_stale_torque_work");
        std::cout<<"[EXTERNAL WORK] rotor dt="<<dt<<" work="<<total<<" J PASS\n";
    }
    {
        Rig r;r.prefab("test.body",BodyMotion::dynamic,{1,2,3},2);r.start();r.backend.setGravity({0,0,0});
        const auto id=r.spawn("test.body",{});r.zero(id);Force torque;torque.torque=true;torque.value={0,0,2};
        r.world->physicsModels().apply("test",id,torque);r.step(1);
        check(r.world->physicsModels().body(id)->torqueWorkAvailable&&!r.world->physicsModels().body(id)->torqueWorkSupported,
              "anisotropic_torque_explicitly_uncertified");
    }
    // An elastic hit by a prescribed moving support supplies energy rather than
    // creating it. This API still labels contact work as an estimate (bit 2).
    for(bool reverse:{false,true}) {
        Rig r;r.prefab("test.support",BodyMotion::kinematic,{.4,2,2});
        r.prefab("test.body",BodyMotion::dynamic,{.4,.4,.4},2);r.start();r.backend.setGravity({0,0,0});
        const auto support=r.spawn("test.support",reverse?Position{1,0,0}:Position{-1,0,0});
        const auto id=r.spawn("test.body",{});r.zero(id);
        materials::Definition mat;mat.id="test:elastic";mat.physics.density=31.25;mat.physics.friction=0;mat.physics.restitution=1;
        check(!r.world->registerMaterial(mat,"test"),"support_collision_material");
        check(!r.world->setMaterial(id,{mat.id},"test"),"support_collision_material_assign");
        check(bool(r.world->physicsModels().addModel("test",id,"core:impact",{})),"support_impact_analysis");
        // Headless prefab support restitution is 0; set it through the existing properties interface.
        auto props=r.world->get(support)->physics;props.restitution=1;
        check(r.backend.setMaterialProperties(support,props),"elastic_support_properties");
        check(r.world->setVelocity(support,{reverse?-2.:2.,0,0},"test")==EntityError::none,"moving_support_launch");
        r.step(60,1./120);
        bool found=false;
        for(const auto &event:r.world->physicsModels().events("test",0))if(event.kind=="impact_energy" && event.values.at("contact_support_work")>1) {
            const auto &v=event.values;found=true;
            check(v.at("energy_complete")==0&&(unsigned(v.at("energy_limitations"))&2),"contact_work_stays_estimated");
            near(v.at("support_work"),v.at("contact_support_work"),1e-7,"contact_support_counted_once");
            near(v.at("external_work"),v.at("contact_support_work"),1e-7,"support_work_already_in_external_work");
            near(v.at("damage_allocation"),0,0,"estimated_support_cannot_fund_debris");
            near(v.at("contact_support_work"),16,.4,"moving_elastic_support_work");
        }
        check(found,"actual_kinematic_contact_energy_recorded");
        near(r.world->get(id)->velocity.x,reverse?-4.:4.,.1,"elastic_support_actual_velocity");
    }
    // Moving distance-spring anchor: real solver lambda, not the collision estimator.
    for(bool reverse:{false,true}) {
        Rig r;r.prefab("test.support",BodyMotion::kinematic,{.1,.1,.1});
        r.prefab("test.body",BodyMotion::dynamic,{.2,.2,.2},2);r.start();r.backend.setGravity({0,0,0});
        const auto support=r.spawn("test.support",{}),id=r.spawn("test.body",{2,0,0});r.zero(id);
        JointDesc d;d.kind="spring";d.a=reverse?id:support;d.b=reverse?support:id;d.minimum=d.maximum=2;d.frequency=2;d.damping=.1;
        const auto h=r.world->physicsModels().createJoint("test",d);check(bool(h),"moving_spring_anchor_joint");
        check(r.world->setVelocity(support,{-1,0,0},"test")==EntityError::none,"spring_anchor_velocity");
        double supportWork=0;
        for(unsigned step=0;step<30;++step) {
            r.step(1,1./120);
            const auto e=r.world->physicsModels().getJoint("test",h.handle)->state.energy;
            check(e.available&&e.supportWorkAvailable,"spring_support_sample_available");supportWork+=e.supportWork;
        }
        check(supportWork>0,"spring_real_reaction_support_work");
        check(r.world->get(id)->velocity.x<-.1,"moving_anchor_actually_pulls_body");
    }
    for(unsigned scenario=0;scenario<3;++scenario) {
        Rig r;r.prefab("test.body",BodyMotion::dynamic,scenario==1?Position{.6,.8,.6}:Position{.6,.6,.6},2);
        r.prefab("test.wall",BodyMotion::staticBody,{3,3,.2});r.start();r.backend.setGravity({0,0,0});
        const auto id=r.spawn("test.body",{0,0,.6});r.spawn("test.wall",{});r.zero(id);
        check(bool(r.world->physicsModels().addModel("test",id,"core:impact",{})),"driven_contact_impact");
        if(scenario==2) { BodyOptions options;options.gravity=0;options.linearDamping=options.angularDamping=0;options.maxAngularSpeed=.01;
            check(r.backend.models()->configure(id,options),"torque_contact_speed_limit"); }
        check(r.world->setVelocity(id,{0,0,-4},"test")==EntityError::none,"driven_contact_launch");
        for(unsigned step=0;step<12;++step) {Force torque;torque.torque=true;torque.value={0,0,.5};
            r.world->physicsModels().apply("test",id,torque);r.step(1,1./120);}
        bool found=false;
        for(const auto &event:r.world->physicsModels().events("test",0))if(event.kind=="impact_energy"&&event.values.at("torque_work")>0) {
            const auto &v=event.values;found=true;
            if(scenario==0)check(v.at("energy_complete")==1 && !(unsigned(v.at("energy_limitations"))&4),"supported_torque_contact_balance_enabled");
            if(scenario==1)check(v.at("energy_complete")==0 && (unsigned(v.at("energy_limitations"))&4),"anisotropic_contact_stays_closed");
            if(scenario==2)check(v.at("energy_complete")==0 && (unsigned(v.at("energy_limitations"))&16),"velocity_limit_reason_never_hidden");
            near(v.at("external_work"),v.at("torque_work"),1e-8,"torque_work_counted_once");
        }
        check(found,"actual_torque_contact_ledger");
    }
    ImpactEnergyLedger ledger;ledger.kineticBefore=1;ledger.kineticAfter=4;
    ledger.torqueWork=2;ledger.supportWork=3;ledger.externalWork=5;
    near(ledger.balance(),2,0,"external_work_breakdown_not_double_income");
    std::cout<<"[EXTERNAL WORK] torque, moving contact and spring support PASS\n";
}

void jointEnergy() {
    const double pi = 3.14159265358979323846, omega = 2*pi;
    auto oscillator = [&](double dt) {
        Rig r;
        r.prefab("test.anchor", BodyMotion::staticBody, {.1,.1,.1});
        r.prefab("test.body", BodyMotion::dynamic, {.2,.2,.2},2);
        r.start(); r.backend.setGravity({0,0,0});
        const auto a=r.spawn("test.anchor",{0,0,0}), b=r.spawn("test.body",{2.25,0,0});r.zero(b);
        JointDesc d; d.kind="spring";d.a=a;d.b=b;d.minimum=d.maximum=2;d.frequency=1;d.damping=0;
        const auto h=r.world->physicsModels().createJoint("test",d);check(bool(h),"energy_spring_create");
        check(!r.world->physicsModels().getJoint("test",h.handle)->state.energy.available,"no_fabricated_prestep_energy");
        r.step(1,dt);
        auto e=r.world->physicsModels().getJoint("test",h.handle)->state.energy;
        check(e.available,"spring_energy_sample_available");
        near(e.stiffness,2*omega*omega,1e-3,"spring_frequency_effective_mass_stiffness");
        near(e.potentialBefore,.5*2*omega*omega*.25*.25,1e-4,"spring_actual_initial_stored_energy");
        near(e.dampingLoss,0,1e-9,"zero_physical_damping_not_solver_loss");
        near(e.motorWork,0,1e-9,"passive_spring_has_no_motor_work");
        r.step(unsigned(std::round(.5/dt))-1,dt);
        e=r.world->physicsModels().getJoint("test",h.handle)->state.energy;
        const auto state=r.world->get(b);
        const double kinetic=.5*2*dot(state->velocity,state->velocity);
        const double error=std::abs(state->position.x-(2+.25*std::cos(omega*.5)))
            +std::abs(state->velocity.x-(-.25*omega*std::sin(omega*.5)))/omega;
        check(kinetic+e.potentialAfter<.5*2*omega*omega*.25*.25,"implicit_integrator_loss_not_fracture_energy");
        std::cout<<"[JOINT ENERGY] dt="<<dt<<" analytic_error="<<error<<" stored_plus_kinetic="<<kinetic+e.potentialAfter<<"\n";
        return error;
    };
    const auto coarse=oscillator(1./30), medium=oscillator(1./60),fine=oscillator(1./120);
    check(fine<medium && medium<coarse,"spring_analytic_solution_convergence_not_determinism");
    check(fine<.03,"spring_fine_step_accuracy");
    // Reduced mass changes with BOTH dynamic participants, not just the selected object.
    {
        Rig r;r.prefab("test.body",BodyMotion::dynamic,{.2,.2,.2},2);r.start();r.backend.setGravity({0,0,0});
        const auto a=r.spawn("test.body",{0,0,0}),b=r.spawn("test.body",{2.25,0,0});r.zero(a);r.zero(b);
        JointDesc d;d.kind="spring";d.a=a;d.b=b;d.minimum=d.maximum=2;d.frequency=1;d.damping=.3;
        const auto h=r.world->physicsModels().createJoint("test",d);check(bool(h),"reduced_mass_spring");r.step(2);
        const auto e=r.world->physicsModels().getJoint("test",h.handle)->state.energy;
        near(e.stiffness,omega*omega,1e-3,"spring_uses_reduced_mass");check(e.dampingLoss>0,"explicit_spring_damping_diagnostic");
    }
    for(const char* kind:{"slider","hinge"}) {
        Rig r;r.prefab("test.anchor",BodyMotion::staticBody,{.1,.1,.1});
        r.prefab("test.body",BodyMotion::dynamic,{.4,.4,.4},2);r.start();r.backend.setGravity({0,0,0});
        const auto a=r.spawn("test.anchor",{0,0,0}), b=r.spawn("test.body",{2,0,0});r.zero(b);
        JointDesc d;d.kind=kind;d.a=a;d.b=b;d.axis={1,0,0};
        d.minimum=d.kind=="hinge"?-pi:-100;d.maximum=d.kind=="hinge"?pi:100;
        const auto h=r.world->physicsModels().createJoint("test",d);check(bool(h),"energy_motor_joint");
        check(!r.world->physicsModels().motor("test",h.handle,1,1,true),"energy_motor_enable");
        auto saved=physicsSaveRead(physicsSaveJson(r.world->physicsModels().save()));
        check(saved.joints.size()==1&&saved.joints[0].description.motor,"motor_runtime_enable_saved");
        near(saved.joints[0].description.motorSpeed,1,0,"runtime_motor_speed_saved");
        near(saved.joints[0].description.motorForce,1,0,"runtime_motor_limit_saved");
        r.step(1,1./120);
        auto e=r.world->physicsModels().getJoint("test",h.handle)->state.energy;
        check(e.available&&e.motorWork>0,"motor_signed_positive_work");
        const auto initialEnergy=actualKinetic(*r.world->physicsModels().body(b),r.backend.read(b));
        near(e.motorWork,initialEnergy,std::max(1e-6,initialEnergy*.02),"motor_impulse_midpoint_work_matches_actual_energy");
        check(!r.world->physicsModels().motor("test",h.handle,-1,1,true),"energy_motor_reverse");r.step(1,1./120);
        e=r.world->physicsModels().getJoint("test",h.handle)->state.energy;
        check(e.motorWork<0,"braking_motor_absorbs_signed_energy");
        check(!r.world->physicsModels().motor("test",h.handle,0,1,false),"motor_disable");r.step(1);
        near(r.world->physicsModels().getJoint("test",h.handle)->state.energy.motorWork,0,1e-9,"disabled_motor_no_stale_work");
        check(!physicsSaveRead(physicsSaveJson(r.world->physicsModels().save())).joints[0].description.motor,"disabled_motor_saved");
        check(!r.world->physicsModels().removeJoint("test",h.handle),"remove_before_motor_restore");
        saved.models.clear(); // Existing bodies/models stay; restore the saved constraint only.
        r.world->physicsModels().restore(saved); r.step(1,1./120);
        const auto restored=r.world->physicsModels().joints("test");
        check(restored.size()==1 && restored[0].description.motor && restored[0].state.energy.available,
              "motor_actual_constraint_restored_with_energy_samples");
        check(restored[0].state.energy.motorWork>0,"restored_motor_actually_drives_body");
        std::cout<<"[JOINT ENERGY] "<<kind<<" motor drive/brake/save PASS\n";
    }
    // A real contact on a spring-connected island gets one extended ledger,
    // but integrator dissipation still cannot be spent as material damage.
    {
        Rig r;r.prefab("test.anchor",BodyMotion::staticBody,{.1,.1,.1});
        r.prefab("test.wall",BodyMotion::staticBody,{.2,2,2});
        r.prefab("test.body",BodyMotion::dynamic,{.2,.2,.2},2);r.start();r.backend.setGravity({0,0,0});
        const auto a=r.spawn("test.anchor",{0,0,0}),b=r.spawn("test.body",{2,0,0});
        r.spawn("test.wall",{3,0,0});r.zero(b);
        check(bool(r.world->physicsModels().addModel("test",b,"core:impact",{})),"spring_contact_analysis");
        JointDesc d;d.kind="spring";d.a=a;d.b=b;d.minimum=d.maximum=2;d.frequency=1;d.damping=.1;
        check(bool(r.world->physicsModels().createJoint("test",d)),"spring_contact_joint");
        check(r.world->setVelocity(b,{15,0,0},"test")==EntityError::none,"spring_contact_launch");r.step(30,1./120);
        bool found=false;
        for(const auto &event:r.world->physicsModels().events("test",0))if(event.kind=="impact_energy") {
            const auto &v=event.values;
            check(v.at("energy_complete")==0 && (unsigned(v.at("energy_limitations"))&32),"spring_contact_gate_remains_closed");
            near(v.at("damage_allocation"),0,0,"spring_solver_damping_not_allocated_to_damage");
            near(v.at("kinetic_before")+v.at("potential_before")+v.at("external_work")+v.at("numerical_gain"),
                 v.at("kinetic_after")+v.at("potential_after")+v.at("damping_loss")+v.at("joint_damping_loss")+
                 v.at("other_loss")+v.at("unresolved_loss")+v.at("fracture_work")+v.at("fragment_motion"),
                 1e-6,"extended_native_island_ledger_reconciles");
            found|=v.at("potential_before")>0;
        }
        check(found,"actual_contact_ledger_includes_stored_spring_energy");
    }
    ImpactEnergyLedger ledger;ledger.kineticBefore=10;ledger.kineticAfter=8;
    ledger.potentialBefore=5;ledger.potentialAfter=3;ledger.motorWork=2;ledger.externalWork=2;ledger.jointDampingLoss=1;
    near(ledger.balance(),5,1e-9,"spring_motor_ledger_no_double_spend");
    ledger.complete=false;ledger.limitations=32;
    near(ledger.allocate(100,1),0,0,"diagnostic_spring_loss_cannot_fund_debris");
    std::cout<<"[JOINT ENERGY] actual Jolt springs, motor work and conservative damage gate PASS\n";
}

void joints() {
    for (const char *kind : {"fixed", "point", "distance", "spring", "hinge", "slider"}) {
        Rig r;
        r.prefab("test.anchor", BodyMotion::staticBody, {.2, .2, .2}, 1);
        r.prefab("test.body", BodyMotion::dynamic, {.3, .3, .3});
        r.start();
        r.backend.setGravity({0, 0, 0});
        auto a = r.spawn("test.anchor", {0, 4, 0}), b = r.spawn("test.body", {2, 4, 0});
        r.zero(b);
        JointDesc d;
        d.a = a;
        d.b = b;
        d.kind = kind;
        d.axis = {1, 0, 0};
        if (d.kind == "hinge") {
            d.minimum = -3.14159265;
            d.maximum = 3.14159265;
        }
        if (d.kind == "slider") {
            d.minimum = -1;
            d.maximum = 1;
        }
        if (d.kind == "spring") {
            d.minimum = d.maximum = 1;
            d.frequency = 2;
            d.damping = .7;
        }
        auto h = r.world->physicsModels().createJoint("test", d);
        check(bool(h), h.error ? h.error : "joint_create");
        r.world->applyImpulse(b, d.kind == "spring" ? Position{5, 0, 0} : Position{5, 8, 4}, "test");
        r.step(180);
        auto state = r.world->physicsModels().getJoint("test", h.handle);
        check(state && state->state.exists && !state->state.broken, "joint_alive");
        const auto p = r.world->get(b)->position;
        check(std::isfinite(p.x) && std::isfinite(p.y), "joint_stable");
        if (d.kind == "fixed" || d.kind == "distance")
            near(length(sub(p, r.world->get(a)->position)), 2, .05, "fixed_distance_constraint");
        if (d.kind == "spring")
            near(length(sub(p, r.world->get(a)->position)), 1, .1, "spring_equilibrium");
        if (d.kind == "hinge" || d.kind == "slider")
            check(!r.world->physicsModels().motor("test", h.handle, 1, 100, true), "joint_motor");
        r.step(30);
        check(!r.world->physicsModels().removeJoint("test", h.handle), "remove_joint");
        std::cout << "[PHYSICS] joint " << kind << " force=" << state->state.force << " PASS\n";
    }
    Rig r;
    r.prefab("test.anchor", BodyMotion::staticBody, {.2, .2, .2}, 1);
    r.prefab("test.body", BodyMotion::dynamic, {.3, .3, .3});
    r.start();
    r.backend.setGravity({0, 0, 0});
    auto a = r.spawn("test.anchor", {0, 0, 0}), b = r.spawn("test.body", {2, 0, 0});
    r.zero(b);
    JointDesc d;
    d.a = a;
    d.b = b;
    d.breakForce = 1;
    auto h = r.world->physicsModels().createJoint("test", d);
    check(bool(h), "breakable_joint");
    r.world->applyImpulse(b, {0, 100, 0}, "test");
    r.step(2);
    check(r.world->physicsModels().getJoint("test", h.handle)->state.broken, "load_breaks_joint");
}
void queries() {
    Rig r;
    r.prefab("test.box", BodyMotion::staticBody, {2, 2, 2}, 1);
    r.start();
    auto box = r.spawn("test.box", {});
    Query q;
    q.origin = {0, 0, 5};
    q.direction = {0, 0, -1};
    auto hits = r.world->physicsModels().query(q);
    check(hits.size() == 1 && hits[0].entity == box, "raycast");
    near(hits[0].distance, 4, .02, "ray_distance");
    q.kind = "cast";
    q.shape.shape = ColliderShape::sphere;
    q.shape.size = {.5, .5, .5};
    hits = r.world->physicsModels().query(q);
    check(!hits.empty(), "sphere_cast");
    near(hits[0].distance, 3.75, .03, "shape_cast_distance");
    q.kind = "overlap";
    q.origin = {0, 0, 0};
    check(!r.world->physicsModels().query(q).empty(), "overlap");
    q.ignore = box;
    check(r.world->physicsModels().query(q).empty(), "query_ignore");
}
double drag(unsigned n, double dt) {
    Rig r;
    r.prefab("test.body", BodyMotion::dynamic, {1, 1, 1});
    r.start();
    r.backend.setGravity({0, 0, 0});
    auto b = r.spawn("test.body", {});
    r.zero(b);
    r.world->setVelocity(b, {10, 0, 0}, "test");
    check(bool(r.world->physicsModels().addModel("test", b, "core:aerodynamic_drag",
                                                 {{"linear_drag", 2.}, {"drag_coefficient", 0.}})),
          "drag_bind");
    r.step(n, dt);
    return r.world->get(b)->velocity.x;
}
void fluid() {
    Rig r;
    r.prefab("test.float", BodyMotion::dynamic, {1, 1, 1}, 500);
    r.start();
    auto b = r.spawn("test.float", {});
    check(bool(r.world->physicsModels().addModel(
              "test", b, "core:rigid_body",
              {{"gravity_factor", 1.}, {"linear_damping", 0.}, {"angular_damping", 0.}})),
          "float_rigid");
    check(bool(r.world->physicsModels().addModel("test", b, "core:buoyancy", {})), "buoyancy_bind");
    auto wet = r.backend.models()->info(b, 0.);
    std::cout << "SUBMERGED volume=" << wet.submergedVolume << " center=" << wet.buoyancyCenter.x << ","
              << wet.buoyancyCenter.y << "," << wet.buoyancyCenter.z << std::endl;
    r.step(120);
    near(r.world->get(b)->position.y, 0, .025, "half_submerged_equilibrium");
    auto state = r.world->physicsModels().models("test");
    auto buoy =
        std::find_if(state.begin(), state.end(), [](const auto &m) { return m.model == "core:buoyancy"; });
    near(buoy->state.values.at("submerged_volume"), .5, .02, "submerged_volume");
    const auto a = drag(60, 1. / 60), b120 = drag(120, 1. / 120), expected = 10 / std::exp(1.);
    check(std::abs(b120 - expected) < std::abs(a - expected), "drag_convergence");
    near(b120, expected, .04, "drag_analytical");
    std::cout << "[PHYSICS] buoyancy and drag v60=" << a << " v120=" << b120 << " analytical=" << expected
              << " PASS\n";
}
struct ImpactSummary {
    double damage = 0, speed = 0, impulse = 0, stress = 0, mass = 0;
    bool contact = false, fracture = false, spall = false, cracked = false;
};
ImpactSummary wall(double speed, double thickness, const std::string &supports = "clamped",
                   double strength = 1, bool chipped = false, bool surface = false, bool replicate = false) {
    Rig r;
    const double side = std::sqrt(.5);
    r.prefab("test.cube", BodyMotion::dynamic, {side, side, side}, 1);
    r.prefab("test.wall", BodyMotion::staticBody, {4, 3, thickness}, 1);
    r.prefab("test.static_cell", BodyMotion::staticBody, {2, 1.5, thickness}, 1);
    r.prefab("test.dynamic_cell", BodyMotion::dynamic, {chipped ? 1.4 : 2., chipped ? 1.05 : 1.5, thickness},
             1);
    if (chipped) {
        r.prefab("test.corner", BodyMotion::dynamic, {.3, .225, thickness});
        r.prefab("test.edge_x", BodyMotion::dynamic, {1.4, .225, thickness});
        r.prefab("test.edge_y", BodyMotion::dynamic, {.3, 1.05, thickness});
    }
    if (surface) {
        r.prefab("test.backing", BodyMotion::staticBody, {2, 1.5, thickness * .6});
        r.prefab("test.surface_center", BodyMotion::staticBody, {1.4, 1.05, thickness * .4});
        r.prefab("test.surface_corner", BodyMotion::dynamic, {.3, .225, thickness * .4});
        r.prefab("test.surface_x", BodyMotion::dynamic, {1.4, .225, thickness * .4});
        r.prefab("test.surface_y", BodyMotion::dynamic, {.3, 1.05, thickness * .4});
    }
    r.start();
    r.backend.setGravity({0, 0, 0});
    auto cube = r.spawn("test.cube", {surface ? .5 : 0, surface ? 0 : .3, 2}),
         panel = r.spawn("test.wall", {});
    r.zero(cube);
    r.world->setMaterial(cube, {"core:steel"}, "test");
    materials::Definition concrete;
    concrete.id = "test:concrete";
    concrete.physics.density = 2400;
    concrete.physics.friction = .65;
    concrete.physics.restitution = .05;
    concrete.physics.breakable = true;
    concrete.physics.mechanics = {{"young_modulus", 30e9},
                                  {"tensile_strength", 3e6 * strength},
                                  {"compressive_strength", 30e6 * strength},
                                  {"fracture_energy", 100}};
    check(!r.world->registerMaterial(concrete, "test"), "mechanical_material");
    r.world->setMaterial(panel, {concrete.id}, "test");
    PhysicsModelParameters parameters = {{"static_fragment", std::string("test.static_cell")},
                                         {"dynamic_fragment", std::string("test.dynamic_cell")},
                                         {"supports", supports}};
    if (chipped) {
        parameters["fragment_pattern"] = std::string("edge_chips");
        parameters["chip_corner_fragment"] = std::string("test.corner");
        parameters["chip_edge_x_fragment"] = std::string("test.edge_x");
        parameters["chip_edge_y_fragment"] = std::string("test.edge_y");
    }
    if (surface) {
        parameters["spall_threshold"] = .6;
        parameters["spall_backing_fragment"] = std::string("test.backing");
        parameters["spall_center_fragment"] = std::string("test.surface_center");
        parameters["spall_corner_fragment"] = std::string("test.surface_corner");
        parameters["spall_edge_x_fragment"] = std::string("test.surface_x");
        parameters["spall_edge_y_fragment"] = std::string("test.surface_y");
    }
    auto m = r.world->physicsModels().addModel("test", panel, "core:brittle_fracture", parameters);
    check(bool(m), m.error ? m.error : "fracture_model");
    r.world->setVelocity(cube, {0, 0, -speed}, "test");
    ImpactSummary result;
    result.mass = r.world->get(cube)->physics.mass;
    std::optional<replication::Snapshot> initial;
    replication::Replica receiver;
    if(replicate){
        initial=r.world->captureReplication();
        check(receiver.apply({*initial,replication::Scope::full,0,{}})==replication::ApplyResult::applied,
              "wall replica joins before impact");
    }
    r.step(180);
    for (const auto &e : r.world->physicsModels().events("test", 0)) {
        if (e.kind == "damage") {
            result.contact = true;
            result.damage = std::max(result.damage, e.values.at("max_damage"));
            result.speed = std::max(result.speed, e.values.at("normal_speed"));
            result.impulse = std::max(result.impulse, e.values.at("normal_impulse"));
            result.stress = std::max(result.stress, e.values.at("tensile_stress"));
            result.cracked |= e.values.at("cracked") == 1;
        }
        if (e.kind == "fracture")
            result.fracture = true;
        if (e.kind == "spall")
            result.spall = true;
    }
    if(replicate){
        const auto final=r.world->captureReplication();
        check(receiver.apply(replication::delta(*initial,final))==replication::ApplyResult::applied &&
              receiver.latest().entities.size()==final.entities.size() && !receiver.sample(panel,final.timestampUs),
              "wall replica removes panel and receives host fragments");
        const auto physics=replication::capturePhysics(r.world->physicsModels(),0,false);
        const auto event=std::find_if(physics.frame.events.begin(),physics.frame.events.end(),
            [](const auto& e){return e.kind=="fracture";});
        check(event!=physics.frame.events.end(),"wall fracture has a replicated consequence");
        replication::PhysicsEventCursor cursor;
        check(cursor.accept(*event) && !cursor.accept(*event),"fracture effect can be admitted only once");
        const auto join=replication::capturePhysics(r.world->physicsModels(),0,true);
        cursor.advanceTo(join.eventHead);
        check(join.frame.events.empty() && !cursor.accept(*event),"joining does not replay fracture effect");
        std::cout<<"Replication wall fixture PASS\n";
    }
    if (result.fracture || result.spall) {
        check(!r.world->get(panel), "whole_panel_collider_removed");
        unsigned staticPieces = 0, dynamicPieces = 0;
        double fragmentMass = 0, detachedMass = 0;
        Position hole;
        for (const auto &entry : r.world->entities()) {
            if (entry.first == cube)
                continue;
            fragmentMass += entry.second.physics.mass;
            if (entry.second.physics.motion == BodyMotion::staticBody)
                ++staticPieces;
            else {
                ++dynamicPieces;
                detachedMass += entry.second.physics.mass;
            }
        }
        near(fragmentMass, 4 * 3 * thickness * 2400, .01, "fracture_mass_conservation");
        near(detachedMass, 2 * 1.5 * thickness * 2400 * (result.spall ? .4 * .51 : 1), .01,
             "detached_mass_conservation");
        for (const auto &e : r.world->physicsModels().events("test", 0))
            if (e.kind == "fracture" || e.kind == "spall") {
                int zone = int(e.values.at("zone"));
                hole = {-1. + 2 * (zone % 2), -.75 + 1.5 * (zone / 2), 0};
                check(e.values.at("detached_fragments") == (result.spall ? 8
                                                            : chipped    ? 9
                                                                         : 1),
                      "detached_fragment_event");
                check(e.values.at("release_energy") >= 0 && std::isfinite(e.values.at("release_energy")),
                      "finite_release_energy");
            }
        check(staticPieces == (result.spall ? 5 : 3) && dynamicPieces == (result.spall ? 8
                                                                          : chipped    ? 9
                                                                                       : 1),
              "server_fragment_geometry");
        Query q;
        q.origin = add(hole, {0, 0, .5});
        q.direction = {0, 0, -1};
        q.distance = 1;
        q.ignore = cube;
        check(r.world->physicsModels().query(q).empty() == !result.spall,
              "actual_collider_opening_or_backing");
    }
    std::cout << "[WALL] v=" << speed << " t=" << thickness << " supports=" << supports
              << " strength=" << strength << " mass=" << result.mass << " contact=" << result.contact
              << " closing=" << result.speed << " J_est=" << result.impulse << " tensile_Pa=" << result.stress
              << " damage=" << result.damage << " breach=" << result.fracture << " spall=" << result.spall
              << '\n';
    return result;
}
void wallCases() {
    auto base = wall(23, .3), slow = wall(2, .3), thick = wall(23, .6),
         support = wall(23, .3, "simply_supported"), tough = wall(23, .3, "clamped", 4);
    near(base.mass, 7800 * std::pow(std::sqrt(.5), 3), .01, "steel_mass_from_geometry");
    check(base.contact && slow.contact && thick.contact, "wall_contact_cases");
    near(base.speed, 23, .3, "cube_closing_speed");
    check(base.impulse > base.mass * 20 && base.impulse < base.mass * 28, "wall_impulse_bound");
    check(slow.damage <= base.damage && thick.damage <= base.damage && tough.damage <= base.damage,
          "damage_controls_monotonic");
    check(support.stress > base.stress, "support_changes_stress_model");
    check(wall(23, .3, "clamped", 1, true).fracture, "large_fragment_and_eight_chips");
    auto mid = wall(12, .3, "clamped", 1, true, true);
    check(mid.spall && mid.cracked && !mid.fracture && mid.damage < 1, "mid_speed_cracks_and_surface_chips");
    auto weak = wall(2, .3, "clamped", 1, true, true);
    check(!weak.spall && !weak.fracture && !weak.cracked, "weak_impact_not_forced_to_spall");
    check(wall(23, .3, "clamped", 1, true, true).fracture, "high_impact_still_breaches");
}
void delayedRelease() {
    Rig r;
    r.prefab("test.wood", BodyMotion::dynamic, {1.2, 1.2, 1.2});
    r.start();
    r.backend.setGravity({0, -9.81, 0});
    auto id = r.spawn("test.wood", {0, 3.6, 0});
    auto h = r.world->physicsModels().addModel("test", id, "core:rigid_body", {{"gravity_factor", 0.}});
    check(bool(h), "waiting_wood_model");
    r.step(240);
    near(r.world->get(id)->position.y, 3.6, .001, "wood_waits_before_N");
    check(r.world->get(id)->sleeping, "waiting_wood_has_slept");
    check(!r.world->physicsModels().updateModel("test", h.handle, {{"gravity_factor", 1.}}),
          "enable_wood_gravity");
    check(r.world->wake(id, "test") == EntityError::none, "wake_released_wood");
    r.step(30);
    check(r.world->get(id)->position.y < 2.7, "released_wood_really_falls");
    std::cout << "[PHYSICS] delayed sleeping wood release PASS\n";
}
struct PreparedSummary {
    double damage = 0, stress = 0, energy = 0, spin = 0, detached = 0;
    double before = 0, after = 0, allocation = 0, surfaceWork = 0, influence = 0, available = 0;
    double pieces = 0, groups = 0;
    bool fracture = false, spall = false, refused = false;
};
PreparedSummary preparedWall(const PrefabRegistry &catalog, double speed, double thickness = 0.3,
                             double massScale = 1, double strength = 1, double x = .5, double y = 1.5,
                             const std::string &support = "clamped", unsigned debrisBudget = 40,
                             unsigned occupied = 0) {
    Rig r;
    r.prefabs = catalog;
    r.prefab("physics_exam.qa_floor", BodyMotion::staticBody, {20, .3, 20}, 1000);
    r.start();
    r.backend.setGravity({0, -9.81, 0});
    auto spawn = [&](const char *name, Position p) {
        auto v = r.world->spawn({name, p, "physics_exam"});
        check(bool(v), "prepared_spawn");
        return v.id;
    };
    const auto floor = spawn("physics_exam.qa_floor", {0, -.15, 0});
    const auto panel =
        spawn(thickness > .3 ? "physics_exam.wall_thick" : "physics_exam.wall_thin", {0, 1.5, -4});
    const auto cube = spawn("physics_exam.steel_cube", {x, y, 2});
    check(!r.world->setMaterial(cube, {"core:steel"}, "physics_exam"), "prepared_steel");
    if (massScale != 1) {
        materials::Instance m{"core:steel"};
        m.overrides.mass = r.world->get(cube)->physics.mass * massScale;
        check(!r.world->setMaterial(cube, m, "physics_exam"), "prepared_mass_override");
    }
    materials::Definition concrete;
    concrete.id = "physics_exam:test_concrete";
    concrete.physics.density = 2400;
    concrete.physics.breakable = true;
    concrete.physics.mechanics = {{"young_modulus", 30e9},
                                  {"tensile_strength", 3e6 * strength},
                                  {"compressive_strength", 30e6 * strength},
                                  {"fracture_energy", 100}};
    check(!r.world->registerMaterial(concrete, "physics_exam"), "prepared_concrete");
    check(!r.world->setMaterial(panel, {concrete.id}, "physics_exam"), "prepared_assign");
    auto &server = r.world->physicsModels();
    check(bool(server.addModel("physics_exam", cube, "core:rigid_body",
                               {{"gravity_factor", 0.}, {"linear_damping", 0.}, {"angular_damping", 0.}})),
          "prepared_rigid");
    auto bound = server.addModel(
        "physics_exam", panel, "core:brittle_fracture",
        {{"fragment_pattern", std::string("prepared")}, {"spall_threshold", .6}, {"supports", support},
         {"debris_budget", double(debrisBudget)}});
    if (occupied) {
        Save existing;
        for (unsigned i = 0; i < occupied; ++i)
            existing.debris.emplace(spawn("physics_exam.fr_thin_00_d", {-7, 5 + double(i), 7}), 20.);
        server.restore(existing);
    }
    check(bool(bound), bound.error ? bound.error : "prepared_binding");
    check(bool(server.addModel("physics_exam", cube, "core:impact", {})), "impact_capture");
    r.world->setVelocity(cube, {0, 0, -speed}, "physics_exam");
    PreparedSummary summary;
    std::vector<double> elapsed;
    bool releaseSaved = false;
    for (unsigned i = 0; i < 100; ++i) {
        auto begin = std::chrono::steady_clock::now();
        r.step(1);
        elapsed.push_back(
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count());
        auto state = server.save();
        if (!releaseSaved && !state.contactReleases.empty()) {
            double actualDebrisEnergy = 0, totalKinetic = 0;
            Position netDebrisMomentum;
            for (const auto &entity : r.world->entities()) if(entity.second.physics.isDynamic()) {
                const auto native = r.backend.read(entity.first);
                const auto energy = actualKinetic(*server.body(entity.first), native);
                totalKinetic += energy;
                if (entity.first != cube) {
                    actualDebrisEnergy += energy;
                    netDebrisMomentum = add(netDebrisMomentum, mul(native.velocity, entity.second.physics.mass));
                }
            }
            bool audited = false;
            for(const auto &event : server.events("physics_exam",0))
                if(event.kind=="impact_energy" && event.values.at("fragment_motion")>0) {
                    const auto &v=event.values;
                    near(actualDebrisEnergy,v.at("fragment_motion"),std::max(.05,actualDebrisEnergy*1e-5),
                         "ledger_matches_actual_native_fragment_velocities_and_inertia");
                    check(totalKinetic<=v.at("kinetic_before")+v.at("external_work")+v.at("numerical_gain")+.1,
                          "real_cube_plus_real_fragments_do_not_gain_energy");
                    audited=true;
                }
            check(audited,"physical_release_has_energy_audit");
            for (const auto &event : server.events("physics_exam", 0))
                if (event.kind == "fracture" || event.kind == "spall")
                    check(length(netDebrisMomentum) <= event.values.at("release_impulse_limit") + .1,
                          "measured_debris_momentum_under_impact_limit");
            auto encoded = physicsSaveJson(state);
            auto restored = physicsSaveRead(encoded);
            check(restored.contactReleases[0].members == state.contactReleases[0].members,
                  "inflight_contact_filter_codec");
            auto reset=state;for(auto& release:reset.contactReleases)release.pending.clear();
            check(physicsSaveRead(physicsSaveJson(reset)).contactReleases.empty(),"reset_drops_empty_contact_groups");
            encoded["contact_releases"][0]["pending"] = nlohmann::json::array({0});
            bool rejected = false;
            try {
                physicsSaveRead(encoded);
            } catch (...) {
                rejected = true;
            }
            check(rejected, "invalid_release_members_rejected");
            releaseSaved = true;
        }
    }
    double budget = 0;
    for (const auto &e : server.events("physics_exam", 0)) {
        if (e.kind == "damage") {
            summary.damage = std::max(summary.damage, e.values.at("max_damage"));
            summary.stress = e.values.at("tensile_stress");
            budget = e.values.at("release_energy");
            summary.influence = e.values.at("support_influence");
            summary.before = e.values.at("kinetic_before"); summary.after = e.values.at("kinetic_after");
            summary.available = e.values.at("damage_energy_available");
        }
        if (e.kind == "fracture" || e.kind == "spall") {
            summary.fracture = e.kind == "fracture";
            summary.spall = e.kind == "spall";
            summary.energy = e.values.at("release_energy");
            summary.spin = e.values.at("angular_energy");
            summary.detached = e.values.at("detached_fragments");
            summary.pieces = e.values.at("detached_pieces");
            summary.groups = e.values.at("grouped_debris");
            check(e.values.at("retained_debris") <= debrisBudget, "retained_debris_world_budget");
            check(e.values.at("release_impulse_sum") <= e.values.at("release_impulse_limit") + 1e-7,
                  "scalar_release_impulse_under_limit");
            check(e.values.at("irregular") == 1, "real_prepared_partition");
        }
        if (e.kind == "fracture_budget_exceeded") {
            summary.refused = true;
            check(e.values.at("existing_debris") == occupied && e.values.at("requested_debris") > 0,
                  "budget_rejection_reports_pressure");
        }
        if (e.kind == "impact_energy" && e.values.at("damage_allocation") > 0) {
            const auto &v = e.values;
            summary.allocation += v.at("damage_allocation"); summary.surfaceWork += v.at("fracture_work");
            check(v.at("fracture_work") + v.at("fragment_motion") <= v.at("damage_allocation") + .01,
                  "surface_and_debris_share_allocation");
            near(v.at("kinetic_before") + v.at("external_work") + v.at("numerical_gain"),
                 v.at("kinetic_after") + v.at("damping_loss") + v.at("fracture_work") +
                 v.at("fragment_motion") + v.at("other_loss") + v.at("unresolved_loss"), .02, "prepared_scene_energy_balance");
        }
    }
    if (summary.fracture || summary.spall) {
        check(!r.world->get(panel), "prepared_original_removed");
        double mass = 0, small = 1e9, big = 0;
        unsigned fixed = 0, moving = 0;
        for (const auto &entry : r.world->entities())
            if (entry.first != cube && entry.first != floor) {
                const auto &body = entry.second;
                mass += body.physics.mass;
                small = std::min(small, body.physics.volume);
                big = std::max(big, body.physics.volume);
                fixed += body.physics.motion == BodyMotion::staticBody;
                moving += body.physics.motion == BodyMotion::dynamic;
                check(body.physics.colliders.front().shape == ColliderShape::convexPrism,
                      "actual_solid_polygon_colliders");
                auto actual = server.body(body.id);
                check(actual && actual->inverseInertia[0] >= 0, "fragment_inertia");
            }
        near(mass, 12 * thickness * 2400, .01, "prepared_mass_conserved");
        check(fixed > 0 && moving > 1 && big > small * 2, "local_nonuniform_fragments");
        unsigned moved = 0;
        for (const auto &entry : r.world->entities())
            if (entry.first != cube && entry.first != floor && entry.second.physics.isDynamic()) {
                const auto &b = entry.second;
                if (std::abs(b.position.z + 4) > .3)
                    ++moved;
            }
        check(moved >= 3, "prepared_debris_actually_leaves_wall");
        check(releaseSaved && server.save().contactReleases.empty(),
              "fracture_contacts_return_after_clearance");
        check(summary.energy <= budget + 1e-5 && summary.spin >= 0 && summary.spin <= summary.energy,
              "fragment_translation_plus_spin_energy_bounded");
        auto save = physicsSaveRead(physicsSaveJson(server.save()));
        check(save.debris.size() == moving, "fragment_lifetimes_persisted");
        const auto snapshot = physicsFrameRead(physicsFrameJson(server.snapshot("physics_exam")));
        if (summary.groups > 0)
            check(std::count_if(snapshot.bodies.begin(), snapshot.bodies.end(), [](const auto &body) {
                return body.prefab.find("_group_") != std::string::npos;
            }) == summary.groups, "compound_prefab_identity_roundtrip");
        // query(ray) intentionally returns the closest body, so remove detached
        // debris after recording its mass/energy. Test the retained wall alone.
        std::vector<EntityId> debris;
        for (const auto &entry : r.world->entities())
            if (entry.first != cube && entry.first != floor && entry.second.physics.isDynamic())
                debris.push_back(entry.first);
        for (auto id : debris)
            r.world->remove(id, "physics_exam");
        Query q;
        q.origin = {x, y, -3};
        q.direction = {0, 0, -1};
        q.distance = 2;
        q.ignore = cube;
        const bool blocked = !server.query(q).empty();
        check(summary.spall ? blocked : !blocked, "hole_only_after_full_breach");
    } else
        check(bool(r.world->get(panel)), "intact_wall_retained");
    std::sort(elapsed.begin(), elapsed.end());
    std::cout << "[SHOWCASE] speed=" << speed << " t=" << thickness << " mass_scale=" << massScale
              << " strength=" << strength << " impact=" << x << ',' << y << " supports=" << support
              << " damage=" << summary.damage << " breach=" << summary.fracture << " spall=" << summary.spall
              << " detached=" << summary.detached << " release_J=" << summary.energy
              << " spin_J=" << summary.spin << " step_p95_ms=" << elapsed[95] << " max_ms=" << elapsed.back()
              << " kinetic_before=" << summary.before << " kinetic_after=" << summary.after
              << " allocated=" << summary.allocation << " surface_work=" << summary.surfaceWork
              << " support_influence=" << summary.influence
              << '\n';
    return summary;
}
void preparedBudget(const PrefabRegistry &prefabs) {
    const auto standard = preparedWall(prefabs, 23);
    const auto capped = preparedWall(prefabs, 23, .3, 1, 1, .5, 1.5, "clamped", 6);
    const auto occupied = preparedWall(prefabs, 23, .3, 1, 1, .5, 1.5, "clamped", 6, 6);
    check(standard.fracture && standard.groups == 0 && standard.detached > 6, "standard_partition_keeps_detail");
    check(capped.fracture && capped.detached <= 6 && capped.pieces == standard.pieces && capped.groups > 0,
          "compound_fragments_fit_budget_without_erasing_material");
    check(occupied.refused && !occupied.fracture && !occupied.spall, "existing_debris_reserves_budget");
    std::cout << "Prepared partition: " << standard.detached << " loose bodies -> " << capped.detached
              << " bodies, groups=" << capped.groups << ", occupied budget retains wall PASS\n";
}
void preparedShowcase(const PrefabRegistry &prefabs) {
    preparedBudget(prefabs);
    const auto base = preparedWall(prefabs, 23), mid = preparedWall(prefabs, 12),
               slow = preparedWall(prefabs, 2), light = preparedWall(prefabs, 23, .3, .25),
               thick = preparedWall(prefabs, 23, .6), strong = preparedWall(prefabs, 23, .3, 1, 4),
               offset = preparedWall(prefabs, 23, .3, 1, 1, -1.1, 1.9),
               support = preparedWall(prefabs, 16, .3, 1, 1, .5, 1.5, "simply_supported");
    check(base.fracture && offset.fracture, "baseline_and_offset_breach");
    check(mid.spall && !mid.fracture && mid.damage < 1, "prepared_mid_spall");
    check(!slow.fracture && !slow.spall, "prepared_insufficient_load");
    check(light.damage <= base.damage && thick.damage <= base.damage && strong.damage <= base.damage,
          "prepared_controls_change_damage");
    check(support.stress > 0, "prepared_alternate_support");
    std::cout << "Showcase numerical checks=" << checks << " PASS\n";
}
void supportComparison(const PrefabRegistry &prefabs) {
    // Identical cube, material, thickness, speed, height and actual support law.
    // Only x changes: wall centre vs .5 m from its right support.
    const auto centre = preparedWall(prefabs, 16, .3, 1, 1, 0, 1.5);
    const auto support = preparedWall(prefabs, 16, .3, 1, 1, 1.5, 1.5);
    near(centre.before, support.before, centre.before * .01, "comparison_same_incident_energy");
    near(centre.available, support.available, centre.available * .02,
         "support_does_not_fabricate_energy");
    check(support.allocation <= centre.allocation, "load_distribution_controls_damage_allocation");
    check(centre.influence > support.influence && centre.stress > support.stress,
          "support_distance_changes_bending_load_path");
    check(centre.damage > support.damage, "centre_more_bending_damage_than_near_support");
    check(centre.fracture != support.fracture || centre.spall != support.spall ||
          centre.detached != support.detached, "support_comparison_changes_actual_fracture_geometry");
    std::cout << "[SUPPORT COMPARISON] same energy, distinct support-dependent fracture PASS\n";
}
class ServerForce final : public IPhysicsModel {
    PhysicsModelDefinition d;

  public:
    ServerForce() {
        d.id = "provider:force";
        d.owner = "provider";
        d.domain = "force";
        d.order = 2;
    }
    const PhysicsModelDefinition &definition() const override { return d; }
    PhysicsInteractionResult evaluate(const PhysicsInteractionContext &, const PhysicsModelParameters &,
                                      ModelState &s) const override {
        s.values["evaluations"] += 1;
        PhysicsInteractionResult result;
        result.forces.push_back({{2, 0, 0}});
        return result;
    }
};
void contracts() {
    Rig r;
    r.prefab("test.box", BodyMotion::dynamic, {1, 1, 1});
    r.prefab("test.anchor", BodyMotion::staticBody, {.2, .2, .2}, 1);
    r.start();
    r.backend.setGravity({0, 0, 0});
    auto a = r.spawn("test.box", {}), anchor = r.spawn("test.anchor", {0, 3, 0});
    r.zero(a);
    check(!r.world->physicsModels().registry().registerModel(std::make_shared<ServerForce>(), "provider"),
          "native_model_registration");
    auto h = r.world->physicsModels().addModel("test", a, "provider:force", {});
    check(bool(h), "native_model_binding");
    r.step(60);
    near(r.world->get(a)->velocity.x, 1, .02, "native_model_authority");
    auto spring = r.world->physicsModels().addModel("test", a, "core:spring_damper",
                                                    {{"other_body", double(anchor)}, {"rest_length", 2.}});
    check(bool(spring), "spring_adapter");
    auto persisted = r.world->physicsModels().save();
    persisted.debris[a] = 4.5;
    auto saved = physicsSaveRead(physicsSaveJson(persisted));
    near(saved.debris.at(a), 4.5, 1e-9, "debris_lifetime_roundtrip");
    check(saved.models.size() == 3 && saved.joints.empty(), "save_implicit_joint_not_duplicated");
    auto handles = r.world->physicsModels().models("test");
    for (const auto &m : handles)
        check(!r.world->physicsModels().removeModel("test", m.handle), "remove_before_restore");
    r.world->physicsModels().restore(saved);
    r.step(1);
    auto restored = r.world->physicsModels().models("test");
    check(restored.size() == 3, "restored_models");
    auto custom = std::find_if(restored.begin(), restored.end(),
                               [](const auto &m) { return m.model == "provider:force"; });
    check(custom != restored.end() && custom->state.values.at("evaluations") == 61, "restored_model_state");
    auto frame = r.world->physicsModels().snapshot();
    auto decoded = physicsFrameRead(physicsFrameJson(frame));
    check(decoded.bodies.size() == 2 && decoded.bodies[0].prefab == "test.box", "replication_geometry_codec");
    InteractionResult e;
    e.kind = "impact";
    e.sequence = 17;
    frame.events = {e};
    auto encodedEvent = physicsFrameJson(frame);
    check(encodedEvent["events"][0]["presentation_seed"] == 273, "event_seed_v1");
    auto legacyEvent = encodedEvent;
    legacyEvent["events"][0].erase("event_version");
    legacyEvent["events"][0].erase("presentation_seed");
    check(physicsFrameJson(physicsFrameRead(legacyEvent)) == encodedEvent, "legacy_event_upgrades");
    check(physicsFrameJson(physicsFrameRead(encodedEvent)) == encodedEvent, "event_seed_roundtrip");
    for (const auto *key : {"event_version", "presentation_seed"}) {
        auto invalid = encodedEvent;
        invalid["events"][0][key] = 999;
        bool failed = false;
        try { physicsFrameRead(invalid); } catch (...) { failed = true; }
        check(failed, "reject_incompatible_event_contract");
    }
    auto malformed = physicsFrameJson(frame);
    malformed["events"][0]["source"] = "client";
    bool rejected = false;
    try {
        physicsFrameRead(malformed);
    } catch (...) {
        rejected = true;
    }
    check(rejected, "reject_client_result_source");
    malformed = physicsFrameJson(frame);
    malformed["tick"] = -1;
    rejected = false;
    try {
        physicsFrameRead(malformed);
    } catch (...) {
        rejected = true;
    }
    check(rejected, "reject_negative_tick");
    Replica replica;
    ReplicationFrame old;
    old.tick = 1;
    ReplicaBody sample;
    sample.id = 1;
    sample.position = {10, 0, 0};
    old.bodies = {sample};
    check(replica.accept(old), "origin_old_frame");
    old.tick = 2;
    old.origin = {10, 0, 0};
    old.bodies[0].position = {0, 0, 0};
    check(replica.accept(old), "origin_new_frame");
    near(replica.interpolate(1, .5)->position.x, 0, 1e-9, "origin_rebase_interpolation");
    r.world->physicsModels().cleanup("provider");
    check(!r.world->physicsModels().registry().get("provider:force"), "provider_unload_registry");
    check(r.world->physicsModels().models("test").size() == 2, "provider_unload_foreign_bindings");
    check(!r.world->physicsModels().registry().registerModel(std::make_shared<ServerForce>(), "provider"),
          "provider_reload");
    std::cout << "[PHYSICS] native extension save restore replication source and origin contracts PASS\n";
}
void filtersAndLift() {
    Rig r;
    r.prefab("test.box", BodyMotion::dynamic, {1, 1, 1});
    r.prefab("test.wall", BodyMotion::staticBody, {1, 10, 10}, 1);
    r.start();
    r.backend.setGravity({0, 0, 0});
    auto b = r.spawn("test.box", {-2, 0, 0});
    auto wallId = r.spawn("test.wall", {0, 0, 0});
    auto h = r.world->physicsModels().addModel("test", b, "core:rigid_body",
                                               {{"gravity_factor", 0.},
                                                {"linear_damping", 0.},
                                                {"angular_damping", 0.},
                                                {"category", 2.},
                                                {"mask", 0.},
                                                {"allowed_dofs", 1.},
                                                {"quality", std::string("advanced")}});
    check(bool(h), "filter_dof_config");
    check(!r.world->physicsModels().apply("test", b, {{8, 8, 8}, {}, false, false, true}), "dof_impulse");
    r.step(60);
    near(r.world->get(b)->position.y, 0, .01, "locked_translation_y");
    near(r.world->get(b)->position.z, 0, .01, "locked_translation_z");
    check(r.world->get(b)->position.x > 1, "collision_mask_passthrough");
    Query q;
    q.origin = {-5, 0, 0};
    q.direction = {1, 0, 0};
    q.mask = 1;
    auto hit = r.world->physicsModels().query(q);
    check(!hit.empty() && hit[0].entity == wallId, "query_category_filter");
    PhysicsModelRegistry registry;
    auto model = registry.get("core:aerodynamic_lift");
    PhysicsModelParameters p;
    check(!registry.parameters(
              model->definition(),
              {{"area", 2.}, {"air_density", 1.}, {"lift_coefficient", .5}, {"offset_z", 1.}}, p),
          "lift_parameters");
    BodySample body;
    body.motion = BodyMotion::dynamic;
    body.mass = 2;
    body.volume = 1;
    body.velocity = {10, 0, 0};
    body.centerOfMass = {};
    ModelState state;
    PhysicsInteractionContext c{body};
    check(!model->initialize(c, p, state), "lift_init");
    auto result = model->evaluate(c, p, state);
    check(result.forces.size() == 1, "lift_force");
    near(result.forces[0].value.y, 50, 1e-6, "lift_dynamic_pressure");
    near(result.forces[0].point.z, 1, 1e-9, "lift_application_point");
    c.submergedVolume = 1;
    check(model->evaluate(c, p, state).forces.empty(), "no_air_lift_underwater");
    auto damage = registry.get("core:damage_accumulation");
    check(!registry.parameters(damage->definition(), {}, p), "damage_defaults");
    body.physics.colliders = {{ColliderShape::box, {}, {4, 3, .3}}};
    BodySample other;
    other.id = 2;
    other.motion = BodyMotion::dynamic;
    other.mass = 2;
    ContactSample contact;
    contact.normal = {0, 0, 1};
    contact.relativeVelocity = {0, 0, 10};
    contact.normalImpulse = 20;
    c.contact = &contact;
    c.other = &other;
    ModelState damaged;
    damaged.zones.resize(4);
    auto inactive = damage->evaluate(c, p, damaged);
    check(!inactive.fracture && inactive.events.size() == 1 && inactive.events[0].kind == "model_inactive",
          "missing_live_material_is_not_fracture");
    check(damage->evaluate(c, p, damaged).events.empty(), "inactive_warning_not_repeated");
    std::cout << "[PHYSICS] DOF collision filters and lift analytical check PASS\n";
}
void lua() {
    Rig r;
    r.prefab("test.box", BodyMotion::dynamic, {1, 1, 1});
    r.start();
    r.backend.setGravity({0, 0, 0});
    ClientBridge bridge(*r.world);
    Script script(R"(
    assert(nc.physics.experimental_version==0 and nc.physics.exists('core:impact'))
    assert(not nc.physics.get_definition('core:soft_body').supported)
    local missing,reason=nc.physics.create_body({prefab='test.box',position={'prefab',0,2,0}})
    assert(missing==nil and reason=='invalid_position')
    local id=assert(nc.physics.create_body({prefab='TEST.Box',position={0,2,0},material='core:wood'}))
    local h=assert(nc.physics.add_model(id,'core:rigid_body',{gravity_factor=0,linear_damping=0}))
    assert(nc.physics.get_model(h).entity==id and nc.physics.get_body(id).mass==650)
    assert(not nc.physics.add_model(id,'core:soft_body'))
    assert(not nc.physics.add_model(id,'core:aerodynamic_drag',{air_density=0/0}))
    assert(not nc.physics.add_model(id,'core:aerodynamic_drag',{unexpected=true}))
    assert(not nc.physics.apply_force(id,{x=0/0,y=0,z=0}))
    assert(not nc.physics.set_motor(-1,1,10,true))
    assert(nc.physics.apply_impulse(id,{650,0,0}))
    assert(nc.events.on('physics:result',function(e) assert(e.data.source=='server') end))
    assert(nc.physics.diagnostics().authority=='server')
    return {}
    )");
    auto error = bridge.loadMod("test", script, "client/main.lua", {}, {"physics_models"});
    check(error.empty(), error.c_str());
    r.step(1);
    near(r.world->entities().begin()->second.velocity.x, 1, .01, "Lua_server_impulse");
    Script denied("local id,why=nc.physics.create_body({prefab='test.box'});assert(id==nil and why=='capability_required');return {}");
    check(bridge.loadMod("denied", denied, "client/main.lua").empty(), "physics_capability");
    bridge.disableMod("test", "test", "test", "unload");
    check(r.world->entities().empty() && r.world->physicsModels().models("test").empty(), "physics_unload");
}
void inspectorMod() {
    namespace fs = std::filesystem;
    Rig r; r.prefab("test.cube", BodyMotion::dynamic, {.5,.5,.5},2);
    r.prefab("test.wall", BodyMotion::staticBody, {5,5,.3},100);
    r.start(); r.backend.setGravity({0,0,0});
    const auto cube=r.spawn("test.cube",{0,0,1}), wall=r.spawn("test.wall",{});
    r.zero(cube);
    r.world->physicsModels().addModel("test",cube,"core:impact",{});
    r.world->physicsModels().apply("test",cube,{{4,0,0}}); r.step(1);
    const auto root=fs::path(__FILE__).parent_path().parent_path();
    std::set<std::string> enabled{"physics_inspector"};
    auto catalog=ModRegistry::load(root/"mods",true,&enabled);
    check(catalog.diagnostics.empty(),"inspector_manifest_capability_and_icon");
    ClientBridge client(*r.world);
    const auto folder=fs::temp_directory_path()/("nc-inspector-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directory(folder);client.setSessionDirectory(folder);
    auto files=ModFileSystem::fromDirectory(root/"mods/physics_inspector");
    auto error=client.loadMod("physics_inspector",*files,"client/main.lua",{},
        {"ui_overlay","physics_debug","world_query","session_files"});
    check(error.empty(),error.c_str());
    Script allowed("local d=assert(nc.physics.inspect("+std::to_string(cube)+"));assert(d.owner=='test' and d.body.force_sample_available and d.body.sampled_force.x==4 and d.body.torque_work_available and d.body.torque_work_supported and d.body.energy_sample_dt>0);assert(not nc.physics.apply_force("+std::to_string(cube)+",{1,0,0}));assert(not nc.physics.inspect(-1));return {}");
    error=client.loadMod("reader",allowed,"client/main.lua",{},{"physics_debug"});check(error.empty(),error.c_str());
    Script foreign("assert(nc.physics.inspect("+std::to_string(cube)+").owner=='test');local ok,err=nc.physics.apply_force("+std::to_string(cube)+",{1,0,0});assert(not ok and err=='entity_not_owned');return {}");
    error=client.loadMod("foreign",foreign,"client/main.lua",{},{"physics_debug","physics_models"});check(error.empty(),error.c_str());
    Script denied("assert(nc.physics.debug_bodies==nil and nc.physics.inspect==nil);return {}");
    error=client.loadMod("denied",denied,"client/main.lua",{},{"physics_models"});check(error.empty(),error.c_str());
    auto &ws=client.workspace();ws.viewport(1280,800);ws.setActive(true);
    auto pump=[&]{client.pumpEvents();client.update(.01);check(client.isEnabled("physics_inspector"),"inspector_disabled");};
    ws.move(20,24);ws.button(0,true);ws.button(0,false);
    for(std::size_t i=0;i<ws.tools().size();++i)if(ws.tools()[i].owner=="physics_inspector"){
        const auto rect=ws.iconRect(i);ws.move(rect.x+12,rect.y+12);ws.button(0,true);ws.button(0,false);break;}
    pump();check(ws.window("physics_inspector","inspector")->open,"actual_dock_opens_inspector");
    auto click=[&](const char *id){auto w=ws.window("physics_inspector","inspector");auto widget=ws.widget("physics_inspector","inspector",id);check(widget&&widget->enabled,"inspector_widget_missing");ws.move(w->rect.x+widget->rect.x+10,w->rect.y+32+widget->rect.y+10);ws.button(0,true);ws.button(0,false);pump();};
    auto contains=[&](const std::string &needle){for(int i=1;i<40;++i){auto w=ws.widget("physics_inspector","inspector","line_"+std::to_string(i));if(w&&w->text.find(needle)!=std::string::npos)return true;}return false;};
    click("body_1");check(contains("test.cube"),"foreign_body_selected");
    const auto old=ws.widget("physics_inspector","inspector","line_1")->text;
    click("freeze");r.world->setVelocity(cube,{0,0,-10},"test");r.step(20);client.update(.3);pump();
    check(ws.widget("physics_inspector","inspector","line_1")->text.find(std::to_string(r.world->physicsModels().tick()))==std::string::npos,"freeze_does_not_follow_new_tick");
    click("freeze");click("tab_energy");check(contains("impact_energy"),"correlated_energy_event_visible");
    click("tab_contacts");click("event_prev");
    JointDesc fixed;fixed.a=cube;fixed.b=wall;fixed.breakForce=500;
    check(bool(r.world->physicsModels().createJoint("test",fixed)),"inspector_joint_fixture");
    r.step(1);click("refresh");click("tab_joints");check(contains("fixed"),"foreign_joint_and_reaction_visible");
    JointDesc spring; spring.kind="spring";spring.a=wall;spring.b=cube;spring.minimum=spring.maximum=.5;spring.frequency=1;spring.damping=.2;
    const auto springHandle=r.world->physicsModels().createJoint("test",spring);check(bool(springHandle),"inspector_spring_fixture");
    r.step(1);click("refresh");click("tab_joints");
    bool energyVisible=false;
    for(unsigned page=0;page<4;++page){energyVisible|=contains(u8"\u0420\u0430\u0431\u043e\u0442\u0430 \u043f\u0440\u0438\u0432\u043e\u0434\u0430");click("page_next");}
    check(energyVisible,"actual_inspector_displays_joint_energy_from_lua");
    const auto auditCube=r.spawn("test.cube",{0,0,4});r.zero(auditCube);
    JointDesc audited;audited.kind="spring";audited.a=wall;audited.b=auditCube;
    audited.minimum=audited.maximum=3.75;audited.frequency=1;audited.damping=.2;
    check(bool(r.world->physicsModels().createJoint("test",audited)),"inspector_closed_axial_fixture");r.step(1);
    Script lossReader("local d=assert(nc.physics.inspect("+std::to_string(auditCube)+"));local e=d.joints[1].energy;assert(e.loss_breakdown_available and e.loss_status=='closed_axial' and e.solver_work_available and e.solver_velocity_calls>0 and e.numerical_loss>0 and e.damping_loss>0 and math.abs(e.balance_residual)<0.0001);return {}");
    error=client.loadMod("loss_reader",lossReader,"client/main.lua",{},{"physics_debug"});check(error.empty(),error.c_str());
    click("refresh");click("body_3");click("tab_joints");bool splitVisible=false;
    for(unsigned page=0;page<4;++page){splitVisible|=contains("closed_axial");click("page_next");}
    check(splitVisible,"inspector_shows_verified_loss_split");click("body_1");
    click("tab_body");r.world->remove(cube,"test");click("refresh");
    check(!r.world->physicsModels().inspect(cube).body&&contains("test.cube"),"removed_body_keeps_last_live_display");
    const auto dead=r.world->physicsModels().inspect(cube);check(!dead.events.empty(),"removed_body_history_kept");
    click("export");check(fs::is_regular_file(folder/"physics_inspector/inspection.txt"),"real_inspector_export");
    client.shutdown();check(ws.tools().empty(),"inspector_unload_cleans_workspace");
    check(fs::equivalent(folder.parent_path(),fs::temp_directory_path())&&folder.filename().string().rfind("nc-inspector-",0)==0,"inspector_temp_containment");fs::remove_all(folder);
    std::cout<<"[INSPECTOR] real mod dock, read-only cross-owner access, force snapshot, energy history, freeze/export/unload PASS\n";
}
} // namespace
int main(int argc, char **argv) {
    try {
        if (argc > 1 && std::string(argv[1]) == "--sheet-cut") { sheetCutting(); return 0; }
        if (argc > 1 && std::string(argv[1]) == "--spring-recoil") { springRecoil(); return 0; }
        if (argc > 1 && std::string(argv[1]) == "--break-energy") { breakEnergy(); return 0; }
        if (argc > 1 && std::string(argv[1]) == "--constraint-work") { constraintWork(); return 0; }
        if (argc > 1 && std::string(argv[1]) == "--spring-contact") { springContact(); return 0; }
        if (argc > 1 && std::string(argv[1]) == "--spring-loss") { springLosses(); return 0; }
        if (argc > 1 && std::string(argv[1]) == "--external-work") { externalWork(); return 0; }
        if (argc > 1 && std::string(argv[1]) == "--joint-energy") { jointEnergy(); return 0; }
        if (argc > 1 && std::string(argv[1]) == "--inspector") { inspectorMod(); return 0; }
        if (argc > 1 && (std::string(argv[1]) == "--showcase-assets" || std::string(argv[1]) == "--impact-ledger")) {
            std::set<std::string> enabled{"physics_exam"};
            const auto root = std::filesystem::path(__FILE__).parent_path().parent_path();
            auto catalog = ModRegistry::load(root / "mods", true, &enabled);
            for (const auto &diagnostic : catalog.diagnostics)
                std::cout << diagnostic.message << "\n";
            std::cout << "Showcase prefab count=" << catalog.prefabs.list().size() << "\n";
            if (std::string(argv[1]) == "--impact-ledger") {
                energyLedgerCases(); supportComparison(catalog.prefabs);
            } else preparedShowcase(catalog.prefabs);
            return 0;
        }
        if (argc > 1 && std::string(argv[1]) == "--contact-materials") { materialContactRules(); return 0; }
        if (argc > 1 && std::string(argv[1]) == "--beam-flexure") { beamFlexure(); return 0; }
        if (argc > 1 && std::string(argv[1]) == "--joint-fatigue") { jointFatigue(); return 0; }
        if (argc > 1 && std::string(argv[1]) == "--structural-sections") { structuralSections(); return 0; }
        if(argc>1 && std::string(argv[1])=="--replication-wall"){
            check(wall(23,.30,"clamped",1,true,false,true).fracture,"replication fixture actually fractured");
            return 0;
        }
        if(argc>1) throw std::runtime_error("unknown_test_scenario");
        springRecoil();
        breakEnergy();
        constraintWork();
        springContact();
        springLosses();
        externalWork();
        jointEnergy();
        dynamics();
        materialContactRules();
        structuralSections();
        jointFatigue();
        beamFlexure();
        thermalExchange();
        boundedFluid();
        electricalCircuit();
        delayedRelease();
        collisions();
        energyLedgerCases();
        const auto slick = slide(0), grip = slide(.9);
        check(slick > 4.8 && grip < 1, "Coulomb_friction_not_double_applied");
        std::cout << "[PHYSICS] sliding slick=" << slick << " grip=" << grip << " PASS\n";
        joints();
        queries();
        fluid();
        wallCases();
        contracts();
        filtersAndLift();
        lua();
        std::cout << "Physics Lib numerical checks=" << checks << " PASS\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "FAIL " << e.what() << '\n';
        return 1;
    }
}
