/*
 * Adaptive HDR SH probe baking, independent of legacy leaf ambient cubes.
 * Copyright (C) 2026 PrimeXT contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "qrad.h"
#include "hdr_probe_field.h"
#include "hdr_probe_grid.h"
#include <map>

float g_hdrprobe_min_step = 32.0f;
float g_hdrprobe_max_step = 128.0f;
int g_hdrprobe_rays = 256;
int g_hdrprobe_budget = 32768;
bool g_hdrprobes = true;
float g_hdrprobe_error = 0.15f;

namespace
{
	using namespace HdrProbes;
	using SH = SphericalHarmonics::RGB;
	constexpr float RayLength = 131072.0f;
	Field field;
	struct BakedProbe
	{
		std::map<unsigned, SH> styles;
		std::array<float, VisibilityTexels> distances;
	};
	std::vector<BakedProbe> baked;
	std::vector<Bounds> emptyLeaves, surfaces;
	unsigned skipped = 0;
	struct Placements
	{
		std::array<Point, 8> positions;
		uint32_t valid = 0;
	};
	std::map<std::array<float, 4>, Placements> placements;

	Point FromVector(const vec3_t v)
	{
		return { v[0], v[1], v[2] };
	}

	float DirectScale()
	{
		return g_hdr_scale * (g_lightbalance ? g_direct_scale : 1.0f);
	}

	trace_t Trace(Point start, Point direction, float distance, int thread)
	{
		vec3_t a, b;
		const Point end = start + direction * distance;
		VectorSet(a, start.x, start.y, start.z);
		VectorSet(b, end.x, end.y, end.z);
		trace_t trace = {};
		TestLine(thread, a, b, &trace, false);
		return trace;
	}

	int Leaf(Point p)
	{
		int index = 0;
		while (index >= 0)
		{
			const dnode_t &node = g_dnodes[index];
			const dplane_t &plane = g_dplanes[node.planenum];
			const float distance = p.x * plane.normal[0] + p.y * plane.normal[1] + p.z * plane.normal[2] - plane.dist;
			index = node.children[distance < 0 ? 1 : 0];
		}
		return -index - 1;
	}

	bool ValidPosition(Point p)
	{
		const int leaf = Leaf(p);
		if (leaf == 0 || g_dleafs[leaf].contents == CONTENTS_SOLID || g_dleafs[leaf].contents == CONTENTS_SKY)
			return false;
		// Reject points inside/too close to brush and studio occluders. Relocation
		// is deliberately bounded; never hunt arbitrarily through a thin wall.
		for (Point d : { Point{ 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } })
		{
			const trace_t trace = Trace(p, d, 1.0f, 0);
			if (trace.fraction < 1.0f || trace.contents == CONTENTS_SOLID)
				return false;
		}
		return true;
	}

	const Placements &BlockPlacements(const Cell &cell)
	{
		const std::array<float, 4> key = { cell.origin.x, cell.origin.y, cell.origin.z, cell.edge };
		auto found = placements.find(key);
		if (found != placements.end())
			return found->second;
		Placements result;
		const float step = cell.edge * 0.5f;
		for (unsigned i = 0; i < 8; ++i)
		{
			Point p = cell.origin +
					  Point{ 0.25f + 0.5f * (i & 1), 0.25f + 0.5f * ((i >> 1) & 1), 0.25f + 0.5f * ((i >> 2) & 1) } *
						  cell.edge;
			const Point logical = p;
			bool valid = field.coverage.Contains(p) && ValidPosition(p);
			// Placement never moves a valid probe through a wall. Invalid points
			// are searched only within their own subcell, exactly as during emission.
			for (unsigned candidate = 0; !valid && candidate < 8; ++candidate)
			{
				p = logical +
					Point{ candidate & 1 ? 1.0f : -1.0f, candidate & 2 ? 1.0f : -1.0f, candidate & 4 ? 1.0f : -1.0f } *
						(step * 0.25f);
				valid = field.coverage.Contains(p) && ValidPosition(p);
			}
			if (valid)
			{
				result.valid |= 1u << i;
				result.positions[i] = p;
			}
		}
		return placements.emplace(key, result).first->second;
	}

	uint32_t CountProbes(const Cell &cell)
	{
		const uint32_t mask = BlockPlacements(cell).valid;
		uint32_t count = 0;
		for (unsigned i = 0; i < 8; ++i)
			if (mask & (1u << i))
				++count;
		return count;
	}

	bool EmitBlock(const GridBuilder &grid, uint32_t cellIndex)
	{
		const Cell &cell = grid.cells[cellIndex];
		if (!cell.active)
			return false;
		const float edge = cell.edge;
		const uint32_t index = uint32_t(field.nodes.size());
		Node node;
		node.first = uint32_t(field.probes.size());
		field.nodes.push_back(node);
		const float step = edge * 0.5f;
		if (cell.divided)
		{
			bool any = false;
			for (unsigned child = 0; child < 8; ++child)
			{
				const size_t firstChild = field.nodes.size();
				if (EmitBlock(grid, cell.children[child]))
				{
					if (!any)
						node.bounds = field.nodes[firstChild].bounds;
					else
						node.bounds.Include(field.nodes[firstChild].bounds);
					any = true;
				}
			}
			if (!any)
			{
				field.nodes.resize(index);
				return false;
			}
		}
		else
		{
			const Placements &block = BlockPlacements(cell);
			// A leaf brick has 2x2x2 cell-centered probes. Overlapping compact
			// supports cross brick/LOD boundaries without changing a nearest-k set.
			for (unsigned i = 0; i < 8; ++i)
			{
				if (!(block.valid & (1u << i)))
				{
					++skipped;
					continue;
				}
				const Point p = block.positions[i];
				if (field.probes.size() >= unsigned(g_hdrprobe_budget))
					COM_FatalError("Internal error: HDR probe grid exceeded its reserved budget\n");
				Probe probe;
				probe.position = p;
				probe.radius = step * 1.75f;
				const Point r = { probe.radius, probe.radius, probe.radius };
				const Bounds support = { p - r, p + r };
				if (!node.count)
					node.bounds = support;
				else
					node.bounds.Include(support);
				++node.count;
				field.probes.push_back(probe);
			}
			if (!node.count)
			{
				field.nodes.resize(index);
				return false;
			}
		}
		node.escape = uint32_t(field.nodes.size());
		field.nodes[index] = node;
		return true;
	}

	void Project(std::map<unsigned, SH> &styles, unsigned style, Point direction, Point color, float weight)
	{
		if ((style & 255) == 255 || Dot(color, color) == 0)
			return;
		const float d[] = { direction.x, direction.y, direction.z };
		const float c[] = { color.x, color.y, color.z };
		styles[style].Project(d, c, weight);
	}

	void SampleSurface(const trace_t &trace, Point position, Point direction, float weight, BakedProbe &out)
	{
		if (trace.surface == STUDIO_SURFACE_HIT)
		{
			// Studio tracing supplies linear vertex illumination times albedo.
			for (unsigned k = 0; k < MAXLIGHTMAPS && trace.styles[k] != 255; ++k)
				Project(out.styles, trace.styles[k], direction, FromVector(trace.light[k]),
						weight * DirectScale() * trace.studioRadianceScale);
			return;
		}
		if (trace.surface < 0)
			return;
		const dface_t &face = g_dfaces[trace.surface];
		const facelight_t &light = g_facelight[trace.surface];
		if (!light.samples || light.width <= 0 || light.numsamples <= 0)
			return;
		const dtexinfo_t &tex = g_texinfo[face.texinfo];
		if (FBitSet(tex.flags, TEX_SPECIAL))
			return;
		const Point hit =
			position + direction * (trace.fraction * RayLength) - FromVector(g_face_offset[trace.surface]);
		vec_t matrix[2][4];
		LightMatrixFromTexMatrix(&tex, matrix);
		const faceneighbor_t &neighbor = g_faceneighbor[trace.surface];
		const int step = GetTextureStep(&face);
		const float s = (hit.x * matrix[0][0] + hit.y * matrix[0][1] + hit.z * matrix[0][2] + matrix[0][3] -
						 neighbor.lightmapmins[0]) /
						step;
		const float t = (hit.x * matrix[1][0] + hit.y * matrix[1][1] + hit.z * matrix[1][2] + matrix[1][3] -
						 neighbor.lightmapmins[1]) /
						step;
		const int x = std::clamp(int(std::floor(s + 0.5f)), 0, light.width - 1);
		const int height = light.numsamples / light.width;
		const int y = std::clamp(int(std::floor(t + 0.5f)), 0, height - 1);
		const sample_t &sample = light.samples[y * light.width + x];
		for (unsigned k = 0; k < MAXLIGHTMAPS && face.styles[k] != 255; ++k)
		{
			Point radiance;
			float c[3];
			for (unsigned channel = 0; channel < 3; ++channel)
			{
				// Emission is integrated by explicit area-light sampling below;
				// retain only reflected illumination here, without output gamma.
				const float emission = light.texlight[k][channel] * (g_lightbalance ? g_direct_scale : 1.0f);
				c[channel] = std::max(0.0f, sample.light[k][channel] - emission) * g_reflectivity[tex.miptex][channel] *
							 g_hdr_scale / SphericalHarmonics::Pi;
			}
			radiance = { c[0], c[1], c[2] };
			Project(out.styles, face.styles[k], direction, radiance, weight);
		}
	}

	void DirectLighting(Point position, BakedProbe &out, int thread)
	{
		const int leaf = Leaf(position);
		for (directlight_t *light = g_directlights; light; light = light->next)
		{
			if (leaf && light->pvs && !CHECKVISBIT(light->pvs, leaf - 1))
				continue;
			if (light->type == emit_skylight)
			{
				for (int i = 0; i < light->numsunnormals; ++i)
				{
					Point direction = FromVector(light->sunnormals[i]);
					if (Trace(position, direction, RayLength, thread).contents != CONTENTS_SKY)
						continue;
					Project(out.styles, unsigned(light->style) | DirectSun, direction, FromVector(light->intensity),
							light->sunnormalweights[i] * DirectScale());
				}
				continue;
			}
			Point delta = FromVector(light->origin) - position;
			const float distance = Length(delta);
			if (distance < 0.001f)
				continue;
			const Point direction = delta * (1.0f / distance);
			const float denominator = GetLightDenominator(light, std::max(distance, 1.0f));
			if (denominator <= 0)
				continue;
			float factor = 1.0f / denominator;
			if (light->type == emit_surface || light->type == emit_spotlight)
			{
				const float cosine = -Dot(direction, FromVector(light->normal));
				if (light->type == emit_spotlight)
				{
					if (cosine <= light->stopdot2)
						continue;
					factor *= cosine;
					if (cosine < light->stopdot)
						factor *= (cosine - light->stopdot2) / (light->stopdot - light->stopdot2);
				}
				else
				{
					if (cosine * distance <= MINIMUM_PATCH_DISTANCE)
						continue;
					factor *= cosine;
					// Match the existing far-field patch emitter's energy bound.
					if (light->patch_area > 0)
						factor = std::min(factor, 0.4f / light->patch_area);
				}
			}
			else if (light->type != emit_point)
				continue;
			if (Trace(position, direction, distance, thread).contents != CONTENTS_EMPTY)
				continue;
			Project(out.styles, light->style, direction, FromVector(light->intensity), factor * DirectScale());
		}
	}

	void GatherRadiance(Point position, int rays, BakedProbe &out, int thread)
	{
		const float weight = 4.0f * SphericalHarmonics::Pi / rays;
		for (int ray = 0; ray < rays; ++ray)
		{
			float d[3];
			SphericalHarmonics::SphereDirection(ray, rays, d);
			const Point direction = { d[0], d[1], d[2] };
			const trace_t trace = Trace(position, direction, RayLength, thread);
			if (trace.contents == CONTENTS_SKY)
			{
				vec3_t dir, color;
				VectorSet(dir, d[0], d[1], d[2]);
				GetSkyColor(dir, color);
				Project(out.styles, g_skystyle, direction, FromVector(color),
						weight * g_indirect_sun * DirectScale() / SphericalHarmonics::Pi);
			}
			else
				SampleSurface(trace, position, direction, weight, out);
		}
		DirectLighting(position, out, thread);
		if (out.styles.empty())
			out.styles[0] = {}; // a valid black probe is not missing data
	}

	float LightingError(const Cell &cell)
	{
		const Point center = cell.origin + Point{ cell.edge, cell.edge, cell.edge } * 0.5f;
		if (!ValidPosition(center))
			return std::numeric_limits<float>::infinity();
		BakedProbe measured;
		const int rays = std::min(g_hdrprobe_rays, 64);
		GatherRadiance(center, rays, measured, 0);
		std::map<unsigned, SH> predicted;
		for (unsigned i = 0; i < 8; ++i)
		{
			const Point point = cell.origin + Point{ 0.25f + 0.5f * (i & 1), 0.25f + 0.5f * ((i >> 1) & 1),
													 0.25f + 0.5f * ((i >> 2) & 1) } *
												  cell.edge;
			if (!ValidPosition(point))
				return std::numeric_limits<float>::infinity();
			BakedProbe corner;
			GatherRadiance(point, rays, corner, 0);
			for (const auto &entry : corner.styles)
				predicted[entry.first].Add(entry.second, 0.125f);
		}
		// Check every style separately so an off/switchable light cannot be
		// hidden by a much brighter contribution in the default style.
		for (const auto &entry : measured.styles)
			predicted[entry.first];
		float worst = 0;
		for (const auto &entry : predicted)
		{
			const SH &actual = measured.styles[entry.first];
			double error = 0, energy = 0;
			for (unsigned i = 0; i < 9; ++i)
				for (unsigned c = 0; c < 3; ++c)
				{
					const double difference = double(entry.second.c[i][c]) - actual.c[i][c];
					error += difference * difference;
					energy += double(actual.c[i][c]) * actual.c[i][c];
				}
			// Absolute floor avoids refining numerical noise in nearly black areas.
			worst = std::max(worst, float(std::sqrt(error) / (0.01 + g_hdrprobe_error * std::sqrt(energy))));
		}
		return worst;
	}

	void BakeProbe(int index, int thread)
	{
		const Probe &probe = field.probes[index];
		BakedProbe &out = baked[index];
		GatherRadiance(probe.position, g_hdrprobe_rays, out, thread);
		for (unsigned y = 0; y < VisibilitySize; ++y)
			for (unsigned x = 0; x < VisibilitySize; ++x)
			{
				float distance = RayLength;
				// Cover each bin with four stratified rays and a center ray. Minimum
				// distance is conservative among samples, not an exact visibility cone.
				for (unsigned i = 0; i < 5; ++i)
				{
					const float u = (x + (i == 4 ? 0.5f : 0.25f + 0.5f * (i & 1))) / VisibilitySize;
					const float v = (y + (i == 4 ? 0.5f : 0.25f + 0.5f * (i >> 1))) / VisibilitySize;
					const trace_t trace = Trace(probe.position, OctDirection(u, v), RayLength, thread);
					if (trace.contents != CONTENTS_SKY)
						distance = std::min(distance, trace.fraction * RayLength);
				}
				out.distances[y * VisibilitySize + x] = distance;
			}
	}
}

void ComputeHdrProbes()
{
	if (!g_hdr || !g_hdrprobes || g_compatibility_mode == CompatibilityMode::GoldSrc)
		return;
	field = {};
	emptyLeaves.clear();
	surfaces.clear();
	placements.clear();
	skipped = 0;
	field.faceCount = g_numfaces;
	field.leafCount = g_numleafs;
	field.minStep = g_hdrprobe_min_step;
	field.maxStep = g_hdrprobe_max_step;
	field.coverage = { FromVector(g_dmodels[0].mins), FromVector(g_dmodels[0].maxs) };
	for (int i = 1; i <= g_dmodels[0].visleafs; ++i)
	{
		if (g_dleafs[i].contents == CONTENTS_SOLID || g_dleafs[i].contents == CONTENTS_SKY)
			continue;
		Bounds bounds;
		bounds.mins = { float(g_dleafs[i].mins[0]), float(g_dleafs[i].mins[1]), float(g_dleafs[i].mins[2]) };
		bounds.maxs = { float(g_dleafs[i].maxs[0]), float(g_dleafs[i].maxs[1]), float(g_dleafs[i].maxs[2]) };
		emptyLeaves.push_back(bounds);
	}
	for (int i = 0; i < g_numfaces; ++i)
	{
		const dface_t &face = g_dfaces[i];
		Bounds bounds;
		for (int j = 0; j < face.numedges; ++j)
		{
			const int edge = g_dsurfedges[face.firstedge + j];
			Point p =
				FromVector(g_dvertexes[g_dedges[abs(edge)].v[edge < 0 ? 1 : 0]].point) + FromVector(g_face_offset[i]);
			if (!j)
				bounds = { p, p };
			else
				bounds.Include({ p, p });
		}
		if (face.numedges)
			surfaces.push_back(bounds);
	}
	for (int i = 1; i < g_numentities; ++i)
	{
		const entity_t &entity = g_entities[i];
		if (entity.modtype != mod_studio && entity.modtype != mod_alias)
			continue;
		const Bounds bounds = { FromVector(entity.absmin), FromVector(entity.absmax) };
		if (ValidBounds(bounds))
			surfaces.push_back(bounds);
	}
	Msg("Building HDR probe grid (step %g..%g, budget %d)\n", double(g_hdrprobe_min_step), double(g_hdrprobe_max_step),
		g_hdrprobe_budget);
	GridBuilder grid;
	grid.minStep = g_hdrprobe_min_step;
	grid.maxStep = g_hdrprobe_max_step;
	grid.probeLimit = uint32_t(g_hdrprobe_budget);
	grid.probeCounter = CountProbes;
	if (!grid.Build(field.coverage, emptyLeaves, surfaces))
	{
		if (grid.failure == GridFailure::ProbeBudget)
			COM_FatalError("HDR probes: coarsest grid at step <= %g requires %u valid probes, budget is %d; increase "
						   "-hdrprobe-maxstep or -hdrprobe-budget\n",
						   double(g_hdrprobe_max_step), grid.ProbeCount(), g_hdrprobe_budget);
		COM_FatalError("HDR probes: coarse coverage exceeds tree limits; increase -hdrprobe-maxstep\n");
	}
	Msg("HDR probes: geometry grid reserves %u valid probes in %u cells\n", grid.ProbeCount(),
		unsigned(grid.cells.size()));
	if (grid.deferredGeometry)
		Msg("^3Warning:^7 HDR probes: %u geometry refinements deferred by probe/tree budget; some regions retain "
			"coarser spacing\n",
			grid.deferredGeometry);
	std::vector<bool> checked;
	for (;;)
	{
		checked.resize(grid.cells.size(), false);
		std::vector<uint32_t> refine;
		std::vector<std::pair<float, uint32_t>> priorities;
		for (uint32_t i = 0; i < grid.cells.size(); ++i)
		{
			const Cell &cell = grid.cells[i];
			if (checked[i] || !cell.active || cell.divided || cell.edge * 0.5f <= g_hdrprobe_min_step)
				continue;
			checked[i] = true;
			const float error = LightingError(cell);
			if (error > 1)
				priorities.push_back({ error, i });
		}
		std::sort(priorities.begin(), priorities.end(), [](const auto &a, const auto &b)
				  { return a.first != b.first ? a.first > b.first : a.second < b.second; });
		for (const auto &priority : priorities)
			refine.push_back(priority.second);
		if (refine.empty())
			break;
		const uint32_t accepted = grid.RefineWithinBudget(refine);
		Msg("HDR probes: refined %u/%u blocks by lighting error, %u/%d probes reserved (including 2:1 balance)\n",
			accepted, unsigned(refine.size()), grid.ProbeCount(), g_hdrprobe_budget);
		if (accepted < refine.size())
			Msg("^3Warning:^7 HDR probes: lighting error target not met in %u requested blocks; retaining valid "
				"coarser probes\n",
				unsigned(refine.size()) - accepted);
		if (!accepted)
			break;
	}
	EmitBlock(grid, 0);
	if (field.probes.size() != grid.ProbeCount())
		COM_FatalError("Internal error: HDR probe placement changed after grid budgeting\n");
	if (field.probes.empty())
	{
		Msg("HDR probes: no valid sample positions; no HPRB chunk written\n");
		placements.clear();
		return;
	}
	baked.clear();
	baked.resize(field.probes.size());
	RunThreadsOnIndividual(int(field.probes.size()), true, BakeProbe);
	for (unsigned i = 0; i < field.probes.size(); ++i)
	{
		Probe &probe = field.probes[i];
		probe.firstStyle = uint32_t(field.styles.size());
		probe.numStyles = uint32_t(baked[i].styles.size());
		for (const auto &style : baked[i].styles)
			field.styles.push_back({ style.first, style.second });
		probe.firstVisibility = uint32_t(field.visibility.size());
		field.visibility.insert(field.visibility.end(), baked[i].distances.begin(), baked[i].distances.end());
	}
	std::vector<uint8_t> bytes;
	if (!HdrProbes::Serialize(field, bytes))
		COM_FatalError("HDR probes: invalid baked field or BSP size limit exceeded\n");
	SetPrimeXTChunk(Chunk, Version, bytes.data(), bytes.size());
	Msg("HDR probes: %u probes, %u nodes, %u style sets, %u rejected positions, %s\n", unsigned(field.probes.size()),
		unsigned(field.nodes.size()), unsigned(field.styles.size()), skipped, Q_memprint(bytes.size()));
	field = {};
	baked.clear();
	emptyLeaves.clear();
	surfaces.clear();
	placements.clear();
}
