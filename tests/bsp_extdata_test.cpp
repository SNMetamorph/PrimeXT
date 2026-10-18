// Standalone format tests (no engine, OpenGL or vcpkg dependencies).
// Run in a developer prompt:
//   cl /std:c++17 /EHsc tests\bsp_extdata_test.cpp /Fe:bsp_extdata_test.exe
//   bsp_extdata_test.exe
#include "../common/bsp_extdata.h"
#include <cassert>
#include <cmath>
#include <limits>

using namespace BspExtData;

static void TestBinary16()
{
	assert(EncodeLight(0.0f) == 0);
	assert(EncodeLight(-1.0f) == 0);
	assert(EncodeLight(1.0f) == 0x3c00);
	assert(EncodeLight(2.0f) == 0x4000);
	assert(EncodeLight(65504.0f) == 0x7bff);
	assert(EncodeLight(100000.0f) == 0x7bff);
	assert(EncodeLight(std::numeric_limits<float>::infinity()) == 0x7bff);
	assert(EncodeLight(std::numeric_limits<float>::quiet_NaN()) == 0);
	assert(EncodeLight(std::ldexp(1.0f, -24)) == 1);
	assert(EncodeLight(std::ldexp(1.0f, -25)) == 0); // tie to even
	assert(EncodeLight(std::ldexp(3.0f, -25)) == 2);
	assert(EncodeLight(1.0f + std::ldexp(1.0f, -11)) == 0x3c00);
	assert(EncodeLight(1.0f + std::ldexp(3.0f, -11)) == 0x3c02);
	assert(!IsValidLight(0x7c00));
	assert(!IsValidLight(0x8000));
	// Exhaust all nonnegative finite half values using an independent decoder.
	for (unsigned h = 0; h <= 0x7bff; ++h)
	{
		const int exponent = (h >> 10) & 31;
		const int mantissa = h & 1023;
		const float value = exponent ? std::ldexp(float(1024 + mantissa), exponent - 25)
			: std::ldexp(float(mantissa), -24);
		assert(EncodeLight(value) == h);
	}
}

static void TestContainer()
{
	const uint8_t payload[] = {1, 2, 3}; // deliberately unaligned length
	std::vector<ChunkView> input = {{FourCC('T', 'E', 'S', 'T'), 7, 42, payload, sizeof(payload)}};
	std::vector<uint8_t> bytes;
	assert(Serialize(input, bytes));
	assert(bytes.size() == 52);
	assert(std::memcmp(bytes.data(), "PXED", 4) == 0);
	assert(bytes.back() == 0);
	std::vector<ChunkView> parsed;
	assert(Parse(bytes.data(), bytes.size(), parsed));
	assert(parsed.size() == 1 && parsed[0].version == 7 && parsed[0].flags == 42);
	std::vector<uint8_t> rewritten;
	assert(Serialize(parsed, rewritten));
	assert(bytes == rewritten); // unknown chunk is losslessly preserved
	for (size_t length = 0; length < 51; ++length)
		assert(!Parse(bytes.data(), length, parsed));
	Write32(bytes.data() + HeaderSize + 8, HeaderSize); // overlaps directory
	assert(!Parse(bytes.data(), bytes.size(), parsed));
	Write32(bytes.data() + HeaderSize + 8, UINT32_MAX - 3);
	assert(!Parse(bytes.data(), bytes.size(), parsed));
	Write32(bytes.data() + 20, UINT32_MAX); // huge directory
	assert(!Parse(bytes.data(), bytes.size(), parsed));
}

static std::vector<uint8_t> MakeHdr()
{
	// One face, two styles, one luxel each. HDR exceeds one in both styles.
	std::vector<uint8_t> bytes(HdrHeaderSize + HdrFaceSize + 12, 0);
	Write32(bytes.data(), FormatRGB16F);
	Write32(bytes.data() + 4, 1);
	Write32(bytes.data() + 8, HdrHeaderSize);
	Write32(bytes.data() + 12, HdrFaceSize);
	Write32(bytes.data() + 16, HdrHeaderSize + HdrFaceSize);
	Write32(bytes.data() + 20, 2);
	uint8_t *face = bytes.data() + HdrHeaderSize;
	Write32(face + 4, 1);
	Write32(face + 8, 1);
	face[16] = 0;
	face[17] = 32;
	face[18] = face[19] = 255;
	for (size_t i = 0; i < 6; ++i)
		Write16(bytes.data() + HdrHeaderSize + HdrFaceSize + 2 * i, EncodeLight(float(i + 1)));
	return bytes;
}

static void TestHdr()
{
	auto bytes = MakeHdr();
	ChunkView chunk = {HdrLightmaps, HdrVersion, 0, bytes.data(), bytes.size()};
	HdrView view;
	assert(ParseHdr(chunk, view));
	assert(view.faceCount == 1 && view.sampleCount == 2);
	assert(view.Face(0).styles[1] == 32);
	for (size_t length = 0; length < bytes.size(); ++length)
	{
		chunk.size = length;
		assert(!ParseHdr(chunk, view));
	}
	chunk.size = bytes.size();
	Write16(bytes.data() + bytes.size() - 2, 0x7c00); // infinity
	assert(!ParseHdr(chunk, view));
	Write16(bytes.data() + bytes.size() - 2, EncodeLight(6));
	Write32(bytes.data() + HdrHeaderSize + 4, UINT32_MAX);
	Write32(bytes.data() + HdrHeaderSize + 8, UINT32_MAX);
	assert(!ParseHdr(chunk, view)); // overflowing dimensions
}

int main()
{
	TestBinary16();
	TestContainer();
	TestHdr();
}
