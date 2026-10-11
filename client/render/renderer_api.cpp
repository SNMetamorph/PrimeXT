/*
renderer_api.cpp - implementation of the client-facing renderer API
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

#include "gl_local.h"
#include "gl_cvars.h"
#include "r_weather.h"
#include "render_api/renderer_public.h"
#include "render_api/renderer_callbacks.h"

static const client_renderer_api_t g_ClientRendererAPI =
{
	R_IsInitialized,
	R_UseCustomRenderer,
	R_IsNormalPass,
	GL_Init,
	GL_Shutdown,
	R_VidInit,
	R_InitializeConVars,
	R_SetViewParams,
	R_AddEntity,
	CL_AllocDlight,
	R_SetupLightParams,
	R_SetDlightColor,
	R_SetDlightDie,
	R_GetEngineStudio,
	R_StudioGetBounds,
	R_StudioPushEntityState,
	R_StudioPopEntityState,
	R_StudioModelStateToEntity,
	R_StudioDecalShoot,
	R_StudioRemoveAllDecals,
	R_StudioSetBonesExternal,
	R_StudioAttachmentPosDir,
	R_StudioAttachmentPosAng,
	R_GetModelFrameCount,
	CreateDecal,
	UTIL_CreateAurora,
	UTIL_RemoveAurora,
	R_GunSmoke,
	R_SetupRain,
	R_GetPostFxEnabled,
	R_SetPostFxEnabled,
	R_ImGuiBackendInit,
	R_ImGuiBackendShutdown,
	R_ImGuiBackendNewFrame,
	R_ImGuiBackendRenderDrawData,
};

/*
====================
R_InitClientAPI

publish the renderer API for the client code
====================
*/
void R_InitClientAPI( void )
{
	if( Renderer_GetClientAPI().SetRendererAPI )
		Renderer_GetClientAPI().SetRendererAPI( &g_ClientRendererAPI );
}
