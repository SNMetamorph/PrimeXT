/*
gl_common.h - common includes for the renderer code
Copyright (C) 2026 SNMetamorph

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.
*/

#ifndef GL_COMMON_H
#define GL_COMMON_H

// interfaces shared with the client code
#include "render_api/renderer_shared.h"
#include "render_api/renderer_callbacks.h"

// engine headers
#include "cvardef.h"
#include "cdll_dll.h"
#include "cl_entity.h"
#include "com_model.h"
#include "const.h"
#include "entity_state.h"
#include "entity_types.h"
#include "enginecallback.h"
#include "exportdef.h"
#include "ref_params.h"
#include "r_studioint.h"
#include "profiler.h"

// shared support code
#include "mathlib.h"
#include "stringlib.h"

inline unsigned int PackRGBA(int r, int g, int b, int a)
{
	r = bound(0, r, 255);
	g = bound(0, g, 255);
	b = bound(0, b, 255);
	a = bound(0, a, 255);
	return ((a) << 24 | (r) << 16 | (g) << 8 | (b));
}

inline void UnpackRGBA(int &r, int &g, int &b, int &a, unsigned int ulRGBA)
{
	a = (ulRGBA & 0xFF000000) >> 24;
	r = (ulRGBA & 0xFF0000) >> 16;
	g = (ulRGBA & 0xFF00) >> 8;
	b = (ulRGBA & 0xFF) >> 0;
}

#endif//GL_COMMON_H
