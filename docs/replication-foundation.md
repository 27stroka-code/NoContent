# Native replication foundation

The game exposes version 2 of its in-process replication contract.
`World::captureReplication()` captures live entities. `ClientBridge::captureReplication()`
adds local-player state when a gameplay host is present. Poll from the game
thread after physics and player updates. Solo play does not generate snapshots
automatically.

## Entity stream

- Send a full snapshot on join. Sequence numbers order captures within one live
  world. The physics tick and monotonic host timestamp have separate purposes.
  The transport binds each receiver to a session and maps its local clock.
- For a complete stream, derive `delta(baseline, current)` from the last
  acknowledged full state. The receiver accepts it only at its matching baseline.
  On `needsFull`, send a fresh full snapshot. Older or duplicate updates are stale.
- `select(current, ids)` updates a subset and preserves all other entities in
  the receiver. A selective frame is not a deletion or a complete delta baseline.
- Deltas contain changed states and explicit removals. A complete keyframe also
  drops absent entities. The host allocates IDs monotonically. A receiver with a
  known complete stream rejects reappearance of a retired ID.
- Positions are relative to the advertised origin. An origin shift forces a
  full snapshot for the delta stream. `Replica::sample` interpolates positions,
  rotations, and velocities on the host's clock independently of rendering.
- Entity state is held in a separate receiver store. Accepting a frame does not
  add Jolt bodies or call authoritative gameplay or Lua operations.

## Additional native components

`RemotePlayers` binds a trusted peer ID to a player ID, validates normalized
movement and look input, and keeps one pending sample per player. The trusted
host applies the input and publishes the resulting state and acknowledged sequence.
The ledger does not create remote player colliders or implement movement itself.

`capturePhysics` reuses existing Physics Lib body, damage, joint, temperature,
and semantic event data. Joining captures skip historical events.
`PhysicsEventCursor` rejects replayed and malformed events before a presentation
consumer processes them. Incoming effects do not execute physics on the receiver.

See [multiplayer mods](multiplayer-modding.md) for the Lua public-state API.

## Local checks

Run `nc_tests --replication-benchmark` for full-frame capture and apply costs
at 16, 256, and 2048 entities. The storage counter reports the current C++
entity array only. It excludes process memory, retained prior frames,
out-of-line strings, and serialized bytes.

Run `nc_physics_lib_tests --replication-wall` for a headless Jolt impact.
The receiver starts before the impact, applies the authoritative fragment
update, and admits the fracture event at most once.
