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
		uint32_t probeCount = 8; // valid placements in this leaf, not a subtree count
	};

	enum class GridFailure
	{
		None,
		InvalidSettings,
		NodeLimit,
		ProbeBudget
	};

	class GridBuilder
	{
	  public:
		std::vector<Cell> cells;
		float minStep = 32, maxStep = 128;
		uint32_t limit = MaxNodes;
		uint32_t probeLimit = MaxProbes;
		uint32_t (*probeCounter)(const Cell &) = nullptr;
		bool exhausted = false;
		GridFailure failure = GridFailure::None;
		uint32_t deferredGeometry = 0;

		uint32_t ProbeCount() const
		{
			return m_probeCount;
		}

		bool Build(const Bounds &coverage, const std::vector<Bounds> &volumes, const std::vector<Bounds> &geometry)
		{
			cells.clear();
			exhausted = false;
			failure = GridFailure::None;
			deferredGeometry = 0;
			m_probeCount = 0;
			if (!ValidBounds(coverage) || !std::isfinite(minStep) || !std::isfinite(maxStep) || minStep < 1 ||
				maxStep < minStep || maxStep > 65536 || probeLimit == 0 || limit == 0)
			{
				failure = GridFailure::InvalidSettings;
				return false;
			}
			m_volumes = &volumes;
			float edge = minStep * 2;
			const Point size = coverage.maxs - coverage.mins;
			while (edge < std::max(size.x, std::max(size.y, size.z)))
				edge *= 2;
			cells.push_back({ coverage.mins, edge });
			cells[0].active = Overlap({ coverage.mins, coverage.mins + Point{ edge, edge, edge } }, volumes);
			cells[0].probeCount = Count(cells[0]);
			m_probeCount = cells[0].probeCount;
			// Establish coverage at maxStep BEFORE spending budget near geometry.
			// Otherwise early high-detail cells can starve mandatory coarse cells.
			Refine(0);
			if (exhausted)
				return false;
			if (!Balance())
				return false;
			if (m_probeCount > probeLimit)
			{
				failure = GridFailure::ProbeBudget;
				return false;
			}
			for (;;)
			{
				std::vector<uint32_t> refine;
				for (uint32_t i = 0; i < cells.size(); ++i)
				{
					const Cell &c = cells[i];
					if (!c.active || c.divided || c.edge * 0.5f <= minStep)
						continue;
					const Point margin = { c.edge * 0.125f, c.edge * 0.125f, c.edge * 0.125f };
					const Bounds box = { c.origin - margin, c.origin + Point{ c.edge, c.edge, c.edge } + margin };
					if (Overlap(box, geometry))
						refine.push_back(i);
				}
				if (refine.empty())
					break;
				const uint32_t accepted = RefineWithinBudget(refine);
				if (!accepted)
				{
					deferredGeometry = uint32_t(refine.size());
					break;
				}
			}
			failure = GridFailure::None;
			return true;
		}

		// Compiler can request additional refinement after measuring lighting
		// interpolation error. Geometry-only construction is not the final layout.
		bool RefineCells(const std::vector<uint32_t> &indices)
		{
			return RefineRange(indices, 0, indices.size());
		}

		// Candidate order expresses priority. Try batches first, then subdivide
		// rejected batches. Every transaction includes ALL 2:1 balancing costs.
		uint32_t RefineWithinBudget(const std::vector<uint32_t> &indices)
		{
			std::vector<uint32_t> eligible;
			for (uint32_t i : indices)
				if (i < cells.size() && cells[i].active && !cells[i].divided && cells[i].edge * 0.5f > minStep)
					eligible.push_back(i);
			ApplyRange(eligible, 0, eligible.size());
			uint32_t accepted = 0;
			for (uint32_t i : eligible)
				if (cells[i].divided)
					++accepted;
			return accepted;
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
					if (!c.active || c.divided)
						continue;
					const Point center = c.origin + Point{ c.edge, c.edge, c.edge } * 0.5f;
					for (int z = -1; z <= 1; ++z)
						for (int y = -1; y <= 1; ++y)
							for (int x = -1; x <= 1; ++x)
							{
								if (!(x || y || z))
									continue;
								const Point p = center + Point{ float(x), float(y), float(z) } * (c.edge * 0.5001f);
								const uint32_t neighbor = Find(p);
								if (neighbor == UINT32_MAX || cells[neighbor].edge <= c.edge * 2)
									continue;
								if (!Divide(neighbor))
									return false;
								changed = true;
							}
				}
			} while (changed);
			return !exhausted;
		}

		uint32_t Find(Point p) const
		{
			if (cells.empty())
				return UINT32_MAX;
			const Cell &root = cells[0];
			if (!Bounds{ root.origin, root.origin + Point{ root.edge, root.edge, root.edge } }.Contains(p))
				return UINT32_MAX;
			uint32_t i = 0;
			while (cells[i].divided)
			{
				const Cell &c = cells[i];
				const Point mid = c.origin + Point{ c.edge, c.edge, c.edge } * 0.5f;
				const unsigned child = (p.x >= mid.x ? 1u : 0u) | (p.y >= mid.y ? 2u : 0u) | (p.z >= mid.z ? 4u : 0u);
				i = c.children[child];
			}
			return cells[i].active ? i : UINT32_MAX;
		}

	  private:
		const std::vector<Bounds> *m_volumes = nullptr;
		uint32_t m_probeCount = 0;
		bool m_transaction = false;
		size_t m_originalSize = 0;
		std::vector<std::pair<uint32_t, Cell>> m_changes;

		uint32_t Count(const Cell &cell) const
		{
			return cell.active ? (probeCounter ? probeCounter(cell) : 8u) : 0u;
		}

		bool RefineRange(const std::vector<uint32_t> &indices, size_t begin, size_t end)
		{
			failure = GridFailure::None;
			const uint32_t originalProbes = m_probeCount;
			const bool originalExhausted = exhausted;
			m_originalSize = cells.size();
			m_changes.clear();
			m_transaction = true;
			bool success = true;
			for (size_t j = begin; j < end; ++j)
			{
				const uint32_t i = indices[j];
				if (i >= cells.size() || !cells[i].active || cells[i].divided || cells[i].edge * 0.5f <= minStep)
					continue;
				if (!Divide(i))
				{
					success = false;
					break;
				}
			}
			if (success)
				success = Balance();
			m_transaction = false;
			if (!success)
			{
				cells.resize(m_originalSize);
				for (auto it = m_changes.rbegin(); it != m_changes.rend(); ++it)
					cells[it->first] = it->second;
				m_probeCount = originalProbes;
				exhausted = originalExhausted;
			}
			m_changes.clear();
			return success;
		}
		void ApplyRange(const std::vector<uint32_t> &indices, size_t begin, size_t end)
		{
			if (begin == end || RefineRange(indices, begin, end))
				return;
			if (end - begin == 1)
				return;
			const size_t middle = begin + (end - begin) / 2;
			ApplyRange(indices, begin, middle);
			ApplyRange(indices, middle, end);
		}
		bool Overlap(const Bounds &box, const std::vector<Bounds> &list) const
		{
			for (const Bounds &b : list)
				if (b.Overlaps(box))
					return true;
			return false;
		}
		bool Divide(uint32_t index)
		{
			const Cell original = cells[index];
			if (original.depth + 1 >= MaxDepth || cells.size() + 8 > limit)
			{
				exhausted = true;
				failure = GridFailure::NodeLimit;
				return false;
			}
			if (m_transaction && index < m_originalSize)
				m_changes.push_back({ index, original });
			cells[index].divided = true;
			m_probeCount -= original.probeCount;
			for (unsigned child = 0; child < 8; ++child)
			{
				const float edge = original.edge * 0.5f;
				const Point origin = original.origin +
									 Point{ float(child & 1), float((child >> 1) & 1), float((child >> 2) & 1) } * edge;
				const Bounds box = { origin, origin + Point{ edge, edge, edge } };
				cells[index].children[child] = uint32_t(cells.size());
				Cell cell;
				cell.origin = origin;
				cell.edge = edge;
				cell.depth = original.depth + 1;
				cell.active = Overlap(box, *m_volumes);
				cell.probeCount = Count(cell);
				m_probeCount += cell.probeCount;
				cells.push_back(cell);
			}
			if (m_transaction && m_probeCount > probeLimit)
			{
				failure = GridFailure::ProbeBudget;
				return false;
			}
			return true;
		}
		void Refine(uint32_t index)
		{
			const Cell cell = cells[index];
			const Bounds box = { cell.origin, cell.origin + Point{ cell.edge, cell.edge, cell.edge } };
			if (!Overlap(box, *m_volumes))
				return;
			const float step = cell.edge * 0.5f;
			if (step <= maxStep)
				return;
			if (!Divide(index))
				return;
			const auto children = cells[index].children;
			for (uint32_t child : children)
			{
				if (exhausted)
					return;
				Refine(child);
			}
		}
	};
}
