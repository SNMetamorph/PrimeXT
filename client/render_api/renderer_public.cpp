/*
renderer_public.cpp - storage of the renderer API registered for the client code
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

#include "renderer_public.h"

static const client_renderer_api_t *g_pClientRendererAPI = NULL;

const client_renderer_api_t &RendererAPI( void )
{
	return *g_pClientRendererAPI;
}

void Renderer_PublishAPI( const client_renderer_api_t *api )
{
	g_pClientRendererAPI = api;
}
