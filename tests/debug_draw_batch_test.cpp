// Standalone: cl /std:c++17 /EHsc /W4 tests\debug_draw_batch_test.cpp
#include "../client/render/gl_debug_batch.h"
#include <cassert>
#include <iostream>

namespace
{
	void CheckBatches(size_t vertices, size_t capacity, size_t primitiveSize)
	{
		size_t offset = 0;
		while (offset < vertices)
		{
			const size_t count = DebugDraw::BatchVertexCount(vertices - offset, capacity, primitiveSize);
			assert(count > 0 && count <= capacity && count <= vertices - offset);
			assert(offset % primitiveSize == 0 && count % primitiveSize == 0);
			for (size_t first = offset; first < offset + count; first += primitiveSize)
				for (size_t j = 1; j < primitiveSize; ++j)
					assert(first / primitiveSize == (first + j) / primitiveSize);
			offset += count;
		}
		assert(offset == vertices);
	}
}

int main()
{
	constexpr size_t capacity = 64 * 1024;
	// A box contributes 6 faces * 2 triangles * 3 vertices. The bug becomes
	// visible after 1820 boxes, when a 65536-vertex batch cuts a triangle.
	assert(capacity % 3 == 1);
	assert(DebugDraw::BatchVertexCount(1821 * 36, capacity, 3) == 65535);
	for (size_t boxes : { size_t(1), size_t(1820), size_t(1821), size_t(4096), size_t(32768) })
		CheckBatches(boxes * 36, capacity, 3);
	for (size_t vertices : { size_t(2), capacity, capacity + 2, capacity * 3 })
		CheckBatches(vertices, capacity, 2);
	CheckBatches(3 * 100, 7, 3);
	CheckBatches(2 * 100, 7, 2);
	assert(DebugDraw::BatchVertexCount(0, capacity, 3) == 0);
	assert(DebugDraw::BatchVertexCount(2, capacity, 3) == 0);
	std::cout << "PASS: triangle/line streaming preserves primitive boundaries, including 32768 probe boxes\n";
}
