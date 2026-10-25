/*
 * CPU sampling of compiler-built HDR light probes.
 * Copyright (C) 2026 PrimeXT contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "hdr_probe_field.h"
#include "gl_common.h"
#include "gl_local.h"
#include "gl_world.h"
#include "gl_cvars.h"
#include "render_api/debug_visualizer.h"
#include "render_api/renderer_callbacks.h"

static uint32_t probeGeneration = 1;

static void ProbeStyleWeights(float weights[HdrProbes::StyleSlots])
{
	for (unsigned i = 0; i < 255 && i < MAX_LIGHTSTYLES; ++i)
	{
		// Match brush HDR lightstyle normalization. Do not discard reflected
		// sunlight when realtime sun replaces only its DIRECT contribution.
		weights[i] = tr.lightstyle[i] / 128.0f;
		weights[i | HdrProbes::DirectSun] = tr.sun_light_enabled ? 0.0f : weights[i];
	}
}

bool R_SampleHdrProbes(const Vector &point, Vector coefficients[9], HdrProbes::Query **cache)
{
	if (!world->hdrProbes || !CVAR_TO_BOOL(gl_hdr))
		return false;

	float weights[HdrProbes::StyleSlots] = {};
	ProbeStyleWeights(weights);
	SphericalHarmonics::RGB result;
	HdrProbes::Query local;
	if (cache && !*cache)
		*cache = new HdrProbes::Query;

	HdrProbes::Query &query = cache ? **cache : local;
	const HdrProbes::Point p = { point.x, point.y, point.z };
	if (query.generation != probeGeneration || query.position.x != p.x || query.position.y != p.y ||
		query.position.z != p.z)
	{
		HdrProbes::FindContributors(*world->hdrProbes, p, query);
		query.generation = probeGeneration;
	}
	if (!query.valid)
		return false;

	HdrProbes::Evaluate(*world->hdrProbes, query, weights, result);
	for (unsigned i = 0; i < 9; ++i)
		coefficients[i] = Vector(result.c[i][0], result.c[i][1], result.c[i][2]);
	return true;
}

void R_FreeHdrProbes()
{
	++probeGeneration;
	delete world->hdrProbes;
	world->hdrProbes = nullptr;
}

void R_FreeHdrProbeQuery(HdrProbes::Query *&query)
{
	delete query;
	query = nullptr;
}

void R_DrawHdrProbes()
{
	if (!world->hdrProbes || !CVAR_TO_BOOL(gl_hdr))
		return;

	float weights[HdrProbes::StyleSlots] = {};
	ProbeStyleWeights(weights);
	for (const HdrProbes::Probe &probe : world->hdrProbes->probes)
	{
		Vector position(probe.position.x, probe.position.y, probe.position.z);
		if ((position - RI->view.origin).LengthSqr() > 1024.0f * 1024.0f)
			continue;

		Vector cube[6];
		SphericalHarmonics::RGB sh;
		for (uint32_t i = 0; i < probe.numStyles; ++i)
		{
			const HdrProbes::Style &style = world->hdrProbes->styles[probe.firstStyle + i];
			sh.Add(style.sh, weights[style.id]);
		}
		for (unsigned axis = 0; axis < 6; ++axis)
		{
			float n[3] = {}, e[3];
			n[axis / 2] = axis & 1 ? -1.0f : 1.0f;
			sh.Irradiance(n, e);
			for (unsigned c = 0; c < 3; ++c)
				cube[axis][c] = e[c] / SphericalHarmonics::Pi;
			if (r_show_lightprobes->value >= 3.0f)
			{
				const float fine = world->hdrProbes->minStep * 1.75f / probe.radius;
				const float brightness = Q_max(1.0f, Q_max(cube[axis].x, Q_max(cube[axis].y, cube[axis].z)));
				cube[axis] = Vector(fine, 0.2f, 1.0f - fine) * brightness; // red=fine, blue=coarse
			}
		}
		std::array<Vector, 8> corners;
		for (unsigned i = 0; i < 8; ++i)
			corners[i] = position + Vector(i & 1 ? -4.0f : 4.0f, i & 2 ? -4.0f : 4.0f, i & 4 ? -4.0f : 4.0f);
		const std::array<Vector, 6> faces = { cube[0], cube[2], cube[4], cube[1], cube[3], cube[5] };
		// Preserve HDR until the scene tonemapper; do not round-trip through
		// the legacy byte ambient-cube visualizer or apply its gamma/style again.
		Renderer_GetClientAPI().GetDebugVisualizer()->DrawFilledBox(corners, faces, 1.0f, std::nullopt, true);
	}
}
