// Standalone: cl /std:c++17 /EHsc /W4 /fsanitize=address tests\hdr_vertexlight_test.cpp
#include "../common/hdr_vertexlight.h"
#include "../client/render/gl_vertexlight_hdr.h"
#include <cassert>
#include <iostream>
#include <limits>

int main()
{
	using namespace HdrVertexLighting;
	Field field;
	field.models.resize(3); // empty cache IDs must not shift following entries
	Model &model = field.models[1];
	model.crc = 0x12345678;
	model.styles = { 0, 32, 7, 255 };
	model.submodels[0] = { 512, 0 };
	model.submodels[1] = { 1024, 1 };
	model.vertices.resize(2);
	model.vertices[0].light[0][0] = 1e6f;
	model.vertices[0].light[1][1] = 0.00001f;
	model.vertices[0].direction[0][0] = -0.5f;
	model.vertices[0].direction[0][2] = 0.8660254f;
	model.vertices[1].light[0][0] = 2e6f;
	model.vertices[1].light[2][2] = 100;
	std::vector<uint8_t> bytes;
	assert(Serialize(field, bytes));
	Field decoded;
	const auto parse = [&](const std::vector<uint8_t> &data, Field &result)
	{ return HdrVertexLighting::Parse({ Chunk, Version, 0, data.data(), data.size() }, result); };
	assert(parse(bytes, decoded));
	assert(decoded.models.size() == 3 && decoded.models[0].vertices.empty() && decoded.models[2].vertices.empty());
	assert(decoded.models[1].vertices[0].light[0][0] == 1e6f);
	assert(decoded.models[1].vertices[0].light[1][1] == 0.00001f);
	assert(decoded.models[1].vertices[0].direction[0][0] == -0.5f);
	std::vector<uint8_t> roundtrip;
	assert(Serialize(decoded, roundtrip) && bytes == roundtrip);
	assert(Matches(model, model.crc, 2, model.styles.data(), model.submodels));
	assert(!Matches(model, model.crc + 1, 2, model.styles.data(), model.submodels));
	assert(!Matches(model, model.crc, 3, model.styles.data(), model.submodels));
	auto changedStyles = model.styles;
	changedStyles[1] = 33;
	assert(!Matches(model, model.crc, 2, changedStyles.data(), model.submodels));
	auto changedSubmodels = model.submodels;
	changedSubmodels[1].vertexOffset = 0;
	assert(!Matches(model, model.crc, 2, model.styles.data(), changedSubmodels));
	for (size_t size = 0; size < bytes.size(); ++size)
	{
		Field truncated;
		assert(!HdrVertexLighting::Parse({ Chunk, Version, 0, bytes.data(), size }, truncated));
	}
	for (unsigned offset : { 0u, 4u, 8u, 12u, 16u, 20u, HeaderBytes + ModelBytes + 8 })
	{
		auto corrupted = bytes;
		BspExtData::Write32(corrupted.data() + offset, UINT32_MAX);
		Field invalid;
		assert(!parse(corrupted, invalid));
	}
	auto corrupted = bytes;
	BspExtData::WriteFloat(corrupted.data() + HeaderBytes + 3 * ModelBytes, std::numeric_limits<float>::quiet_NaN());
	Field invalid;
	assert(!parse(corrupted, invalid));
	const Vertex clipped = Interpolate(model.vertices[0], model.vertices[1], 0.25f);
	assert(clipped.light[0][0] == 1250000);
	assert(clipped.light[1][1] == model.vertices[0].light[1][1] * 0.75f);
	assert(clipped.direction[0][0] == -0.375f);
	std::array<bool, 16> used = {};
	for (unsigned style = 0; style < 4; ++style)
		for (unsigned slot : { HdrVertexAttributes::Light[style], HdrVertexAttributes::Direction[style] })
		{
			assert(slot < 16 && !used[slot]);
			assert(slot != 0 && slot != 1 && slot != 2 && slot != 3 && slot != 4 && slot != 7 && slot != 8);
			used[slot] = true;
		}
	Model duplicate = model;
	duplicate.styles[1] = duplicate.styles[0];
	assert(!Validate(duplicate));
	std::cout
		<< "PASS: HVLT FP32 range, signed world directions, sparse cache IDs, bindings, malformed data and HDR decal clipping\n";
}
