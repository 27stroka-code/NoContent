#pragma once

// NoContent scenario SDK v1. The host calls nc_fixed_update at each physics step.
#define NC_SCENARIO_ABI 1
#define NC_IMPORT(name) __attribute__((import_module("nc_v1"), import_name(name)))

namespace nc {
using Handle = int;
enum class Axis : int { x, y, z };

// A flat rectangle in local XY coordinates. Color is 0xRRGGBB.
struct PanelRect { float left, bottom, right, top; unsigned rgb; };

extern "C" Handle spawn_bytes(const char*, unsigned, double, double, double) NC_IMPORT("spawn");
extern "C" double player_axis(int) NC_IMPORT("player_axis");
// Returns 1 when the command is queued. Use exists() on the next tick to
// confirm that a newly spawned object was accepted by the world.
extern "C" int exists(Handle) NC_IMPORT("exists");
extern "C" int move(Handle, double, double, double) NC_IMPORT("move");
extern "C" int color(Handle, double, double, double) NC_IMPORT("color");
extern "C" int impulse(Handle, double, double, double) NC_IMPORT("impulse");
extern "C" int velocity(Handle, double, double, double) NC_IMPORT("velocity");
extern "C" int remove(Handle) NC_IMPORT("remove");
extern "C" double look_axis(int) NC_IMPORT("look_axis");
extern "C" int face(Handle, double normalX, double normalZ) NC_IMPORT("face");
extern "C" int clicked(Handle) NC_IMPORT("clicked");
extern "C" int panel_bytes(Handle, int layer, const PanelRect*, unsigned bytes) NC_IMPORT("panel");
extern "C" int pcm_bytes(Handle, int rate, const float*, unsigned bytes) NC_IMPORT("pcm_play");
extern "C" double pcm_position(Handle) NC_IMPORT("pcm_position");
extern "C" int pcm_stop(Handle) NC_IMPORT("pcm_stop");

inline double look(Axis axis) { return look_axis(static_cast<int>(axis)); }
inline int panel(Handle entity, int layer, const PanelRect* rects, unsigned count) {
    return panel_bytes(entity, layer, rects, count * sizeof(PanelRect));
}
inline int play_pcm(Handle entity, int rate, const float* samples, unsigned count) {
    return pcm_bytes(entity, rate, samples, count * sizeof(float));
}

template<unsigned N>
Handle spawn(const char (&prefab)[N], double x, double y, double z) {
    return spawn_bytes(prefab, N - 1, x, y, z);
}

inline double player(Axis axis) { return player_axis(static_cast<int>(axis)); }
}

#undef NC_IMPORT

extern "C" void nc_fixed_update(double dt);
