/*
renderer_callbacks.h - interface of client callbacks for the renderer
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

#ifndef RENDERER_CALLBACKS_H
#define RENDERER_CALLBACKS_H

struct ref_params_s;
struct mstudioevent_s;
struct cl_entity_s;
struct client_renderer_api_s;
class CPostFxParameters;
class IDebugVisualizer;

// table of callbacks provided by the client code for the renderer
typedef struct renderer_client_api_s
{
	void	(*GetScreenSize)( int *width, int *height );
	int	(*GetViewModelIndex)( void );
	int	(*GetCurrentMessageNum)( void );
	bool	(*IsThirdPerson)( void );
	bool	(*IsDead)( void );
	void	(*CalcFirstPersonRefdef)( struct ref_params_s *pparams );
	void	(*StudioEvent)( const struct mstudioevent_s *event, const struct cl_entity_s *entity );
	void	(*DrawNormalTriangles)( void );
	void	(*DrawTransparentTriangles)( void );
	void	(*NewMap)( void );
	void	(*GetPostFxState)( CPostFxParameters *state );
	IDebugVisualizer *(*GetDebugVisualizer)( void );
	void	(*SetRendererAPI)( const struct client_renderer_api_s *api );
	void	(*ImGuiManagerInitialize)( void );
	void	(*ImGuiManagerTerminate)( void );
	void	(*ImGuiManagerNewFrame)( void );
} renderer_client_api_t;

// get the registered client callbacks
const renderer_client_api_t &Renderer_GetClientAPI( void );

// register client callbacks (called once on client initialize)
void Renderer_SetClientAPI( const renderer_client_api_t &api );

// initialize and register the client callbacks implementation
void RenderClientAPI_Init( void );

#endif//RENDERER_CALLBACKS_H
