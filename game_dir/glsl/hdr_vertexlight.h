/* FP32 static-model irradiance, evaluated per lightstyle before summation. */
#ifndef HDR_VERTEXLIGHT_H
#define HDR_VERTEXLIGHT_H

#if defined( HDR_VERTEX_LIGHTING )
varying vec3 var_HdrVertexLight[4];
varying vec3 var_HdrVertexDirection[4];

#if defined( GLSL_SHADER_VERTEX )
attribute vec3 attr_HdrVertexLight0;
attribute vec3 attr_HdrVertexLight1;
attribute vec3 attr_HdrVertexLight2;
attribute vec3 attr_HdrVertexLight3;
attribute vec3 attr_HdrVertexDirection0;
attribute vec3 attr_HdrVertexDirection1;
attribute vec3 attr_HdrVertexDirection2;
attribute vec3 attr_HdrVertexDirection3;

void SetHdrVertexStyle(int style, vec3 irradiance, vec3 direction, vec3 worldNormal)
{
	vec3 n = SafeNormalize(worldNormal, vec3(0.0, 0.0, 1.0));
	vec3 l = SafeNormalize(direction, n);
	// Irradiance already includes the baked vertex cosine. Remove it once
	// before applying the actual fragment/normal-map cosine, as for HDR HLMP.
	// Two-sided meshes can be lit opposite their stored vertex normal. Use
	// the magnitude here; the actual visible fragment normal chooses the side.
	var_HdrVertexLight[style] = irradiance / max(abs(dot(n, l)), 0.025);
	var_HdrVertexDirection[style] = l;
}

void SetHdrVertexLighting(vec3 worldNormal)
{
	SetHdrVertexStyle(0, attr_HdrVertexLight0, attr_HdrVertexDirection0, worldNormal);
	SetHdrVertexStyle(1, attr_HdrVertexLight1, attr_HdrVertexDirection1, worldNormal);
	SetHdrVertexStyle(2, attr_HdrVertexLight2, attr_HdrVertexDirection2, worldNormal);
	SetHdrVertexStyle(3, attr_HdrVertexLight3, attr_HdrVertexDirection3, worldNormal);
}
#else
uniform vec4 u_LightStyles;

LightingData HdrVertexLighting(vec3 n, vec3 v, vec3 albedo, MaterialData material)
{
	LightingData lighting = LightingData(vec3(0.0), vec3(0.0));
	for (int style = 0; style < 4; ++style)
	{
		// Uniform per draw: skipping an inactive style does not introduce
		// divergent derivative evaluation in the BRDF implementation.
		if (u_LightStyles[style] == 0.0)
			continue;
		vec3 color = var_HdrVertexLight[style] * (u_LightStyles[style] / 128.0);
		LightingData contribution = ComputeLighting(n, v, var_HdrVertexDirection[style], albedo, color, material);
		lighting.diffuse += contribution.diffuse;
		lighting.specular += contribution.specular;
	}
#if !defined( APPLY_PBS )
	lighting.diffuse /= M_PI;
#endif
	return lighting;
}
#endif
#endif
#endif
