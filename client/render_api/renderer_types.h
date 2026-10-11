/*
renderer_types.h - data types and constants shared between client and renderer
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

#ifndef RENDERER_TYPES_H
#define RENDERER_TYPES_H
#include "mathlib.h"

// rain message data
typedef struct rain_params_s
{
	int	dripsPerSecond;
	float	distFromPlayer;
	float	windX, windY;
	float	randX, randY;
	int	weatherMode;	// 0 - snow, 1 - rain
	float	globalHeight;
} rain_params_t;

// light types
#define LIGHT_SPOT	0	// standard projection light
#define LIGHT_OMNI	1	// omnidirectional light
#define LIGHT_DIRECTIONAL	2	// parallel light (sun light)

// dlight flags
#define DLF_NOSHADOWS	BIT( 0 )

#endif//RENDERER_TYPES_H
