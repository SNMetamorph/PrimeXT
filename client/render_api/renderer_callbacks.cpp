/*
renderer_callbacks.cpp - interface of client callbacks for the renderer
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

#include "renderer_callbacks.h"

static renderer_client_api_t g_rendererClientAPI = {};

const renderer_client_api_t &Renderer_GetClientAPI( void )
{
	return g_rendererClientAPI;
}

void Renderer_SetClientAPI( const renderer_client_api_t &api )
{
	g_rendererClientAPI = api;
}
