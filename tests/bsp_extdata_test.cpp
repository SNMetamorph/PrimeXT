// Standalone format tests (no engine, OpenGL or vcpkg dependencies).
// Run in a developer prompt:
//   cl /std:c++17 /EHsc tests\bsp_extdata_test.cpp /Fe:bsp_extdata_test.exe
//   bsp_extdata_test.exe
#ifdef NDEBUG
#error Build format tests with assertions enabled.
#endif
#include "../common/bsp_extdata.h"
#include <cassert>
#include <cmath>
#include <limits>

using namespace BspExtData;

static float DecodeHalf(uint16_t h)
{
	const int exponent = (h >> 10) & 31;
	const int mantissa = h & 1023;
	return exponent ? std::ldexp(float(1024 + mantissa), exponent - 25) : std::ldexp(float(mantissa), -24);
}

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
		assert(EncodeLight(DecodeHalf(uint16_t(h))) == h);
	}
}

static void TestContainer()
{
	const uint8_t payload[] = { 1, 2, 3 }; // deliberately unaligned length
	std::vector<ChunkView> input = { { FourCC('T', 'E', 'S', 'T'), 7, 42, payload, sizeof(payload) } };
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
	assert(bytes == rewritten);		  // unknown chunk is losslessly preserved
	assert(Serialize(parsed, bytes)); // also safe when the output owns the views
	assert(bytes == rewritten);
	for (size_t length = 0; length < 51; ++length)
		assert(!Parse(bytes.data(), length, parsed));
	Write32(bytes.data() + HeaderSize + 8, HeaderSize); // overlaps directory
	assert(!Parse(bytes.data(), bytes.size(), parsed));
	Write32(bytes.data() + HeaderSize + 8, UINT32_MAX - 3);
	assert(!Parse(bytes.data(), bytes.size(), parsed));
	Write32(bytes.data() + 20, UINT32_MAX); // huge directory
	assert(!Parse(bytes.data(), bytes.size(), parsed));
	assert(!Parse(nullptr, size_t(INT32_MAX) + 1, parsed));
	assert(!Parse(nullptr, HeaderSize, parsed));
	input[0].size = size_t(INT32_MAX) + 1;
	assert(!Serialize(input, rewritten));
	input[0].size = 1;
	input[0].data = nullptr;
	assert(!Serialize(input, rewritten));
}

static std::vector<uint8_t> MakeHdr(uint32_t version = HdrVersion)
{
	// One face, two styles, one luxel each. HDR exceeds one in both styles.
	const uint32_t headerSize = version == HdrLegacyVersion ? HdrLegacyHeaderSize : HdrHeaderSize;
	const float storageScale = version == HdrLegacyVersion ? 1.0f : HdrStorageScale;
	std::vector<uint8_t> bytes(headerSize + HdrFaceSize + 12, 0);
	Write32(bytes.data(), FormatRGB16F);
	Write32(bytes.data() + 4, 1);
	Write32(bytes.data() + 8, headerSize);
	Write32(bytes.data() + 12, HdrFaceSize);
	Write32(bytes.data() + 16, headerSize + HdrFaceSize);
	Write32(bytes.data() + 20, 2);
	if (version == HdrVersion)
		WriteFloat(bytes.data() + HdrLegacyHeaderSize, HdrDecodeScale);
	uint8_t *face = bytes.data() + headerSize;
	Write32(face + 4, 1);
	Write32(face + 8, 1);
	face[16] = 0;
	face[17] = 32;
	face[18] = face[19] = 255;
	for (size_t i = 0; i < 6; ++i)
		Write16(bytes.data() + headerSize + HdrFaceSize + 2 * i, EncodeLight(float(i + 1) * storageScale));
	return bytes;
}

static void TestHdr()
{
	auto bytes = MakeHdr();
	ChunkView chunk = { HdrLightmaps, HdrVersion, 0, bytes.data(), bytes.size() };
	HdrView view;
	assert(ParseHdr(chunk, view));
	assert(view.faceCount == 1 && view.sampleCount == 2);
	assert(view.decodeScale == HdrDecodeScale);
	assert(view.Face(0).styles[1] == 32);
	for (size_t length = 0; length < bytes.size(); ++length)
	{
		chunk.size = length;
		assert(!ParseHdr(chunk, view));
	}
	chunk.size = bytes.size();
	Write16(bytes.data() + bytes.size() - 2, 0x7c00); // infinity
	assert(!ParseHdr(chunk, view));
	Write16(bytes.data() + bytes.size() - 2, EncodeLight(6 * HdrStorageScale));
	Write32(bytes.data() + HdrHeaderSize + 4, UINT32_MAX);
	Write32(bytes.data() + HdrHeaderSize + 8, UINT32_MAX);
	assert(!ParseHdr(chunk, view)); // overflowing dimensions
	bytes = MakeHdr();
	chunk.data = bytes.data();
	chunk.version = HdrVersion + 1;
	assert(!ParseHdr(chunk, view));
	chunk.version = HdrVersion;
	chunk.data = nullptr;
	assert(!ParseHdr(chunk, view));
}

static void TestEmptyAndDimFaces()
{
	const size_t sampleOffset = HdrHeaderSize + 2 * HdrFaceSize;
	std::vector<uint8_t> bytes(sampleOffset + 6, 0);
	Write32(bytes.data(), FormatRGB16F);
	Write32(bytes.data() + 4, 2);
	Write32(bytes.data() + 8, HdrHeaderSize);
	Write32(bytes.data() + 12, HdrFaceSize);
	Write32(bytes.data() + 16, uint32_t(sampleOffset));
	Write32(bytes.data() + 20, 1);
	WriteFloat(bytes.data() + HdrLegacyHeaderSize, HdrDecodeScale);
	uint8_t *empty = bytes.data() + HdrHeaderSize;
	Write32(empty, NoSamples);
	Write32(empty + 12, UINT32_MAX); // lightofs = -1
	std::memset(empty + 16, 255, 4);
	uint8_t *lit = empty + HdrFaceSize;
	Write32(lit + 4, 1);
	Write32(lit + 8, 1);
	Write32(lit + 12, 3); // HDR sample indices are independent of RGB8 offsets
	std::memset(lit + 17, 255, 3);
	Write16(bytes.data() + sampleOffset, 1); // smallest subnormal, not RGB8 black
	ChunkView chunk = { HdrLightmaps, HdrVersion, 0, bytes.data(), bytes.size() };
	HdrView view;
	assert(ParseHdr(chunk, view));
	assert(view.Face(0).firstSample == NoSamples);
	assert(view.Face(1).firstSample == 0);
	Write32(lit, 1); // gap in the packed sample array
	assert(!ParseHdr(chunk, view));
	Write32(lit, 0);
	Write32(empty + 4, 1); // unlit entry must not declare dimensions
	assert(!ParseHdr(chunk, view));
}

static void TestHdrStorageScale()
{
	auto legacy = MakeHdr(HdrLegacyVersion);
	HdrView view;
	assert(ParseHdr({ HdrLightmaps, HdrLegacyVersion, 0, legacy.data(), legacy.size() }, view));
	assert(view.decodeScale == 1.0f);
	assert(DecodeHalf(Read16(view.samples)) == 1.0f);

	auto bytes = MakeHdr();
	ChunkView chunk = { HdrLightmaps, HdrVersion, 0, bytes.data(), bytes.size() };
	const size_t sampleOffset = Read32(bytes.data() + 16);
	for (float value : { 100000.0f, 200000.0f, 262016.0f })
	{
		Write16(bytes.data() + sampleOffset, EncodeLight(value * HdrStorageScale));
		assert(ParseHdr(chunk, view));
		const float restored = DecodeHalf(Read16(view.samples)) * view.decodeScale;
		assert(restored > 65504.0f);
		assert(std::fabs(restored - value) <= value * 0.0005f);
	}
	Write16(bytes.data() + sampleOffset, EncodeLight(300000.0f * HdrStorageScale));
	assert(ParseHdr(chunk, view));
	assert(DecodeHalf(Read16(view.samples)) * view.decodeScale == 262016.0f);

	for (float scale : { 0.0f, -1.0f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN(),
						 std::numeric_limits<float>::max() })
	{
		WriteFloat(bytes.data() + HdrLegacyHeaderSize, scale);
		assert(!ParseHdr(chunk, view));
		assert(view.decodeScale == 1.0f); // failed parsing must not expose invalid metadata
	}
}

int main()
{
	TestBinary16();
	TestContainer();
	TestHdr();
	TestEmptyAndDimFaces();
	TestHdrStorageScale();
}
