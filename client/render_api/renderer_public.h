/*
renderer_public.h - public renderer API for the client code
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

#ifndef RENDERER_PUBLIC_H
#define RENDERER_PUBLIC_H
#include "cl_entity.h"

struct ImDrawData;

// get frame count of the specified model
int R_GetModelFrameCount( int modelIndex );

// get bounding box of the studio model attached to the entity
int R_StudioGetBounds( cl_entity_t *e, Vector bounds[2] );

// ImGui OpenGL backend (used by the client UI manager)
bool R_ImGuiBackendInit( const char *glslVersion );
void R_ImGuiBackendShutdown( void );
void R_ImGuiBackendNewFrame( void );
void R_ImGuiBackendRenderDrawData( struct ImDrawData *drawData );

#endif//RENDERER_PUBLIC_H
