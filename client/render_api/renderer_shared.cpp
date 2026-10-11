/*
renderer_shared.cpp - support code shared between client and renderer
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

#include "renderer_shared.h"
#include "enginecallback.h"
#include <stringlib.h>

int developer_level = DEV_NONE;

/*
=============
ALERT

console message with developer level filtering
=============
*/
void ALERT( ALERT_TYPE level, char *szFmt, ... )
{
	char	buffer[2048];	// must support > 1k messages
	va_list	args;

	if( developer_level <= DEV_NONE )
		return;

	if( level == at_aiconsole && developer_level < DEV_EXTENDED )
		return;

	va_start( args, szFmt );
	Q_vsnprintf( buffer, 2048, szFmt, args );
	va_end( args );

	if( level == at_warning )
	{
		gEngfuncs.Con_Printf( va( "^3Warning:^7 %s", buffer ));
	}
	else if( level == at_error  )
	{
		gEngfuncs.Con_Printf( va( "^1Error:^7 %s", buffer ));
	}
	else
	{
		gEngfuncs.Con_Printf( buffer );
	}
}

/*
=============
LoadSprite

load sprite with resolution suffix substitution
=============
*/
SpriteHandle LoadSprite( const char *pszName )
{
	char sz[256];
	int i;

	if( RENDER_GET_PARM( PARM_SCREEN_WIDTH, 0 ) < 640 )
		i = 320;
	else i = 640;

	Q_snprintf( sz, sizeof( sz ), pszName, i );

	return SPR_Load( sz );
}

/*
=============
Sys_RemoveFile

remove file from the game directory
=============
*/
bool Sys_RemoveFile( const char *path )
{
	static char	real_path[1024];
	int	iRet = false;

	if( !path || !*path )
		return false;

	Q_snprintf( real_path, sizeof( real_path ), "%s/%s", gEngfuncs.pfnGetGameDirectory(), path );
	COM_FixSlashes( real_path );
	iRet = remove( real_path );

	return (iRet == 0) ? true : false;
}
