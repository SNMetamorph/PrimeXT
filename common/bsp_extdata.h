/*
 * PrimeXT BSP extension container. See plans/docs/hdr-lightmaps.md.
 * Copyright (C) 2026 PrimeXT contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <cstddef>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <vector>

namespace BspExtData
{
	static_assert(sizeof(float) == sizeof(uint32_t) && std::numeric_limits<float>::is_iec559,
				  "RGB16F encoding requires IEEE 754 binary32 floats");

	constexpr uint32_t FourCC(char a, char b, char c, char d)
	{
		return uint32_t(a) | (uint32_t(b) << 8) | (uint32_t(c) << 16) | (uint32_t(d) << 24);
	}

	constexpr uint32_t Magic = FourCC('P', 'X', 'E', 'D');
	constexpr uint32_t Version = 1;
	constexpr uint32_t HeaderSize = 24;
	constexpr uint32_t EntrySize = 24;
	constexpr uint32_t HdrLightmaps = FourCC('H', 'L', 'M', 'P');
	constexpr uint32_t HdrLegacyVersion = 1;
	constexpr uint32_t HdrLegacyHeaderSize = 24;
	constexpr uint32_t HdrVersion = 2;
	constexpr uint32_t HdrHeaderSize = 28;
	constexpr uint32_t HdrFaceSize = 24;
	constexpr uint32_t FormatRGB16F = 1;
	constexpr uint32_t NoSamples = UINT32_MAX;
	constexpr float HdrStorageScale = 0.25f;
	constexpr float HdrDecodeScale = 1.0f / HdrStorageScale;

	// Byte-wise IO avoids host endianness, alignment and struct packing dependencies.
	inline uint32_t Read32(const uint8_t *p)
	{
		return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
	}

	inline void Write32(uint8_t *p, uint32_t value)
	{
		for (unsigned i = 0; i < 4; ++i)
			p[i] = uint8_t(value >> (8 * i));
	}

	inline float ReadFloat(const uint8_t *p)
	{
		const uint32_t bits = Read32(p);
		float value;
		std::memcpy(&value, &bits, sizeof(value));
		return value;
	}

	inline void WriteFloat(uint8_t *p, float value)
	{
		uint32_t bits;
		std::memcpy(&bits, &value, sizeof(bits));
		Write32(p, bits);
	}

	inline bool Contains(size_t size, size_t offset, size_t length)
	{
		return offset <= size && length <= size - offset;
	}

	struct ChunkView
	{
		uint32_t type;
		uint32_t version;
		uint32_t flags;
		const uint8_t *data;
		size_t size;
	};

	// Version 1 stores the directory first and payloads in directory order.
	// Ordered, nonoverlapping ranges allow validation in linear time.
	inline bool Parse(const uint8_t *data, size_t size, std::vector<ChunkView> &chunks)
	{
		chunks.clear();
		if (!data || size < HeaderSize || size > INT32_MAX || Read32(data) != Magic || Read32(data + 4) != Version ||
			Read32(data + 8) != HeaderSize || Read32(data + 12) != EntrySize || Read32(data + 16) != HeaderSize)
			return false;

		const uint32_t count = Read32(data + 20);
		if (count > (size - HeaderSize) / EntrySize)
			return false;
		size_t end = HeaderSize + size_t(count) * EntrySize;
		for (uint32_t i = 0; i < count; ++i)
		{
			const uint8_t *entry = data + HeaderSize + size_t(i) * EntrySize;
			const uint32_t offset = Read32(entry + 8);
			const uint32_t length = Read32(entry + 12);
			if (offset % 4 || offset < end || !Contains(size, offset, length) || Read32(entry + 20) != 0)
			{
				chunks.clear();
				return false;
			}
			chunks.push_back({ Read32(entry), Read32(entry + 4), Read32(entry + 16), data + offset, length });
			end = size_t(offset) + length;
		}
		return true;
	}

	inline bool Serialize(const std::vector<ChunkView> &chunks, std::vector<uint8_t> &out)
	{
		// BSP offsets and lump lengths are signed 32-bit, even on 64-bit hosts.
		uint64_t size = HeaderSize + uint64_t(chunks.size()) * EntrySize;
		for (const ChunkView &chunk : chunks)
		{
			if (chunk.size > INT32_MAX || (chunk.size && !chunk.data))
				return false;
			size += (uint64_t(chunk.size) + 3) & ~uint64_t(3);
			if (size > INT32_MAX)
				return false;
		}
		if (size > INT32_MAX)
			return false;
		// Build separately: chunk views may refer to the previous contents of out.
		std::vector<uint8_t> bytes(size_t(size), 0);
		Write32(bytes.data(), Magic);
		Write32(bytes.data() + 4, Version);
		Write32(bytes.data() + 8, HeaderSize);
		Write32(bytes.data() + 12, EntrySize);
		Write32(bytes.data() + 16, HeaderSize);
		Write32(bytes.data() + 20, uint32_t(chunks.size()));
		size_t offset = HeaderSize + chunks.size() * EntrySize;
		for (size_t i = 0; i < chunks.size(); ++i)
		{
			const ChunkView &chunk = chunks[i];
			uint8_t *entry = bytes.data() + HeaderSize + i * EntrySize;
			Write32(entry, chunk.type);
			Write32(entry + 4, chunk.version);
			Write32(entry + 8, uint32_t(offset));
			Write32(entry + 12, uint32_t(chunk.size));
			Write32(entry + 16, chunk.flags);
			if (chunk.size)
				std::memcpy(bytes.data() + offset, chunk.data, chunk.size);
			offset += (chunk.size + 3) & ~size_t(3);
		}
		out.swap(bytes);
		return true;
	}

	// Nonnegative finite binary16, rounded to nearest, ties to even.
	// Radiance above the representable range saturates instead of becoming infinity.
	inline uint16_t EncodeLight(float value)
	{
		if (!(value > 0.0f))
			return 0;
		if (value >= 65504.0f)
			return 0x7bff;
		uint32_t bits;
		std::memcpy(&bits, &value, sizeof(bits));
		const int exponent = int((bits >> 23) & 255) - 127;
		if (exponent < -25)
			return 0;
		uint32_t mantissa = bits & 0x7fffff;
		if (exponent < -14)
		{
			mantissa |= 0x800000;
			const unsigned shift = unsigned(-exponent - 1);
			return uint16_t((mantissa + ((1u << (shift - 1)) - 1) + ((mantissa >> shift) & 1)) >> shift);
		}
		const uint32_t half = (uint32_t(exponent + 15) << 10) | (mantissa >> 13);
		const uint32_t remainder = mantissa & 0x1fff;
		return uint16_t(half + (remainder > 0x1000 || (remainder == 0x1000 && (half & 1))));
	}

	inline bool IsValidLight(uint16_t value)
	{
		return value <= 0x7bff; // rejects negative values, infinity and NaN
	}

	inline uint16_t Read16(const uint8_t *p)
	{
		return uint16_t(p[0] | (uint16_t(p[1]) << 8));
	}

	inline void Write16(uint8_t *p, uint16_t value)
	{
		p[0] = uint8_t(value);
		p[1] = uint8_t(value >> 8);
	}

	struct HdrFace
	{
		uint32_t firstSample;
		uint32_t width;
		uint32_t height;
		int32_t lightOffset;
		uint8_t styles[4];
	};

	struct HdrView
	{
		const uint8_t *faces = nullptr;
		const uint8_t *samples = nullptr;
		uint32_t faceCount = 0;
		uint32_t sampleCount = 0;
		float decodeScale = 1.0f; // version 1 stores unscaled samples

		HdrFace Face(uint32_t index) const
		{
			const uint8_t *p = faces + size_t(index) * HdrFaceSize;
			HdrFace face = { Read32(p), Read32(p + 4), Read32(p + 8), 0, { 0, 0, 0, 0 } };
			const uint32_t offset = Read32(p + 12);
			std::memcpy(&face.lightOffset, &offset, sizeof(offset));
			std::memcpy(face.styles, p + 16, 4);
			return face;
		}
	};

	inline bool ParseHdr(const ChunkView &chunk, HdrView &result)
	{
		result = {};
		const uint32_t headerSize = chunk.version == HdrVersion			? HdrHeaderSize
									: chunk.version == HdrLegacyVersion ? HdrLegacyHeaderSize
																		: 0;
		if (!chunk.data || !headerSize || chunk.type != HdrLightmaps || chunk.flags != 0 || chunk.size < headerSize ||
			chunk.size > INT32_MAX || Read32(chunk.data) != FormatRGB16F || Read32(chunk.data + 8) != headerSize ||
			Read32(chunk.data + 12) != HdrFaceSize)
			return false;
		HdrView view;
		if (chunk.version == HdrVersion)
			view.decodeScale = ReadFloat(chunk.data + HdrLegacyHeaderSize);
		if (!(view.decodeScale > 0.0f) || !std::isfinite(view.decodeScale) ||
			!std::isfinite(view.decodeScale * 65504.0f))
			return false;
		view.faceCount = Read32(chunk.data + 4);
		view.sampleCount = Read32(chunk.data + 20);
		const size_t sampleOffset = Read32(chunk.data + 16);
		if (view.faceCount > (chunk.size - headerSize) / HdrFaceSize ||
			sampleOffset != headerSize + size_t(view.faceCount) * HdrFaceSize ||
			!Contains(chunk.size, sampleOffset, 0) || view.sampleCount != (chunk.size - sampleOffset) / 6 ||
			(chunk.size - sampleOffset) % 6)
			return false;
		view.faces = chunk.data + headerSize;
		view.samples = chunk.data + sampleOffset;
		uint64_t nextSample = 0;
		for (uint32_t i = 0; i < view.faceCount; ++i)
		{
			const HdrFace face = view.Face(i);
			if (Read32(view.faces + size_t(i) * HdrFaceSize + 20) != 0)
				return false;
			if (face.firstSample == NoSamples)
			{
				if (face.width || face.height)
					return false;
				continue;
			}
			unsigned styles = 0;
			while (styles < 4 && face.styles[styles] != 255)
				++styles;
			if (!face.width || !face.height || !styles || face.lightOffset < 0 || face.lightOffset % 3 ||
				face.firstSample != nextSample)
				return false;
			// Check each factor before multiplying to avoid overflow on hostile input.
			const uint64_t area = uint64_t(face.width) * face.height;
			if (area > view.sampleCount / styles)
				return false;
			nextSample += area * styles;
			if (nextSample > view.sampleCount)
				return false;
		}
		if (nextSample != view.sampleCount)
			return false;
		for (size_t i = 0; i < size_t(view.sampleCount) * 3; ++i)
		{
			if (!IsValidLight(Read16(view.samples + i * 2)))
				return false;
		}
		result = view;
		return true;
	}
}
