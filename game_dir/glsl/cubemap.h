/*
cubemap.h - handle reflection probes
Copyright (C) 2019 Uncle Mike

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.
*/

#ifndef CUBEMAP_H
#define CUBEMAP_H

#include "fresnel.h"

uniform samplerCube		u_EnvMap0;
uniform samplerCube		u_EnvMap1;
uniform samplerCube		u_SpecularMapIBL0;
uniform samplerCube 	u_SpecularMapIBL1;

uniform vec3		u_BoxMins[2];
uniform vec3		u_BoxMaxs[2];
uniform vec3		u_CubeOrigin[2];
uniform vec2		u_CubeMipCount;
uniform float		u_LerpFactor;

vec3 CubemapBoxParallaxCorrected( const vec3 vReflVec, const vec3 vPosition, const vec3 vCubePos, const vec3 vBoxExtentsMin, const vec3 vBoxExtentsMax )
{
	// parallax correction for local cubemaps using a box as geometry proxy

	vec3 direction = SafeNormalize(vReflVec, vec3(0.0, 0.0, 1.0));
	if (any(lessThanEqual(vBoxExtentsMax, vBoxExtentsMin)))
		return direction;
	// A parallel axis does not constrain the exit distance. Never evaluate
	// 0/0 for pixels on a box plane, nor multiply infinity by a zero ray axis.
	vec3 vFurthestPlane = vec3(1e30);
	for (int axis = 0; axis < 3; ++axis)
	{
		if (abs(direction[axis]) > 1e-6)
		{
			float plane = direction[axis] > 0.0 ? vBoxExtentsMax[axis] : vBoxExtentsMin[axis];
			vFurthestPlane[axis] = (plane - vPosition[axis]) / direction[axis];
		}
	}
	float fDistance = min( min( vFurthestPlane.x, vFurthestPlane.y ), vFurthestPlane.z );
	if (!IsFinite(fDistance) || fDistance < 0.0)
		return direction;

	// apply new reflection position
	vec3 vInterectionPos = vPosition + direction * fDistance;
	return SafeNormalize(vInterectionPos - vCubePos, direction);
}

vec3 CubemapProbeInternal( const vec3 vPos, const vec3 vView, const vec3 nWorld, const float smoothness, samplerCube cubemap0, samplerCube cubemap1 )
{
	vec3 NW = SafeNormalize(nWorld, vec3(0.0, 0.0, 1.0));
	vec3 I = SafeNormalize(vPos - vView, -NW); // in world space
	vec3 wRef = SafeNormalize(reflect(I, NW), NW);
	vec3 R1 = CubemapBoxParallaxCorrected( wRef, vPos, u_CubeOrigin[0], u_BoxMins[0], u_BoxMaxs[0] );
	vec3 R2 = CubemapBoxParallaxCorrected( wRef, vPos, u_CubeOrigin[1], u_BoxMins[1], u_BoxMaxs[1] );
	vec3 srcColor0 = textureCubeLod( cubemap0, R1, u_CubeMipCount.x - smoothness * u_CubeMipCount.x ).rgb;
	vec3 srcColor1 = textureCubeLod( cubemap1, R2, u_CubeMipCount.y - smoothness * u_CubeMipCount.y ).rgb;
	vec3 reflectance = mix( srcColor0, srcColor1, u_LerpFactor );
	return reflectance;
}

vec3 CubemapReflectionProbe( const vec3 vPos, const vec3 vView, const vec3 nWorld, const float smoothness )
{
	return CubemapProbeInternal(vPos, vView, nWorld, smoothness, u_EnvMap0, u_EnvMap1);
}

vec3 CubemapSpecularIBLProbe( const vec3 vPos, const vec3 vView, const vec3 nWorld, const float smoothness )
{
	return CubemapProbeInternal(vPos, vView, nWorld, smoothness, u_SpecularMapIBL0, u_SpecularMapIBL1);
}

#endif//CUBEMAP_H
