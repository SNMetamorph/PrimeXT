// Standalone: cl /std:c++17 /EHsc /W4 /fsanitize=address tests\hdr_probe_test.cpp
#include "../common/hdr_probe_grid.h"
#include <cassert>
#include <iostream>
#include <limits>
#include <random>

using namespace HdrProbes;
using SH = SphericalHarmonics::RGB;

namespace
{
	void Near(float actual, float expected, float tolerance = 0.001f)
	{
		assert(std::isfinite(actual));
		assert(std::fabs(actual - expected) <= tolerance * std::max(1.0f, std::fabs(expected)));
	}

	SH Constant(float r, float g, float b)
	{
		SH sh;
		const float scale = std::sqrt(4.0f * SphericalHarmonics::Pi);
		sh.c[0][0] = r * scale;
		sh.c[0][1] = g * scale;
		sh.c[0][2] = b * scale;
		return sh;
	}

	Field EmptyField()
	{
		Field f;
		f.coverage = { { -1024, -1024, -1024 }, { 1024, 1024, 1024 } };
		f.minStep = 4;
		f.maxStep = 128;
		f.faceCount = 12;
		f.leafCount = 3;
		f.nodes.push_back({});
		return f;
	}

	void AddProbe(Field &f, Point p, float radius, const SH &sh, unsigned style = 0)
	{
		Probe probe;
		probe.position = p;
		probe.radius = radius;
		probe.firstStyle = uint32_t(f.styles.size());
		probe.numStyles = 1;
		probe.firstVisibility = uint32_t(f.visibility.size());
		f.styles.push_back({ style, sh });
		f.visibility.resize(f.visibility.size() + VisibilityTexels, 131072);
		const Point r = { radius, radius, radius };
		Node n;
		n.bounds = { p - r, p + r };
		n.first = uint32_t(f.probes.size());
		n.count = 1;
		n.escape = uint32_t(f.nodes.size() + 1);
		if (f.probes.empty())
			f.nodes[0].bounds = n.bounds;
		else
			f.nodes[0].bounds.Include(n.bounds);
		f.probes.push_back(probe);
		f.nodes.push_back(n);
		f.nodes[0].escape = uint32_t(f.nodes.size());
	}

	std::array<float, StyleSlots> Weights()
	{
		std::array<float, StyleSlots> weights;
		weights.fill(1);
		return weights;
	}

	void TestSH()
	{
		SH projected;
		const float color[] = { 1e6f, 2e5f, 0.25f };
		constexpr unsigned rays = 16384;
		for (unsigned i = 0; i < rays; ++i)
		{
			float d[3];
			SphericalHarmonics::SphereDirection(i, rays, d);
			projected.Project(d, color, 4 * SphericalHarmonics::Pi / rays);
		}
		for (unsigned i = 0; i < 100; ++i)
		{
			float d[3], e[3];
			SphericalHarmonics::SphereDirection(i, 100, d);
			projected.Irradiance(d, e);
			for (unsigned c = 0; c < 3; ++c)
				Near(e[c], color[c] * SphericalHarmonics::Pi, 0.0005f);
		}
		SH directional;
		const float direction[] = { 0, 0, 1 }, red[] = { 1e6f, 0, 0 };
		directional.Project(direction, red, 1);
		float along[3], across[3];
		directional.Irradiance(direction, along);
		const float x[] = { 1, 0, 0 };
		directional.Irradiance(x, across);
		assert(along[0] > across[0] && along[1] == 0);
		// Known truncated cosine kernel at dot(n,l)=1: 1/4+1/2+5/16.
		Near(along[0], 1e6f * 1.0625f);
		std::cout << "PASS: SH projection, cosine convolution, directionality and HDR range\n";
	}

	void TestFormat()
	{
		Field f = EmptyField();
		SH signedSH = Constant(1e6f, 2, 3);
		signedSH.c[3][0] = -12345;
		AddProbe(f, { -4, 0, 0 }, 32, signedSH);
		AddProbe(f, { 4, 0, 0 }, 32, Constant(0, 2e6f, 0), 7 | DirectSun);
		assert(Validate(f));
		std::vector<uint8_t> bytes;
		assert(Serialize(f, bytes));
		const auto parse = [&](const std::vector<uint8_t> &input)
		{
			Field out;
			return HdrProbes::Parse({ Chunk, Version, 0, input.data(), input.size() }, out);
		};
		assert(parse(bytes));
		Field out;
		assert(HdrProbes::Parse({ Chunk, Version, 0, bytes.data(), bytes.size() }, out));
		assert(out.styles[0].sh.c[3][0] == -12345 && out.styles[1].id == (7 | DirectSun));
		std::vector<uint8_t> encoded;
		assert(Serialize(out, encoded) && encoded == bytes);
		for (size_t length = 0; length < bytes.size(); ++length)
		{
			Field truncated;
			assert(!HdrProbes::Parse({ Chunk, Version, 0, bytes.data(), length }, truncated));
		}
		for (unsigned offset : { 0u, 4u, 48u, 52u, 56u, 60u, 64u, 68u, 72u, 76u })
		{
			auto corrupt = bytes;
			BspExtData::Write32(corrupt.data() + offset, UINT32_MAX);
			assert(!parse(corrupt));
		}
		auto corrupt = bytes;
		BspExtData::Write32(corrupt.data() + HeaderBytes + 24, 0); // escape cycle
		assert(!parse(corrupt));
		f.nodes[0].bounds.maxs.x = 0;
		assert(!Validate(f));
		f.nodes[0].bounds.maxs.x = 36;
		f.styles[0].sh.c[0][0] = std::numeric_limits<float>::quiet_NaN();
		assert(!Validate(f));
		std::cout << "PASS: HPRB round-trip, signed coefficients, truncation and malformed-data rejection\n";
	}

	void TestInterpolation()
	{
		Field f = EmptyField();
		for (int i = -10; i <= 10; ++i)
			AddProbe(f, { float(i * 8), 0, 0 }, 24, Constant(1e6f, 100, 0.25f));
		assert(Validate(f));
		const auto weights = Weights();
		for (int i = -100; i <= 100; ++i)
		{
			SH out;
			assert(Sample(f, { i * 0.5f, 0, 0 }, weights.data(), out));
			for (unsigned c = 0; c < 3; ++c)
				Near(out.c[0][c], f.styles[0].sh.c[0][c]);
		}
		// Zero-energy probes must still contribute to normalization; otherwise a
		// switched-off style would keep its brightness near a dark neighboring probe.
		f = EmptyField();
		AddProbe(f, { -4, 0, 0 }, 16, Constant(1, 0, 0), 0);
		AddProbe(f, { 4, 0, 0 }, 16, Constant(0, 1, 0), 7);
		SH out;
		auto animated = Weights();
		animated[7] = 0;
		assert(Sample(f, { 0, 0, 0 }, animated.data(), out));
		Near(out.c[0][0], Constant(0.5f, 0, 0).c[0][0]);
		Near(out.c[0][1], 0);
		animated[7] = 2;
		assert(Sample(f, { 0, 0, 0 }, animated.data(), out));
		Near(out.c[0][1], Constant(0, 1, 0).c[0][1]);
		assert(!Sample(f, { 200, 200, 200 }, weights.data(), out));
		assert(!Sample(f, { 2000, 0, 0 }, weights.data(), out));
		f = EmptyField();
		AddProbe(f, { 0, 0, 0 }, 16, Constant(0, 10, 0));
		f.probes[0].numStyles = 2;
		f.styles.push_back({ DirectSun, Constant(1e6f, 0, 0) });
		assert(Validate(f));
		Query cached;
		assert(FindContributors(f, { 1, 0, 0 }, cached));
		auto sunWeights = Weights();
		sunWeights[DirectSun] = 0;
		Evaluate(f, cached, sunWeights.data(), out);
		Near(out.c[0][0], 0);
		Near(out.c[0][1], Constant(0, 10, 0).c[0][1]);
		sunWeights[DirectSun] = 1;
		Evaluate(f, cached, sunWeights.data(), out);
		Near(out.c[0][0], Constant(1e6f, 0, 0).c[0][0]);
		std::cout << "PASS: normalized interpolation, missing coverage and animated-lightstyle isolation\n";
	}

	void TestWall()
	{
		Field f = EmptyField();
		AddProbe(f, { -4, 0, 0 }, 32, Constant(1e6f, 0, 0));
		AddProbe(f, { 4, 0, 0 }, 32, Constant(0, 10, 0));
		for (Probe &probe : f.probes)
			for (unsigned y = 0; y < VisibilitySize; ++y)
				for (unsigned x = 0; x < VisibilitySize; ++x)
				{
					float distance = 131072;
					for (unsigned i = 0; i < 5; ++i)
					{
						const Point direction =
							OctDirection((x + (i == 4 ? 0.5f : 0.25f + 0.5f * (i & 1))) / VisibilitySize,
										 (y + (i == 4 ? 0.5f : 0.25f + 0.5f * (i >> 1))) / VisibilitySize);
						if (direction.x * probe.position.x < 0)
							distance = std::min(distance, -probe.position.x / direction.x);
					}
					f.visibility[probe.firstVisibility + y * VisibilitySize + x] = distance;
				}
		const auto weights = Weights();
		for (float x : { -3.0f, -1.0f, -0.1f, 0.1f, 1.0f, 3.0f })
		{
			SH out;
			assert(Sample(f, { x, 0, 0 }, weights.data(), out));
			if (x > 0)
			{
				Near(out.c[0][0], 0);
				assert(out.c[0][1] > 0);
			}
			else
			{
				assert(out.c[0][0] > 0);
				Near(out.c[0][1], 0);
			}
		}
		std::cout << "PASS: visibility rejects million-valued lighting across a thin plane\n";
		// Open a small doorway in the plane. Cross-room contributors are allowed
		// through the opening, but must still be rejected outside it.
		for (Probe &probe : f.probes)
			for (unsigned y = 0; y < VisibilitySize; ++y)
				for (unsigned x = 0; x < VisibilitySize; ++x)
				{
					float distance = 131072;
					for (unsigned i = 0; i < 5; ++i)
					{
						const Point d = OctDirection((x + (i == 4 ? 0.5f : 0.25f + 0.5f * (i & 1))) / VisibilitySize,
													 (y + (i == 4 ? 0.5f : 0.25f + 0.5f * (i >> 1))) / VisibilitySize);
						if (d.x * probe.position.x >= 0)
							continue;
						const float hit = -probe.position.x / d.x;
						if (std::fabs(d.y * hit) >= 1 || std::fabs(d.z * hit) >= 1)
							distance = std::min(distance, hit);
					}
					f.visibility[probe.firstVisibility + y * VisibilitySize + x] = distance;
				}
		SH throughDoor, behindWall;
		assert(Sample(f, { 4, 0, 0 }, weights.data(), throughDoor));
		assert(Sample(f, { 4, 4, 0 }, weights.data(), behindWall));
		assert(throughDoor.c[0][0] > 0);
		Near(behindWall.c[0][0], 0);
		std::cout << "PASS: doorway admits visible probes without disabling the adjacent wall\n";
	}

	void TestGrid()
	{
		const Bounds coverage = { { -256, -256, -256 }, { 256, 256, 256 } };
		const std::vector<Bounds> volumes = { coverage };
		const std::vector<Bounds> surfaces = { { { -256, -256, -1 }, { -192, 256, 1 } } };
		GridBuilder grid;
		grid.minStep = 8;
		grid.maxStep = 128;
		assert(grid.Build(coverage, volumes, surfaces));
		assert(grid.Find({ 1000, 0, 0 }) == UINT32_MAX);
		float finest = 1000, coarsest = 0;
		for (const Cell &c : grid.cells)
		{
			if (!c.active || c.divided)
				continue;
			finest = std::min(finest, c.edge * 0.5f);
			coarsest = std::max(coarsest, c.edge * 0.5f);
			const Point center = c.origin + Point{ c.edge, c.edge, c.edge } * 0.5f;
			for (int z = -1; z <= 1; ++z)
				for (int y = -1; y <= 1; ++y)
					for (int x = -1; x <= 1; ++x)
					{
						if (!(x || y || z))
							continue;
						const uint32_t neighbor =
							grid.Find(center + Point{ float(x), float(y), float(z) } * (c.edge * 0.5001f));
						if (neighbor != UINT32_MAX)
							assert(grid.cells[neighbor].edge <= c.edge * 2);
					}
		}
		assert(finest == 8 && coarsest > finest);
		const size_t count = grid.cells.size();
		assert(grid.Build(coverage, volumes, surfaces) && grid.cells.size() == count);
		const uint32_t coarse = grid.Find({ 192, 192, 192 });
		assert(coarse != UINT32_MAX && !grid.cells[coarse].divided);
		assert(grid.RefineCells({ coarse }) && grid.cells[coarse].divided);
		grid.limit = 8;
		assert(!grid.Build(coverage, volumes, surfaces));
		std::cout << "PASS: adaptive geometry refinement, 2:1 balancing, repeatability and explicit limits\n";
	}

	void TestProbeBudget()
	{
		const Bounds coverage = { { -256, -256, -256 }, { 256, 256, 256 } };
		const std::vector<Bounds> volumes = { coverage };
		const std::vector<Bounds> geometry = { { { -256, -256, -1 }, { -192, 256, 1 } } };
		GridBuilder unbounded;
		unbounded.minStep = 8;
		unbounded.maxStep = 128;
		assert(unbounded.Build(coverage, volumes, geometry) && unbounded.ProbeCount() > 512);
		GridBuilder bounded;
		bounded.minStep = 8;
		bounded.maxStep = 128;
		bounded.probeLimit = 512;
		assert(bounded.Build(coverage, volumes, geometry));
		assert(bounded.ProbeCount() <= 512 && bounded.deferredGeometry > 0);
		uint32_t count = 0;
		for (const Cell &cell : bounded.cells)
			if (cell.active && !cell.divided)
				count += cell.probeCount;
		assert(count == bounded.ProbeCount());

		GridBuilder grid;
		grid.minStep = 8;
		grid.maxStep = 128;
		const std::vector<Bounds> none;
		assert(grid.Build(coverage, volumes, none) && grid.ProbeCount() == 64);
		const uint32_t coarse = grid.Find({ -128, -128, -128 });
		assert(grid.RefineCells({ coarse }) && grid.ProbeCount() == 120);
		const uint32_t fine = grid.Find({ -64, -64, -64 });
		const auto before = grid.cells;
		const uint32_t beforeCount = grid.ProbeCount();
		const auto unchanged = [&]()
		{
			assert(grid.cells.size() == before.size() && grid.ProbeCount() == beforeCount && !grid.exhausted);
			for (size_t i = 0; i < before.size(); ++i)
			{
				const Cell &a = before[i], &b = grid.cells[i];
				assert(a.children == b.children && a.divided == b.divided && a.active == b.active && a.edge == b.edge &&
					   a.depth == b.depth && a.probeCount == b.probeCount);
			}
		};
		// The requested split alone fits (+56), but mandatory balancing does not.
		grid.probeLimit = beforeCount + 56;
		assert(!grid.RefineCells({ fine }) && grid.failure == GridFailure::ProbeBudget);
		unchanged();
		// A structural limit during balancing must also roll back the entire edit.
		grid.probeLimit = MaxProbes;
		grid.limit = uint32_t(before.size() + 8);
		assert(!grid.RefineCells({ fine }) && grid.failure == GridFailure::NodeLimit);
		unchanged();
		grid.limit = MaxNodes;
		assert(grid.RefineCells({ fine }) && grid.ProbeCount() > beforeCount + 56);
		for (const Cell &cell : grid.cells)
		{
			if (!cell.active || cell.divided)
				continue;
			const Point center = cell.origin + Point{ cell.edge, cell.edge, cell.edge } * 0.5f;
			for (int z = -1; z <= 1; ++z)
				for (int y = -1; y <= 1; ++y)
					for (int x = -1; x <= 1; ++x)
					{
						const uint32_t neighbor =
							grid.Find(center + Point{ float(x), float(y), float(z) } * (cell.edge * 0.5001f));
						if (neighbor != UINT32_MAX)
							assert(grid.cells[neighbor].edge <= 2 * cell.edge);
					}
		}
		GridBuilder sparse;
		sparse.probeLimit = 8;
		sparse.probeCounter = [](const Cell &) -> uint32_t { return 1; };
		assert(sparse.Build(coverage, volumes, none) && sparse.ProbeCount() == 8);
		GridBuilder insufficient;
		insufficient.probeLimit = 63;
		assert(!insufficient.Build(coverage, volumes, none));
		assert(insufficient.failure == GridFailure::ProbeBudget && insufficient.ProbeCount() == 64);
		GridBuilder priority;
		priority.minStep = 8;
		priority.maxStep = 128;
		priority.probeLimit = 120;
		assert(priority.Build(coverage, volumes, none));
		const uint32_t first = priority.Find({ -128, -128, -128 });
		const uint32_t second = priority.Find({ 128, 128, 128 });
		assert(priority.RefineWithinBudget({ first, second }) == 1);
		assert(priority.cells[first].divided && !priority.cells[second].divided && priority.ProbeCount() == 120);
		const size_t fullSize = priority.cells.size();
		assert(priority.RefineWithinBudget({ second }) == 0 && priority.cells.size() == fullSize &&
			   priority.ProbeCount() == 120);
		std::cout
			<< "PASS: probe budgeting (" << unbounded.ProbeCount() << " unrestricted, " << bounded.ProbeCount()
			<< "/512 bounded), placement counts, atomic balancing rollback, priorities and coarse-grid diagnostics\n";
	}

	void EmitSynthetic(const GridBuilder &grid, uint32_t index, Field &f)
	{
		const Cell &cell = grid.cells[index];
		if (!cell.active)
			return;
		const uint32_t firstNode = uint32_t(f.nodes.size());
		Node node;
		node.first = uint32_t(f.probes.size());
		f.nodes.push_back(node);
		if (cell.divided)
		{
			for (unsigned i = 0; i < 8; ++i)
			{
				const size_t childNode = f.nodes.size();
				EmitSynthetic(grid, cell.children[i], f);
				if (childNode == f.nodes.size())
					continue;
				if (childNode == firstNode + 1)
					node.bounds = f.nodes[childNode].bounds;
				else
					node.bounds.Include(f.nodes[childNode].bounds);
			}
		}
		else
		{
			for (unsigned i = 0; i < 8; ++i)
			{
				Probe p;
				p.position = cell.origin + Point{ 0.25f + 0.5f * (i & 1), 0.25f + 0.5f * ((i >> 1) & 1),
												  0.25f + 0.5f * ((i >> 2) & 1) } *
											   cell.edge;
				p.radius = cell.edge * 0.875f;
				p.firstStyle = uint32_t(f.styles.size());
				p.numStyles = 1;
				p.firstVisibility = uint32_t(f.visibility.size());
				f.visibility.resize(f.visibility.size() + VisibilityTexels, 131072);
				f.styles.push_back({ 0, Constant(100000 + p.position.x * 10, 10, 20) });
				f.probes.push_back(p);
				++node.count;
				const Point r = { p.radius, p.radius, p.radius };
				if (!i)
					node.bounds = { p.position - r, p.position + r };
				else
					node.bounds.Include({ p.position - r, p.position + r });
			}
		}
		node.escape = uint32_t(f.nodes.size());
		f.nodes[firstNode] = node;
	}

	void TestSpatialQueries()
	{
		Field f = EmptyField();
		f.nodes.clear();
		f.coverage = { { -256, -256, -256 }, { 256, 256, 256 } };
		f.minStep = 8;
		f.maxStep = 128;
		GridBuilder grid;
		grid.minStep = 8;
		grid.maxStep = 128;
		const std::vector<Bounds> volumes = { f.coverage };
		const std::vector<Bounds> geometry = { { { -256, -256, -1 }, { -192, 256, 1 } } };
		assert(grid.Build(f.coverage, volumes, geometry));
		EmitSynthetic(grid, 0, f);
		assert(Validate(f));
		const auto weights = Weights();
		std::mt19937 rng(12345);
		std::uniform_real_distribution<float> coordinate(-255, 255);
		Query query;
		uint64_t visited = 0;
		for (unsigned trial = 0; trial < 300; ++trial)
		{
			const Point point = { coordinate(rng), coordinate(rng), coordinate(rng) };
			SampleStats stats;
			assert(FindContributors(f, point, query, &stats));
			visited += stats.nodes;
			SH actual;
			Evaluate(f, query, weights.data(), actual);
			SH expected;
			float total = 0;
			unsigned count = 0;
			for (unsigned i = 0; i < f.probes.size(); ++i)
			{
				const Probe &p = f.probes[i];
				const Point delta = point - p.position;
				const float q = Dot(delta, delta) / (p.radius * p.radius);
				if (q >= 1)
					continue;
				const float density = f.minStep / p.radius;
				const float weight = (1 - q) * (1 - q) * Visibility(f, p, point) * density * density * density;
				if (weight <= 0)
					continue;
				++count;
				total += weight;
				expected.Add(f.styles[p.firstStyle].sh, weight);
			}
			assert(count == query.contributors.size());
			for (unsigned c = 0; c < 3; ++c)
				Near(actual.c[0][c], expected.c[0][c] / total, 0.0001f);
			if (trial < 30)
			{
				const auto nearest = Nearest(f, point);
				std::vector<std::pair<float, unsigned>> distances;
				for (unsigned i = 0; i < f.probes.size(); ++i)
				{
					const Point d = f.probes[i].position - point;
					distances.push_back({ Dot(d, d), i });
				}
				std::sort(distances.begin(), distances.end());
				assert(nearest.count == 8);
				for (unsigned i = 0; i < 8; ++i)
					assert(nearest.probes[i].probe == distances[i].second);
			}
		}
		assert(visited < uint64_t(f.nodes.size()) * 300 / 2);
		assert(Nearest(f, { 4096, 4096, 4096 }).count == 8);
		// Crossing every brick boundary must not abruptly replace a nearest-k set.
		for (const Cell &cell : grid.cells)
		{
			if (!cell.active || cell.divided)
				continue;
			const Point p = cell.origin + Point{ cell.edge, cell.edge * 0.5f, cell.edge * 0.5f };
			SH left, right;
			if (!Sample(f, p - Point{ 0.001f, 0, 0 }, weights.data(), left) ||
				!Sample(f, p + Point{ 0.001f, 0, 0 }, weights.data(), right))
				continue;
			assert(std::fabs(left.c[0][0] - right.c[0][0]) < 2.0f);
		}
		std::cout << "PASS: " << f.probes.size()
				  << " adaptive probes, accelerated/brute-force parity, smooth LOD boundaries; mean visited nodes "
				  << visited / 300 << "/" << f.nodes.size() << "\n";
	}
}

int main()
{
	TestSH();
	TestFormat();
	TestInterpolation();
	TestWall();
	TestGrid();
	TestProbeBudget();
	TestSpatialQueries();
}
