// Standalone tests: cl /std:c++17 /EHsc tests\photometry_test.cpp /Fe:photometry_test.exe
#ifdef NDEBUG
#error Build photometry tests with assertions enabled.
#endif
#include "../utils/pxrad/photometry.h"
#include <cassert>

using namespace Photometry;

int main()
{
	Color color;
	assert(ParseIlluminance("255 255 255 100000", color) == LightInput::Colored);
	for (float channel : color)
		assert(channel == 100000.0f);
	assert(ParseIlluminance("100000", color) == LightInput::White);
	assert(Luminance(color) == 100000.0);
	assert(ParseIlluminance("  160 190 255 15000\n", color) == LightInput::Colored);
	assert(std::fabs(Luminance(color) - 15000.0) < 0.01);
	assert(color[2] > color[1] && color[1] > color[0]);
	for (const char *input : { "255 245 230 100000", "255 0 0 100000", "0 0 255 100000" })
	{
		assert(ParseIlluminance(input, color) == LightInput::Colored);
		assert(std::fabs(Luminance(color) - 100000.0) < 0.02);
	}
	assert(std::fabs(SrgbToLinear(0.5) - 0.21404114048223255) < 1e-12);
	assert(SrgbToLinear(0.0) == 0.0 && SrgbToLinear(1.0) == 1.0);
	assert(std::fabs(SrgbToLinear(0.02) - 0.02 / 12.92) < 1e-12);
	assert(ParseIlluminance("0 0 0 0", color) == LightInput::Colored);
	assert(color == Color({ 0, 0, 0 }));
	for (const char *input :
		 { "", "255 255 255", "255 255 255 -1", "-1", "nan", "inf", "256 255 255 100", "-1 255 255 100", "0 0 0 100",
		   "100 lux", "100junk", "255 255 255 100 junk", "255 255 255 100 200", "1e999", "255 255 255 nan" })
	{
		assert(ParseIlluminance(input, color) == LightInput::Invalid);
		assert(color == Color({ 0, 0, 0 }));
	}
	assert(ParseIlluminance(nullptr, color) == LightInput::Invalid);
	color = { 0.25f, 0.5f, 1.0f };
	assert(IlluminanceFromLinearColor(color, 100000.0, color));
	assert(std::fabs(Luminance(color) - 100000.0) < 0.01);
	assert(!IlluminanceFromLinearColor({ 1, -1, 1 }, 100, color));
	assert(!IlluminanceFromLinearColor({ 1, 1, 1 }, 1e100, color));
}
