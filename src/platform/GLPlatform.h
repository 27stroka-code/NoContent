#pragma once
#include <cstdint>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#ifdef SOKOL_GLCORE
#include <GL/gl.h>
#include <utility>
#ifndef _WIN32
#ifndef APIENTRY
#define APIENTRY
#endif
#endif
namespace nc {
using GLProc=void(APIENTRY*)();
GLProc glProc(const char* name);
bool glHasContext();
std::pair<int,int> glDrawableSize();
}
#endif
