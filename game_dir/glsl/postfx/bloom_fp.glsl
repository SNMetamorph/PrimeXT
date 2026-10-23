/*
gaussblur_fp.glsl - Bloom onscreen using mips program
Copyright (C) 2021 ncuxonaT

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.
*/

#include "texfetch.h"

uniform sampler2D	u_ScreenMap;
uniform float		u_MipLod; // last allocated scene mip

varying vec2		var_TexCoord;

void main()
{	
	vec4 tex = vec4(0.0);	
	for (int i = 2; i <= 6; ++i)
	{
		float lod = min(float(i), u_MipLod);
		vec2 texSize = vec2(textureSize(u_ScreenMap, int(lod)));
		vec4 sampleColor = SanitizeRadiance(textureBicubic(u_ScreenMap, var_TexCoord, lod, texSize));
		tex += sampleColor * (i == 2 ? 0.1 : 0.05);
	}
		
	tex += SanitizeRadiance(textureLod(u_ScreenMap, var_TexCoord, min(1.0, u_MipLod))) * 0.25;
	
	gl_FragColor = tex;
}
