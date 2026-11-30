/*
 * Keep independent lines/triangles intact across streaming VBO uploads.
 * Copyright (C) 2026 PrimeXT contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once
#include <algorithm>
#include <cstddef>

namespace DebugDraw
{
	inline size_t BatchVertexCount(size_t remaining, size_t capacity, size_t verticesPerPrimitive)
	{
		const size_t count = std::min(remaining, capacity);
		return count - count % verticesPerPrimitive;
	}
}
