// Standalone header regression; no map compiler or engine linkage required.
// cl /std:c++17 /EHsc /W4 /we4005 /Icommon /Ipublic tests\utils_mathlib_header_test.cpp
#include "../utils/common/cmdlib.h"
#include "../utils/common/mathlib.h"
#include <cassert>
#include <iostream>
#include <type_traits>

static_assert(std::is_array<vec3_t>::value, "Utility vec3_t must be tested as an array, not a renderer Vector");

int main()
{
	const vec3_t direction = { 3, 0, 4 };
	const vec3_t normal = { 0, 1, 0 };
	vec3_t hdrDirection;
	VectorCopy(direction, hdrDirection);
	if (VectorIsNull(hdrDirection))
		VectorCopy(normal, hdrDirection);
	VectorNormalize(hdrDirection);
	assert(fabs(hdrDirection[0] - 0.6) < 0.00001 && fabs(hdrDirection[2] - 0.8) < 0.00001);
	assert(direction[0] == 3 && direction[2] == 4);
	VectorClear(hdrDirection);
	if (VectorIsNull(hdrDirection))
		VectorCopy(normal, hdrDirection);
	VectorNormalize(hdrDirection);
	assert(hdrDirection[0] == 0 && hdrDirection[1] == 1 && hdrDirection[2] == 0);
	static_assert(ARRAYSIZE(direction) == 3, "Utility ARRAYSIZE must retain its original meaning");
	std::cout << "PASS: utility array-vector copy/fallback/normalization and ARRAYSIZE with WinSDK headers\n";
}
