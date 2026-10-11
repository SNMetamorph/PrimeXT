/*
renderer_shared.h - support code shared between client and renderer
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

#ifndef RENDERER_SHARED_H
#define RENDERER_SHARED_H
#include "vector.h"	// must precede engine headers (const.h includes it inside extern "C")
#include "cdll_int.h"

#ifdef _WIN32
typedef HMODULE dllhandle_t;
#else
typedef void* dllhandle_t;
#endif
typedef struct dllfunc_s
{
	const char *name;
	void	**func;
} dllfunc_t;

// developer levels
enum
{
	DEV_NONE = 0,
	DEV_NORMAL,
	DEV_EXTENDED
};

extern int developer_level;

// console message with developer level filtering
void ALERT( ALERT_TYPE level, char *szFmt, ... );

// load sprite with resolution suffix substitution
SpriteHandle LoadSprite( const char *pszName );

// remove file from the game directory
bool Sys_RemoveFile( const char *path );

#endif//RENDERER_SHARED_H
