#include "Server.h"
#include "server/World.h"
#include <cmath>

namespace nc::physics {
namespace {
constexpr unsigned activeLimit = 16, deferredLimit = 48;

sheet::Pose localPose(const EntityMetadata &body, sheet::Pose pose) {
    return {unrotate(body.rotation, sub(pose.heel, body.position)),
            unrotate(body.rotation, sub(pose.tip, body.position))};
}
bool validPose(const sheet::Pose &pose) {
    const auto validPoint = [](Position p) {
        return std::abs(p.x) <= 16 && std::abs(p.y) <= 16 && std::abs(p.z) <= 16;
    };
    return validPoint(pose.heel) && validPoint(pose.tip) && length(sub(pose.tip, pose.heel)) <= 4;
}
std::optional<sheet::Material> profile(const EntityMetadata &body) {
    if (!body.resolvedMaterial) return {};
    const auto &p = body.resolvedMaterial->physics;
    const auto property = [&](const char *key, double fallback = 0) {
        const auto value = p.mechanics.find(key);
        return value == p.mechanics.end() ? fallback : value->second;
    };
    sheet::Material material{property("fracture_energy"), property("shear_yield_strength"),
                             property("compressive_strength"), p.friction,
                             property("grain_angle_rad"), property("cross_grain_factor", 1)};
    if (!material.valid()) return {};
    return material;
}
bool sameSegment(sheet::Segment a, sheet::Segment b) {
    return (a.from == b.from && a.to == b.to) || (a.from == b.to && a.to == b.from);
}
} // namespace

const char *Server::setSheet(const std::string &owner, EntityId id) {
    const auto body = world_.get(id, owner);
    if (!body || body->prefabId.rfind(owner + ".", 0) != 0) return "sheet_not_owned";
    if (body->sheet) return body->sheet->dynamic ? "sheet_already_detached" : nullptr;
    if (!backend_ || body->physics.motion != BodyMotion::staticBody || body->physics.colliders.size() != 1 ||
        body->physics.colliders.front().shape != ColliderShape::box || !profile(*body))
        return "sheet_requires_material_and_static_box";
    const auto &box = body->physics.colliders.front();
    if (length(box.offset) > 1e-8 || box.size.x < .2 || box.size.x > 20 ||
        box.size.y < .2 || box.size.y > 20 || body->material.overrides.mass ||
        std::any_of(models_.begin(), models_.end(),
          [&](const auto &m) { return m.second.entity == id; }))
        return "unsupported_sheet_body";
    if (std::any_of(joints_.begin(), joints_.end(), [&](const auto &j) {
        return j.second.description.a == id || j.second.description.b == id;
    })) return "sheet_has_attachments";
    auto geometry = sheet::rectangle(box.size.x, box.size.y, box.size.z, body->physics.density);
    geometry.parent = id;
    return world_.replaceSheet(id, std::make_shared<const sheet::Geometry>(std::move(geometry))) ?
        nullptr : "sheet_shape_rejected";
}

const char *Server::beginSheetCut(const std::string &owner, EntityId id, sheet::Drive drive, sheet::Pose pose) {
    const auto body = world_.get(id, owner);
    if (!backend_ || !body || !body->sheet || body->sheet->dynamic) return "sheet_not_owned_or_detached";
    pose = localPose(*body, pose);
    if (!drive.valid() || !validPose(pose)) return "invalid_sheet_tool";
    if (sheetSamples_.count(id)) return "sheet_sample_pending";
    auto &cut = sheetCuts_[id];
    if (!cut.through.empty()) return "sheet_stroke_unfinished";
    cut.target = id;
    cut.owner = owner;
    cut.drive = drive;
    cut.last = pose;
    cut.remaining = drive.work;
    return nullptr;
}
const sheet::Session *Server::sheetCut(const std::string &owner, EntityId id) const {
    const auto found = sheetCuts_.find(id);
    return found == sheetCuts_.end() || found->second.owner != owner ? nullptr : &found->second;
}
const char *Server::sampleSheetCut(const std::string &owner, EntityId id, sheet::Pose pose, bool finish) {
    const auto body = world_.get(id, owner);
    if (!backend_ || !body || !sheetCut(owner, id)) return "no_sheet_stroke";
    pose = localPose(*body, pose);
    if (!validPose(pose)) return "invalid_sheet_tool_pose";
    if (sheetSamples_.size() >= 16 || !sheetSamples_.try_emplace(id, SheetSample{pose, finish}).second)
        return "sheet_sample_budget";
    return nullptr;
}
const char *Server::queueSheetFinish(const std::string &owner, EntityId id) {
    const auto *cut = sheetCut(owner, id);
    if (!backend_ || !cut) return "no_sheet_stroke";
    if (sheetSamples_.size() >= 16 || !sheetSamples_.try_emplace(id, SheetSample{cut->last, true}).second)
        return "sheet_sample_budget";
    return nullptr;
}
void Server::updateSheetCuts() {
    // The fixed tick owns both observation order and the commit. Lua submits at most one pose per target.
    for (const auto &[id, sample] : sheetSamples_) {
        const auto body = world_.get(id);
        auto at = sheetCuts_.find(id);
        if (!body || !body->sheet || at == sheetCuts_.end()) continue;
        auto &cut = at->second;
        const auto material = profile(*body);
        const auto &geometry = *body->sheet;
        if (!material) continue;
        double timeBudget = std::min(cut.remaining, cut.drive.power * dt_);
        for (const auto &candidate : sheet::sweep(cut.last, sample.pose, dt_)) {
            for (const auto &trace : sheet::clipTrace(geometry.contours, candidate)) {
                const auto &segment = trace.segment;
                if (cut.through.size() >= sheet::strokeLimit || timeBudget <= 0 ||
                    std::any_of(cut.through.begin(), cut.through.end(), [&](auto s) { return sameSegment(s, segment); }))
                    continue;
                auto partial = std::find_if(cut.partial.begin(), cut.partial.end(),
                                            [&](const auto &p) { return sameSegment(p.segment, segment); });
                if (partial == cut.partial.end() && cut.partial.size() >= sheet::strokeLimit) continue;
                const double prior = partial == cut.partial.end() ? 0 : partial->depth;
                auto work = sheet::requiredWork(*material, segment, geometry.thickness, cut.drive.kerf);
                const auto need = work.total();
                if (need <= 0) continue;
                const auto applied = std::min({need * (1 - prior), timeBudget,
                                               cut.drive.force * trace.localSpeed * dt_});
                if (applied <= 0) continue;
                cut.remaining = std::max(0., cut.remaining - applied);
                timeBudget -= applied;
                const double depth = prior + applied / need;
                if (depth >= 1 - 1e-9) {
                    cut.through.push_back(segment);
                    if (partial != cut.partial.end()) cut.partial.erase(partial);
                } else if (partial == cut.partial.end()) cut.partial.push_back({segment, depth});
                else partial->depth = depth;
                InteractionResult event;
                event.kind = depth >= 1 - 1e-9 ? "sheet_cut_progress" : "sheet_partial_cut";
                event.entity = id;
                event.material = body->material.id;
                event.point = add(body->position, rotate(body->rotation, sheet::metres(segment.from)));
                event.normal = rotate(body->rotation, {0, 0, 1});
                const auto fraction = applied / need;
                event.values = {{"work_j", applied}, {"separation_j", work.separation * fraction},
                    {"shear_j", work.shear * fraction}, {"friction_j", work.friction * fraction},
                    {"indentation_j", work.indentation * fraction}, {"depth_m", geometry.thickness * std::min(1., depth)},
                    {"speed_m_s", trace.localSpeed}, {"local_end_x", sheet::metres(segment.to).x},
                    {"local_end_y", sheet::metres(segment.to).y}};
                publish(cut.owner, std::move(event));
            }
        }
        cut.last = sample.pose;
        if (sample.finish) finishSheetCut(id, cut);
    }
    sheetSamples_.clear();
    activateDeferredSheets();
}
void Server::finishSheetCut(EntityId id, sheet::Session &cut) {
    if (cut.through.empty()) return;
    const auto source = world_.get(id);
    const auto &old = *source->sheet;
    const auto split = sheet::subtract(old.contours, cut.through, cut.drive.kerf);
    InteractionResult event;
    event.kind = "sheet_cut_rejected";
    event.entity = id;
    event.material = source->material.id;
    event.point = source->position;
    event.values["segments"] = double(cut.through.size());
    if (!split || split->components.empty() ||
        deferredSheets_.size() + split->components.size() - 1 > deferredLimit) {
        event.values["reject_stage"] = 1;
        cut.through.clear();
        publish(cut.owner, std::move(event));
        return;
    }
    std::size_t retained = 0;
    bool anchored = false;
    for (std::size_t i = 0; i < split->components.size(); ++i) {
        if (sheet::contains(split->components[i], old.anchor)) {
            retained = i;
            anchored = true;
            break;
        }
        if (sheet::area(split->components[i]) > sheet::area(split->components[retained])) retained = i;
    }
    auto updated = old;
    updated.contours = split->components[retained];
    ++updated.revision;
    if (!anchored) updated.anchor = updated.contours.front().front();
    std::vector<sheet::Deferred> pieces;
    for (std::size_t i = 0; i < split->components.size(); ++i) {
        if (i == retained) continue;
        auto piece = updated;
        piece.dynamic = true;
        piece.contours = split->components[i];
        auto low = piece.contours.front().front(), high = low;
        for (auto p : piece.contours.front()) {
            low.x = std::min(low.x, p.x); low.y = std::min(low.y, p.y);
            high.x = std::max(high.x, p.x); high.y = std::max(high.y, p.y);
        }
        const sheet::Point centre{(low.x + high.x) / 2, (low.y + high.y) / 2};
        for (auto &ring : piece.contours)
            for (auto &p : ring) { p.x -= centre.x; p.y -= centre.y; }
        piece.anchor = {};
        if (!sheet::extrude(piece, source->physics)) {
            event.values["reject_stage"] = 2;
            cut.through.clear();
            publish(cut.owner, std::move(event));
            return;
        }
        const auto position = add(source->position, rotate(source->rotation, sheet::metres(centre)));
        pieces.push_back({std::move(piece), source->prefabId, source->owner, source->material.id,
                          position, source->rotation});
    }
    cut.through.clear();
    if (world_.replaceSheet(id, std::make_shared<const sheet::Geometry>(updated))) {
        event.kind = "sheet_through_cut";
        event.values = {{"topology_revision", double(updated.revision)}, {"detached", double(pieces.size())},
                        {"discarded_mass_kg", split->discardedArea * old.thickness * old.density}};
        for (auto &piece : pieces) deferredSheets_.push_back(std::move(piece));
    } else event.values["reject_stage"] = 3;
    publish(cut.owner, std::move(event));
}
void Server::activateDeferredSheets() {
    if (deferredSheets_.empty() || world_.physicalSpawnSlots() == 0) return;
    const auto active = std::count_if(world_.entities().begin(), world_.entities().end(),
        [](const auto &entity) { return entity.second.sheet && entity.second.sheet->dynamic; });
    if (active >= activeLimit) return;
    const auto &next = deferredSheets_.front();
    EntityMetadata source{};
    source.position = next.position;
    source.rotation = next.rotation;
    source.owner = next.owner;
    source.prefabId = next.prefab;
    source.material.id = next.material;
    const auto spawned = world_.spawnSheet(source, std::make_shared<const sheet::Geometry>(next.geometry));
    if (spawned) {
        InteractionResult event;
        event.kind = "sheet_fragment";
        event.entity = next.geometry.parent;
        event.other = spawned.id;
        event.material = next.material;
        event.point = next.position;
        event.values = {{"topology_revision", double(next.geometry.revision)},
                        {"mass_kg", sheet::area(next.geometry.contours) * next.geometry.thickness * next.geometry.density}};
        publish(next.owner, std::move(event));
    }
    if (spawned || (spawned.error != SpawnError::worldLimit && spawned.error != SpawnError::physicsBodyLimit))
        deferredSheets_.erase(deferredSheets_.begin());
}
} // namespace nc::physics
