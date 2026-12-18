#pragma once

// Platform header that provides OpenGL declarations. On Windows GL/gl.h expects the
// Windows API types, so <windows.h> is included here inside the platform layer instead of
// in core/render sources.

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <GL/gl.h>
