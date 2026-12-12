# Building a multiplayer mod

## Host setup

Use the native game thread to poll the authoritative world after its simulation
and player updates. Create a separate `Replica` per selected world stream.
Your transport owns connection setup, peer authentication, serialization,
packet limits, rate limits, delivery, and session boundaries. Bind input
submission to the authenticated connection rather than to an ID from its payload.

NoContent publishes authoritative outcomes. Receiver state is intended for
presentation. Authoritative constraints, damage, and spawned fragments are
computed on the host.

## Publish shared app state from Lua

```lua
assert(nc.replication.declare("screen", 1))
assert(nc.replication.set("screen", "READY"))       -- session value
assert(nc.replication.set("screen", "READY", id))   -- entity owned by this mod
local text = nc.replication.get("screen", id)
```

All names live under the calling mod's ID. This is opt-in public state.
`ClientBridge::capturePublicData()` returns all currently published values for
initial sync, with schema versions and revisions. Use a documented payload
encoding and have receivers reject incompatible schema versions. Payloads are
opaque byte strings up to 1024 bytes. Across the session there are at most 64
channels and 256 live values. A value can change once per physics tick and the
store allows 32 changed values per tick in total. Failures return `nil, reason`.
Despawn removes entity values. Disabling a mod clears its published state.

A physical screen can use its ordinary entity ID for the transform and the
entity-scoped public channel for application data. This does not capture Q
Workspace windows, cursor, local files, Terminal contents or browser data.

## Current integration limits

The receiving store has no scene or avatar renderer attached. The player
ledger requires a host-side avatar/controller adapter. The game has no built-in
wire protocol or public transport, authoritative receiver for custom Lua
channels, per-player Lua data channel, replicated Lua event stream, or peer-side
PhysicAnim wiring. Shared app state is explicit. Q Workspace stays local.
