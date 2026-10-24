/* Compiler-side adaptive brick layout. Runtime consumes only its flat output. */
#pragma once
#include "hdr_probe_field.h"

namespace HdrProbes
{
struct Cell
{
	Point origin;
	float edge = 0;
	unsigned depth = 0;
	std::array<uint32_t, 8> children = {};
	bool divided = false, active = true;
};

class GridBuilder
{
public:
	std::vector<Cell> cells;
	float minStep = 32, maxStep = 128;
	uint32_t limit = MaxNodes;
	bool exhausted = false;

	bool Build(const Bounds &coverage, const std::vector<Bounds> &volumes, const std::vector<Bounds> &geometry)
	{
		cells.clear(); exhausted = false;
		if (!ValidBounds(coverage) || !std::isfinite(minStep) || !std::isfinite(maxStep)
			|| minStep < 1 || maxStep < minStep || maxStep > 65536) return false;
		m_volumes = &volumes; m_geometry = &geometry;
		float edge = minStep * 2;
		const Point size = coverage.maxs - coverage.mins;
		while (edge < std::max(size.x,std::max(size.y,size.z))) edge *= 2;
		cells.push_back({coverage.mins,edge});
		Refine(0);
		if (exhausted) return false;
		return Balance();
	}

	// Compiler can request additional refinement after measuring lighting
	// interpolation error. Geometry-only construction is not the final layout.
	bool RefineCells(const std::vector<uint32_t> &indices)
	{
		for (uint32_t i : indices)
		{
			if (i >= cells.size() || cells[i].divided || cells[i].edge * 0.5f <= minStep) continue;
			if (!Divide(i)) return false;
		}
		return Balance();
	}

	bool Balance()
	{
		// Every fine leaf tests neighbors at faces, edges and corners. If a
		// neighbor is too coarse, divide it, then repeat until 2:1 balanced.
		bool changed;
		do
		{
			changed = false;
			const size_t count = cells.size();
			for (uint32_t i = 0; i < count; ++i)
			{
				const Cell c = cells[i];
				if (!c.active || c.divided) continue;
				const Point center = c.origin + Point{c.edge,c.edge,c.edge} * 0.5f;
				for (int z = -1; z <= 1; ++z) for (int y = -1; y <= 1; ++y) for (int x = -1; x <= 1; ++x)
				{
					if (!(x || y || z)) continue;
					const Point p = center + Point{float(x),float(y),float(z)} * (c.edge * 0.5001f);
					const uint32_t neighbor = Find(p);
					if (neighbor == UINT32_MAX || cells[neighbor].edge <= c.edge * 2) continue;
					if (!Divide(neighbor)) return false;
					changed = true;
				}
			}
		} while (changed);
		return !exhausted;
	}

	uint32_t Find(Point p) const
	{
		if (cells.empty()) return UINT32_MAX;
		const Cell &root = cells[0];
		if (!Bounds{root.origin,root.origin + Point{root.edge,root.edge,root.edge}}.Contains(p)) return UINT32_MAX;
		uint32_t i = 0;
		while (cells[i].divided)
		{
			const Cell &c = cells[i];
			const Point mid = c.origin + Point{c.edge,c.edge,c.edge} * 0.5f;
			const unsigned child = (p.x >= mid.x ? 1u : 0u) | (p.y >= mid.y ? 2u : 0u) | (p.z >= mid.z ? 4u : 0u);
			i = c.children[child];
		}
		return cells[i].active ? i : UINT32_MAX;
	}

private:
	const std::vector<Bounds> *m_volumes = nullptr, *m_geometry = nullptr;
	bool Overlap(const Bounds &box, const std::vector<Bounds> &list) const
	{
		for (const Bounds &b : list) if (b.Overlaps(box)) return true;
		return false;
	}
	bool Divide(uint32_t index)
	{
		const Cell original = cells[index];
		if (original.depth + 1 >= MaxDepth || cells.size() + 8 > limit)
		{
			exhausted = true;
			return false;
		}
		cells[index].divided = true;
		for (unsigned child = 0; child < 8; ++child)
		{
			const float edge = original.edge * 0.5f;
			const Point origin = original.origin + Point{float(child&1),float((child>>1)&1),float((child>>2)&1)} * edge;
			const Bounds box = {origin,origin + Point{edge,edge,edge}};
			cells[index].children[child] = uint32_t(cells.size());
			Cell cell;
			cell.origin = origin; cell.edge = edge; cell.depth = original.depth+1;
			cell.active = Overlap(box,*m_volumes);
			cells.push_back(cell);
		}
		return true;
	}
	void Refine(uint32_t index)
	{
		const Cell cell = cells[index];
		const Bounds box = {cell.origin,cell.origin + Point{cell.edge,cell.edge,cell.edge}};
		if (!Overlap(box,*m_volumes)) { cells[index].active = false; return; }
		const float step = cell.edge * 0.5f;
		const Point margin = {step*0.25f,step*0.25f,step*0.25f};
		const bool nearGeometry = Overlap({box.mins-margin,box.maxs+margin},*m_geometry);
		if (step <= maxStep && (!nearGeometry || step <= minStep)) return;
		if (!Divide(index)) return;
		const auto children = cells[index].children;
		for (uint32_t child : children) { if (exhausted) return; Refine(child); }
	}
};
}
