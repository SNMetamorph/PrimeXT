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
#include "ref_params.h"
#include "render_api.h"
#include "exportdef.h"
#include "render_api/renderer_types.h"

struct ImDrawData;
struct r_studio_interface_s;
struct engine_studio_api_s;
class CDynLight;
class Radian;

// renderer API provided to the client code by the renderer
typedef struct client_renderer_api_s
{
	// renderer state
	bool	(*IsInitialized)( void );
	bool	(*UseCustomRenderer)( void );
	bool	(*IsNormalPass)( void );

	// renderer lifecycle
	bool	(*Init)( void );
	void	(*Shutdown)( void );
	void	(*VidInit)( void );
	void	(*InitializeConVars)( void );

	// view setup
	void	(*SetViewParams)( const ref_params_t *pparams );

	// scene entities
	qboolean (*AddEntity)( cl_entity_t *clent, int entityType );

	// dynamic lights
	CDynLight *(*AllocDlight)( int key );
	void	(*SetupLightParams)( CDynLight *pl, const Vector &origin, const Vector &angles, float radius, float fov, int type, int flags );
	void	(*SetDlightColor)( CDynLight *pl, const Vector &color );
	void	(*SetDlightDie)( CDynLight *pl, float die );

	// studio models
	struct engine_studio_api_s *(*GetEngineStudio)( void );
	int	(*StudioGetBounds)( cl_entity_t *e, Vector bounds[2] );
	void	(*StudioPushEntityState)( cl_entity_t *ent );
	void	(*StudioPopEntityState)( cl_entity_t *ent );
	void	(*StudioModelStateToEntity)( cl_entity_t *ent, const modelstate_t *state );
	void	(*StudioDecalShoot)( const Vector &normal, const Vector &end, const char *name, cl_entity_t *ent, int flags, modelstate_t *state );
	void	(*StudioRemoveAllDecals)( int entityIndex );
	void	(*StudioSetBonesExternal)( const cl_entity_t *ent, const Vector pos[], const Radian ang[] );
	void	(*StudioAttachmentPosDir)( const cl_entity_t *ent, int num, Vector *pos, Vector *dir );
	void	(*StudioAttachmentPosAng)( const cl_entity_t *ent, int num, Vector *pos, Vector *ang );
	int	(*GetModelFrameCount)( int modelIndex );

	// decals and effects
	void	(*CreateDecal)( const Vector &p, const Vector &n, float ang, const char *sz, int flags, int eIdx, int mIdx, bool source );
	void	(*CreateAurora)( cl_entity_t *ent, const char *file, int attachment, float lifetime );
	void	(*RemoveAurora)( cl_entity_t *ent );
	void	(*GunSmoke)( const Vector &pos, int count );

	// weather
	void	(*SetupRain)( const rain_params_t &params );

	// post effects
	bool	(*GetPostFxEnabled)( void );
	void	(*SetPostFxEnabled)( bool enabled );

	// ImGui OpenGL backend (used by the client UI manager)
	bool	(*ImGuiBackendInit)( const char *glslVersion );
	void	(*ImGuiBackendShutdown)( void );
	void	(*ImGuiBackendNewFrame)( void );
	void	(*ImGuiBackendRenderDrawData)( struct ImDrawData *drawData );
} client_renderer_api_t;

// get the renderer API registered by the renderer
const client_renderer_api_t &RendererAPI( void );

// publish the renderer API for the client code (called by the renderer)
void Renderer_PublishAPI( const client_renderer_api_t *api );

// renderer state
bool R_IsInitialized( void );
bool R_UseCustomRenderer( void );
bool R_IsNormalPass( void );

// renderer lifecycle
bool GL_Init( void );
void GL_Shutdown( void );
void R_VidInit( void );
void R_InitializeConVars( void );

// view setup
void R_SetViewParams( const ref_params_t *pparams );

// scene entities
qboolean R_AddEntity( cl_entity_t *clent, int entityType );

// dynamic lights
CDynLight *CL_AllocDlight( int key );
void R_SetupLightParams( CDynLight *pl, const Vector &origin, const Vector &angles, float radius, float fov, int type, int flags );
void R_SetDlightColor( CDynLight *pl, const Vector &color );
void R_SetDlightDie( CDynLight *pl, float die );

// studio models
int R_StudioGetBounds( cl_entity_t *e, Vector bounds[2] );
void R_StudioPushEntityState( cl_entity_t *ent );
void R_StudioPopEntityState( cl_entity_t *ent );
void R_StudioModelStateToEntity( cl_entity_t *ent, const modelstate_t *state );
void R_StudioDecalShoot( const Vector &normal, const Vector &end, const char *name, cl_entity_t *ent, int flags, modelstate_t *state );
void R_StudioRemoveAllDecals( int entityIndex );
void R_StudioSetBonesExternal( const cl_entity_t *ent, const Vector pos[], const Radian ang[] );
void R_StudioAttachmentPosDir( const cl_entity_t *ent, int num, Vector *pos, Vector *dir );
void R_StudioAttachmentPosAng( const cl_entity_t *ent, int num, Vector *pos, Vector *ang );
int R_GetModelFrameCount( int modelIndex );
int R_InitStudioInterface( int version, struct r_studio_interface_s **ppinterface, struct engine_studio_api_s *pstudio );

// decals and effects
void CreateDecal( const Vector &p, const Vector &n, float ang, const char *sz, int flags = 0, int eIdx = 0, int mIdx = 0, bool source = true );
void UTIL_CreateAurora( cl_entity_t *ent, const char *file, int attachment, float lifetime = 0.0f );
void UTIL_RemoveAurora( cl_entity_t *ent );
void R_GunSmoke( const Vector &pos, int count );

// weather
void R_SetupRain( const rain_params_t &params );

// post effects
bool R_GetPostFxEnabled( void );
void R_SetPostFxEnabled( bool enabled );

// ImGui OpenGL backend (used by the client UI manager)
bool R_ImGuiBackendInit( const char *glslVersion );
void R_ImGuiBackendShutdown( void );
void R_ImGuiBackendNewFrame( void );
void R_ImGuiBackendRenderDrawData( struct ImDrawData *drawData );

// engine entry points implemented by the renderer
extern "C"
{
	int DLLEXPORT HUD_GetRenderInterface( int version, render_api_t *renderfuncs, render_interface_t *callback );
	void DLLEXPORT HUD_DrawNormalTriangles( void );
	void DLLEXPORT HUD_DrawTransparentTriangles( void );
}

#endif//RENDERER_PUBLIC_H
