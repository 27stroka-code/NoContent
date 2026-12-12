#pragma once
#include "Server.h"
struct lua_State;
namespace nc::physics {
bool readVector(lua_State *, int, Position &);
const char *readParameters(lua_State *, int, PhysicsModelParameters &);
const char *readJoint(lua_State *, int, JointDesc &);
const char *readCircuit(lua_State *, int, CircuitBranch &);
const char *readFluid(lua_State *, int, FluidVolume &);
const char *readContactRule(lua_State *, int, std::optional<ContactCoefficients> &);
const char *readQuery(lua_State *, int, Query &);
void pushDefinition(lua_State *, const PhysicsModelDefinition &);
void pushInstance(lua_State *, const PhysicsModelInstance &);
void pushJoint(lua_State *, const JointInstance &);
void pushBody(lua_State *, const BodySample &);
void pushEvent(lua_State *, const InteractionResult &);
void pushFrame(lua_State *, const ReplicationFrame &);
void pushInspection(lua_State *, const Inspection &);
} // namespace nc::physics
