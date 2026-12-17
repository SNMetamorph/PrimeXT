/* World-space SH9 radiance; basis matches common/spherical_harmonics.h. */
#ifndef HDR_PROBES_H
#define HDR_PROBES_H

uniform vec3		u_HdrProbeSH[9];
uniform int		u_HdrProbeEnabled;

vec3 HdrProbeIrradiance(vec3 n)
{
	// Cosine convolution per band: pi, 2*pi/3, pi/4. Clamp only the
	// reconstructed irradiance, never the signed SH coefficients.
	vec3 e = u_HdrProbeSH[0] * (0.2820947918 * M_PI);
	e += (u_HdrProbeSH[1] * n.y + u_HdrProbeSH[2] * n.z + u_HdrProbeSH[3] * n.x)
		* (0.4886025119 * (2.0 * M_PI / 3.0));
	e += (u_HdrProbeSH[4] * (n.x * n.y) + u_HdrProbeSH[5] * (n.y * n.z)
		+ u_HdrProbeSH[7] * (n.x * n.z)) * (1.0925484306 * (M_PI / 4.0));
	e += u_HdrProbeSH[6] * (0.3153915653 * (3.0 * n.z * n.z - 1.0) * (M_PI / 4.0));
	e += u_HdrProbeSH[8] * (0.5462742153 * (n.x * n.x - n.y * n.y) * (M_PI / 4.0));
	return max(e, vec3(0.0));
}

#endif
