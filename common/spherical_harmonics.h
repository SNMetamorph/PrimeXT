/*
 * Real, orthonormal SH through band 2, in world-space XYZ.
 * Copyright (C) 2026 PrimeXT contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <cmath>

namespace SphericalHarmonics
{
	constexpr unsigned Count = 9;
	constexpr float Pi = 3.14159265358979323846f;

	// Order: 00, 1-1(y), 10(z), 11(x), 2-2(xy), 2-1(yz),
	// 20(3z*z-1), 21(xz), 22(x*x-y*y). Direction points towards the light.
	inline void Basis(float x, float y, float z, float out[Count])
	{
		out[0] = 0.2820947918f;
		out[1] = 0.4886025119f * y;
		out[2] = 0.4886025119f * z;
		out[3] = 0.4886025119f * x;
		out[4] = 1.0925484306f * x * y;
		out[5] = 1.0925484306f * y * z;
		out[6] = 0.3153915653f * (3.0f * z * z - 1.0f);
		out[7] = 1.0925484306f * x * z;
		out[8] = 0.5462742153f * (x * x - y * y);
	}

	struct RGB
	{
		float c[Count][3] = {};

		void Add(const RGB &other, float weight)
		{
			for (unsigned i = 0; i < Count; ++i)
				for (unsigned channel = 0; channel < 3; ++channel)
					c[i][channel] += other.c[i][channel] * weight;
		}

		// Project radiance, not irradiance. Weight includes solid angle/pdf.
		void Project(const float direction[3], const float radiance[3], float weight)
		{
			float basis[Count];
			Basis(direction[0], direction[1], direction[2], basis);
			for (unsigned i = 0; i < Count; ++i)
				for (unsigned channel = 0; channel < 3; ++channel)
					c[i][channel] += radiance[channel] * (basis[i] * weight);
		}

		void Irradiance(const float normal[3], float out[3]) const
		{
			float basis[Count];
			Basis(normal[0], normal[1], normal[2], basis);
			out[0] = out[1] = out[2] = 0.0f;
			for (unsigned i = 0; i < Count; ++i)
			{
				const float convolution = i == 0 ? Pi : (i < 4 ? 2.0f * Pi / 3.0f : Pi / 4.0f);
				for (unsigned channel = 0; channel < 3; ++channel)
					out[channel] += c[i][channel] * (basis[i] * convolution);
			}
			// SH coefficients are signed. Clamp only the reconstructed irradiance.
			for (unsigned channel = 0; channel < 3; ++channel)
				if (out[channel] < 0.0f)
					out[channel] = 0.0f;
		}
	};

	// Deterministic equal-area sphere samples, independent of worker scheduling.
	inline void SphereDirection(unsigned i, unsigned count, float out[3])
	{
		const float z = 1.0f - 2.0f * (float(i) + 0.5f) / float(count);
		const float phi = 2.3999632297f * float(i);
		const float radius = std::sqrt(1.0f - z * z);
		out[0] = radius * std::cos(phi);
		out[1] = radius * std::sin(phi);
		out[2] = z;
	}
}
