/*
 * Compiler-built HDR probe field. No engine pointers or runtime tree building.
 * Copyright (C) 2026 PrimeXT contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include "bsp_extdata.h"
#include "spherical_harmonics.h"
#include <algorithm>
#include <array>
#include <utility>

namespace HdrProbes
{
	constexpr uint32_t Chunk = BspExtData::FourCC('H', 'P', 'R', 'B');
	constexpr uint32_t Version = 1;
	constexpr uint32_t HeaderBytes = 80, NodeBytes = 36, ProbeBytes = 28, StyleBytes = 112;
	constexpr uint32_t VisibilitySize = 16;
	constexpr uint32_t VisibilityTexels = VisibilitySize * VisibilitySize;
	constexpr uint32_t MaxDepth = 16, MaxProbes = 131072, MaxNodes = 262144;
	constexpr uint32_t DirectSun = 256, StyleSlots = 512;

	struct Point
	{
		float x = 0, y = 0, z = 0;
		float operator[](unsigned i) const
		{
			return i == 0 ? x : (i == 1 ? y : z);
		}
	};

	inline Point operator+(Point a, Point b)
	{
		return { a.x + b.x, a.y + b.y, a.z + b.z };
	}

	inline Point operator-(Point a, Point b)
	{
		return { a.x - b.x, a.y - b.y, a.z - b.z };
	}

	inline Point operator*(Point a, float b)
	{
		return { a.x * b, a.y * b, a.z * b };
	}

	inline float Dot(Point a, Point b)
	{
		return a.x * b.x + a.y * b.y + a.z * b.z;
	}

	inline float Length(Point a)
	{
		return std::sqrt(Dot(a, a));
	}

	inline Point Unit(Point a)
	{
		return a * (1.0f / Length(a));
	}

	inline bool Finite(Point p)
	{
		return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
	}

	struct Bounds
	{
		Point mins, maxs;
		bool Contains(Point p) const
		{
			return p.x >= mins.x && p.y >= mins.y && p.z >= mins.z && p.x <= maxs.x && p.y <= maxs.y && p.z <= maxs.z;
		}
		bool Overlaps(const Bounds &b) const
		{
			return maxs.x >= b.mins.x && mins.x <= b.maxs.x && maxs.y >= b.mins.y && mins.y <= b.maxs.y &&
				   maxs.z >= b.mins.z && mins.z <= b.maxs.z;
		}
		void Include(const Bounds &b)
		{
			mins = { std::min(mins.x, b.mins.x), std::min(mins.y, b.mins.y), std::min(mins.z, b.mins.z) };
			maxs = { std::max(maxs.x, b.maxs.x), std::max(maxs.y, b.maxs.y), std::max(maxs.z, b.maxs.z) };
		}
	};

	struct Style
	{
		uint32_t id = 0;
		SphericalHarmonics::RGB sh;
	};

	struct Probe
	{
		Point position;
		float radius = 0; // compact spatial support, in world units
		uint32_t firstStyle = 0, numStyles = 0, firstVisibility = 0;
	};

	// Preorder, stackless traversal: escape is the first node AFTER this subtree.
	// Internal nodes have count=0; leaf blocks reference a contiguous probe range.
	// Bounds enclose spatial supports, not just probe centers or occupied cells.
	struct Node
	{
		Bounds bounds;
		uint32_t escape = 0, first = 0, count = 0;
	};

	struct Field
	{
		Bounds coverage;
		uint32_t faceCount = 0, leafCount = 0;
		float minStep = 0, maxStep = 0;
		std::vector<Node> nodes;
		std::vector<Probe> probes;
		std::vector<Style> styles;
		std::vector<float> visibility;
	};

	inline float Sign(float v)
	{
		return v < 0 ? -1.0f : 1.0f;
	}

	inline Point OctDirection(float u, float v)
	{
		Point n = { u * 2 - 1, v * 2 - 1, 1 - std::fabs(u * 2 - 1) - std::fabs(v * 2 - 1) };
		if (n.z < 0)
		{
			const float x = n.x;
			n.x = (1 - std::fabs(n.y)) * Sign(x);
			n.y = (1 - std::fabs(x)) * Sign(n.y);
		}
		return Unit(n);
	}
	inline void OctCoordinates(Point direction, float &u, float &v)
	{
		Point n = direction * (1.0f / (std::fabs(direction.x) + std::fabs(direction.y) + std::fabs(direction.z)));
		if (n.z < 0)
		{
			const float x = n.x;
			n.x = (1 - std::fabs(n.y)) * Sign(x);
			n.y = (1 - std::fabs(x)) * Sign(n.y);
		}
		u = n.x * 0.5f + 0.5f;
		v = n.y * 0.5f + 0.5f;
	}

	inline float Visibility(const Field &field, const Probe &probe, Point point)
	{
		const Point delta = point - probe.position;
		const float distance = Length(delta);
		if (distance == 0)
			return 1;
		float u, v;
		OctCoordinates(delta, u, v);
		// Each texel stores the minimum of several rays covering its angular bin.
		// Do not bilinearly average distances across wall/open-space discontinuities.
		const unsigned x = std::min(unsigned(u * VisibilitySize), VisibilitySize - 1);
		const unsigned y = std::min(unsigned(v * VisibilitySize), VisibilitySize - 1);
		const float hit = field.visibility[probe.firstVisibility + y * VisibilitySize + x];
		// Conservative fade BEFORE the measured surface, rather than a bias that
		// explicitly allows samples behind it. This can darken near occluders.
		const float fade = std::max(0.25f, std::min(field.minStep * 0.05f, hit * 0.05f));
		const float t = std::clamp((hit - distance) / fade, 0.0f, 1.0f);
		return t * t * (3 - 2 * t);
	}

	struct SampleStats
	{
		uint32_t nodes = 0, candidates = 0, visible = 0;
	};

	struct Contributor
	{
		uint32_t probe;
		float weight;
	};

	struct Query
	{
		Point position;
		uint32_t generation = 0;
		bool valid = false;
		std::vector<Contributor> contributors;
	};

	// No k-nearest cutoff: supports vanish smoothly, so a change of neighboring
	// block/LOD cannot abruptly replace a contributing probe. All styles use the
	// same geometric weights, including probes with zero energy in a given style.
	inline bool FindContributors(const Field &field, Point point, Query &query, SampleStats *stats = nullptr)
	{
		query.position = point;
		query.valid = false;
		query.contributors.clear();
		SampleStats local;
		if (stats)
			*stats = local;
		if (!Finite(point) || !field.coverage.Contains(point))
			return false;
		float total = 0;
		for (uint32_t i = 0; i < field.nodes.size();)
		{
			const Node &node = field.nodes[i];
			++local.nodes;
			if (!node.bounds.Contains(point))
			{
				i = node.escape;
				continue;
			}
			for (uint32_t j = 0; j < node.count; ++j)
			{
				const Probe &probe = field.probes[node.first + j];
				const Point delta = point - probe.position;
				const float q = Dot(delta, delta) / (probe.radius * probe.radius);
				if (q >= 1)
					continue;
				++local.candidates;
				const float visible = Visibility(field, probe, point);
				if (visible <= 0)
					continue;
				++local.visible;
				// Prefer finer measurements where LOD supports overlap, instead of
				// washing out refinement with broad coarse supports. This is a
				// resolution preference, not an affine-exact reconstruction rule.
				const float density = field.minStep / probe.radius;
				const float weight = (1 - q) * (1 - q) * visible * density * density * density;
				total += weight;
				query.contributors.push_back({ node.first + j, weight });
			}
			++i;
		}
		if (stats)
			*stats = local;
		if (total <= 0)
			return false;
		for (Contributor &contributor : query.contributors)
			contributor.weight /= total;
		query.valid = true;
		return true;
	}

	inline void Evaluate(const Field &field, const Query &query, const float styleWeights[StyleSlots],
						 SphericalHarmonics::RGB &out)
	{
		out = {};
		for (const Contributor &contributor : query.contributors)
		{
			const Probe &probe = field.probes[contributor.probe];
			for (uint32_t i = 0; i < probe.numStyles; ++i)
			{
				const Style &style = field.styles[probe.firstStyle + i];
				out.Add(style.sh, contributor.weight * styleWeights[style.id]);
			}
		}
	}

	inline bool Sample(const Field &field, Point point, const float styleWeights[StyleSlots],
					   SphericalHarmonics::RGB &out, SampleStats *stats = nullptr)
	{
		Query query;
		out = {};
		if (!FindContributors(field, point, query, stats))
			return false;
		Evaluate(field, query, styleWeights, out);
		return true;
	}

	struct NearestProbe
	{
		uint32_t probe = 0;
		float distanceSquared = 0;
	};

	struct NearestResult
	{
		std::array<NearestProbe, 8> probes;
		unsigned count = 0;
	};

	// Exact geometric nearest-eight query, also outside coverage. Visibility is
	// intentionally NOT implied: lighting uses FindContributors, not this list.
	inline NearestResult Nearest(const Field &field, Point point)
	{
		NearestResult out;
		if (!Finite(point))
			return out;
		for (uint32_t i = 0; i < field.nodes.size();)
		{
			const Node &n = field.nodes[i];
			float lower = 0;
			for (unsigned axis = 0; axis < 3; ++axis)
			{
				const float delta =
					std::max(n.bounds.mins[axis] - point[axis], std::max(0.0f, point[axis] - n.bounds.maxs[axis]));
				lower += delta * delta;
			}
			if (out.count == 8 && lower > out.probes[7].distanceSquared)
			{
				i = n.escape;
				continue;
			}
			for (uint32_t j = 0; j < n.count; ++j)
			{
				const uint32_t id = n.first + j;
				const Point delta = field.probes[id].position - point;
				const float distance = Dot(delta, delta);
				unsigned position = 0;
				while (position < out.count &&
					   (out.probes[position].distanceSquared < distance ||
						(out.probes[position].distanceSquared == distance && out.probes[position].probe < id)))
					++position;
				if (position >= 8)
					continue;
				const unsigned last = std::min(out.count, 7u);
				for (unsigned k = last; k > position; --k)
					out.probes[k] = out.probes[k - 1];
				out.probes[position] = { id, distance };
				out.count = std::min(out.count + 1, 8u);
			}
			++i;
		}
		return out;
	}

	inline bool ValidBounds(const Bounds &b)
	{
		return Finite(b.mins) && Finite(b.maxs) && b.mins.x <= b.maxs.x && b.mins.y <= b.maxs.y && b.mins.z <= b.maxs.z;
	}

	inline bool Validate(const Field &f)
	{
		if (!ValidBounds(f.coverage) || !std::isfinite(f.minStep) || !std::isfinite(f.maxStep) || f.minStep < 1 ||
			f.maxStep < f.minStep || f.maxStep > 65536 || f.nodes.empty() || f.nodes.size() > MaxNodes ||
			f.probes.empty() || f.probes.size() > MaxProbes || f.styles.size() > size_t(MaxProbes) * 510 ||
			f.visibility.size() != f.probes.size() * VisibilityTexels)
			return false;
		std::vector<uint32_t> ends;
		std::vector<Bounds> parents;
		uint32_t nextProbe = 0, nextStyle = 0;
		for (uint32_t i = 0; i < f.nodes.size(); ++i)
		{
			while (!ends.empty() && ends.back() == i)
			{
				ends.pop_back();
				parents.pop_back();
			}
			const Node &n = f.nodes[i];
			if (!ValidBounds(n.bounds) || n.escape <= i || n.escape > f.nodes.size() ||
				(!ends.empty() && n.escape > ends.back()) || n.first != nextProbe || n.count > 8 ||
				n.count > f.probes.size() - nextProbe)
				return false;
			if (i == 0 && n.escape != f.nodes.size())
				return false;
			if (!parents.empty() &&
				(!parents.back().Contains(n.bounds.mins) || !parents.back().Contains(n.bounds.maxs)))
				return false;
			if (n.count)
			{
				if (n.escape != i + 1)
					return false;
				for (uint32_t j = 0; j < n.count; ++j)
				{
					const Probe &p = f.probes[nextProbe + j];
					if (!Finite(p.position) || !std::isfinite(p.radius) || p.radius <= 0 || p.radius > 2 * f.maxStep ||
						!n.bounds.Contains(p.position - Point{ p.radius, p.radius, p.radius }) ||
						!n.bounds.Contains(p.position + Point{ p.radius, p.radius, p.radius }))
						return false;
				}
				nextProbe += n.count;
			}
			else
			{
				if (n.escape == i + 1 || ends.size() >= MaxDepth)
					return false;
				ends.push_back(n.escape);
				parents.push_back(n.bounds);
			}
		}
		if (nextProbe != f.probes.size())
			return false;
		for (uint32_t i = 0; i < f.probes.size(); ++i)
		{
			const Probe &p = f.probes[i];
			if (p.firstStyle != nextStyle || p.numStyles == 0 || p.numStyles > 510 ||
				p.numStyles > f.styles.size() - nextStyle || p.firstVisibility != i * VisibilityTexels)
				return false;
			uint32_t previous = 0;
			for (uint32_t j = 0; j < p.numStyles; ++j)
			{
				const Style &s = f.styles[nextStyle++];
				if (s.id >= StyleSlots || (s.id & 255) == 255 || (j && s.id <= previous))
					return false;
				previous = s.id;
				for (const auto &c : s.sh.c)
					for (float v : c)
						if (!std::isfinite(v))
							return false;
			}
		}
		if (nextStyle != f.styles.size())
			return false;
		for (float v : f.visibility)
			if (!std::isfinite(v) || v < 0 || v > 262144)
				return false;
		return true;
	}

	inline void WritePoint(uint8_t *p, Point value)
	{
		for (unsigned i = 0; i < 3; ++i)
			BspExtData::WriteFloat(p + i * 4, value[i]);
	}

	inline Point ReadPoint(const uint8_t *p)
	{
		return { BspExtData::ReadFloat(p), BspExtData::ReadFloat(p + 4), BspExtData::ReadFloat(p + 8) };
	}

	inline bool Serialize(const Field &f, std::vector<uint8_t> &out)
	{
		using namespace BspExtData;
		if (!Validate(f))
			return false;
		const uint64_t bytes = HeaderBytes + uint64_t(f.nodes.size()) * NodeBytes +
							   uint64_t(f.probes.size()) * ProbeBytes + uint64_t(f.styles.size()) * StyleBytes +
							   uint64_t(f.visibility.size()) * 4;
		if (bytes > INT32_MAX)
			return false;
		out.assign(size_t(bytes), 0);
		uint8_t *h = out.data();
		Write32(h, HeaderBytes);
		Write32(h + 4, VisibilitySize);
		WritePoint(h + 8, f.coverage.mins);
		WritePoint(h + 20, f.coverage.maxs);
		Write32(h + 32, f.faceCount);
		Write32(h + 36, f.leafCount);
		WriteFloat(h + 40, f.minStep);
		WriteFloat(h + 44, f.maxStep);
		Write32(h + 48, uint32_t(f.nodes.size()));
		Write32(h + 52, uint32_t(f.probes.size()));
		Write32(h + 56, uint32_t(f.styles.size()));
		Write32(h + 60, uint32_t(f.visibility.size()));
		Write32(h + 64, NodeBytes);
		Write32(h + 68, ProbeBytes);
		Write32(h + 72, StyleBytes);
		// h+76 reserved; tables follow in fixed order without native struct packing.
		uint8_t *p = h + HeaderBytes;
		for (const Node &n : f.nodes)
		{
			WritePoint(p, n.bounds.mins);
			WritePoint(p + 12, n.bounds.maxs);
			Write32(p + 24, n.escape);
			Write32(p + 28, n.first);
			Write32(p + 32, n.count);
			p += NodeBytes;
		}
		for (const Probe &probe : f.probes)
		{
			WritePoint(p, probe.position);
			WriteFloat(p + 12, probe.radius);
			Write32(p + 16, probe.firstStyle);
			Write32(p + 20, probe.numStyles);
			Write32(p + 24, probe.firstVisibility);
			p += ProbeBytes;
		}
		for (const Style &s : f.styles)
		{
			Write32(p, s.id);
			p += 4;
			for (const auto &c : s.sh.c)
				for (float v : c)
				{
					WriteFloat(p, v);
					p += 4;
				}
		}
		for (float v : f.visibility)
		{
			WriteFloat(p, v);
			p += 4;
		}
		return true;
	}

	inline bool Parse(const BspExtData::ChunkView &chunk, Field &out)
	{
		using namespace BspExtData;
		if (chunk.type != Chunk || chunk.version != Version || chunk.flags || !chunk.data || chunk.size < HeaderBytes)
			return false;
		const uint8_t *h = chunk.data;
		if (Read32(h) != HeaderBytes || Read32(h + 4) != VisibilitySize || Read32(h + 64) != NodeBytes ||
			Read32(h + 68) != ProbeBytes || Read32(h + 72) != StyleBytes || Read32(h + 76))
			return false;
		const uint32_t nn = Read32(h + 48), np = Read32(h + 52), ns = Read32(h + 56), nv = Read32(h + 60);
		const uint64_t bytes = HeaderBytes + uint64_t(nn) * NodeBytes + uint64_t(np) * ProbeBytes +
							   uint64_t(ns) * StyleBytes + uint64_t(nv) * 4;
		if (bytes != chunk.size || bytes > INT32_MAX || nn > MaxNodes || np > MaxProbes || ns > uint64_t(np) * 510 ||
			nv != uint64_t(np) * VisibilityTexels)
			return false;
		Field f;
		f.coverage = { ReadPoint(h + 8), ReadPoint(h + 20) };
		f.faceCount = Read32(h + 32);
		f.leafCount = Read32(h + 36);
		f.minStep = ReadFloat(h + 40);
		f.maxStep = ReadFloat(h + 44);
		f.nodes.resize(nn);
		f.probes.resize(np);
		f.styles.resize(ns);
		f.visibility.resize(nv);
		const uint8_t *p = h + HeaderBytes;
		for (Node &n : f.nodes)
		{
			n.bounds = { ReadPoint(p), ReadPoint(p + 12) };
			n.escape = Read32(p + 24);
			n.first = Read32(p + 28);
			n.count = Read32(p + 32);
			p += NodeBytes;
		}
		for (Probe &probe : f.probes)
		{
			probe.position = ReadPoint(p);
			probe.radius = ReadFloat(p + 12);
			probe.firstStyle = Read32(p + 16);
			probe.numStyles = Read32(p + 20);
			probe.firstVisibility = Read32(p + 24);
			p += ProbeBytes;
		}
		for (Style &s : f.styles)
		{
			s.id = Read32(p);
			p += 4;
			for (auto &c : s.sh.c)
				for (float &v : c)
				{
					v = ReadFloat(p);
					p += 4;
				}
		}
		for (float &v : f.visibility)
		{
			v = ReadFloat(p);
			p += 4;
		}
		if (!Validate(f))
			return false;
		out = std::move(f);
		return true;
	}
}
