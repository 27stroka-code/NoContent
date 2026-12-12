#pragma once
#include "Color.h"
struct lua_State;
namespace nc::color {
bool read(lua_State*,int,Color&); // Strict tagged straight/premultiplied value, no metamethods.
bool tagged(lua_State*,int);
void push(lua_State*,Color);
void installLazy(lua_State*); // nc table on top; allocates module only on first nc.color read.
}
