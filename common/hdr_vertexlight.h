/*
 * Independent HDR vertex lighting in PXED. Legacy VLIT remains unchanged.
 * See plans/docs/hdr-vertex-lighting.md for the binary layout and units.
 * Copyright (C) 2026 PrimeXT contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once
#include "bsp_extdata.h"
#include <array>
#include <algorithm>
#include <utility>

namespace HdrVertexLighting
{
	constexpr uint32_t Chunk = BspExtData::FourCC('H', 'V', 'L', 'T');
	constexpr uint32_t Version = 1;
	constexpr uint32_t FormatFloat32WorldDirection = 1;
	constexpr uint32_t HeaderBytes = 24, ModelBytes = 272, VertexBytes = 96;
	constexpr unsigned Styles = 4, Submodels = 32;

	// CPU/GPU stream layout, NOT the disk layout (which is explicit LE).
	struct Vertex
	{
		float light[Styles][3];
		float direction[Styles][3]; // world space; no gamma or packed RGB8
	};
	static_assert(sizeof(Vertex) == VertexBytes, "Unexpected HDR vertex stream layout");

	struct Submodel
	{
		uint32_t modelOffset = 0, vertexOffset = 0;
	};

	struct Model
	{
		uint32_t crc = 0;
		std::array<uint8_t, Styles> styles = { 255, 255, 255, 255 };
		std::array<Submodel, Submodels> submodels;
		std::vector<Vertex> vertices;
	};

	struct Field
	{
		std::vector<Model> models; // same cache ID table as VLIT, including empty entries
	};

	inline bool Matches(const Model &model, uint32_t crc, uint32_t vertices, const uint8_t styles[Styles],
						const std::array<Submodel, Submodels> &submodels)
	{
		if (model.vertices.empty() || model.crc != crc || model.vertices.size() != vertices ||
			std::memcmp(model.styles.data(), styles, Styles))
			return false;
		for (unsigned i = 0; i < Submodels; ++i)
			if (model.submodels[i].modelOffset != submodels[i].modelOffset ||
				model.submodels[i].vertexOffset != submodels[i].vertexOffset)
				return false;
		return true;
	}

	inline Vertex Interpolate(const Vertex &a, const Vertex &b, float t)
	{
		Vertex out;
		for (unsigned style = 0; style < Styles; ++style)
			for (unsigned channel = 0; channel < 3; ++channel)
			{
				out.light[style][channel] = a.light[style][channel] * (1.0f - t) + b.light[style][channel] * t;
				out.direction[style][channel] =
					a.direction[style][channel] * (1.0f - t) + b.direction[style][channel] * t;
			}
		return out;
	}

	inline bool Validate(const Model &model)
	{
		bool ended = false;
		std::array<bool, 256> used = {};
		for (uint8_t style : model.styles)
		{
			if (style == 255)
				ended = true;
			else
			{
				if (ended || used[style])
					return false;
				used[style] = true;
			}
		}
		if (!model.vertices.empty() && model.styles[0] == 255)
			return false;
		for (const Submodel &submodel : model.submodels)
			if (submodel.modelOffset > INT32_MAX || submodel.vertexOffset > model.vertices.size())
				return false;
		for (const Vertex &vertex : model.vertices)
			for (unsigned style = 0; style < Styles; ++style)
				for (unsigned channel = 0; channel < 3; ++channel)
				{
					const float light = vertex.light[style][channel];
					if (!std::isfinite(light) || light < 0 || !std::isfinite(vertex.direction[style][channel]))
						return false;
				}
		return true;
	}

	inline bool Serialize(const Field &field, std::vector<uint8_t> &out)
	{
		using namespace BspExtData;
		if (field.models.size() > 65536)
			return false;
		uint64_t count = 0;
		for (const Model &model : field.models)
		{
			if (!Validate(model))
				return false;
			count += model.vertices.size();
		}
		const uint64_t samples = HeaderBytes + field.models.size() * uint64_t(ModelBytes);
		const uint64_t bytes = samples + count * VertexBytes;
		if (bytes > INT32_MAX)
			return false;
		out.assign(size_t(bytes), 0);
		uint8_t *h = out.data();
		Write32(h, FormatFloat32WorldDirection);
		Write32(h + 4, uint32_t(field.models.size()));
		Write32(h + 8, ModelBytes);
		Write32(h + 12, HeaderBytes);
		Write32(h + 16, uint32_t(samples));
		Write32(h + 20, uint32_t(count));
		uint32_t first = 0;
		uint8_t *p = h + size_t(samples);
		for (size_t i = 0; i < field.models.size(); ++i)
		{
			const Model &model = field.models[i];
			uint8_t *entry = h + HeaderBytes + i * ModelBytes;
			Write32(entry, model.crc);
			Write32(entry + 4, uint32_t(model.vertices.size()));
			Write32(entry + 8, first);
			std::memcpy(entry + 12, model.styles.data(), Styles);
			for (unsigned j = 0; j < Submodels; ++j)
			{
				Write32(entry + 16 + j * 8, model.submodels[j].modelOffset);
				Write32(entry + 20 + j * 8, model.submodels[j].vertexOffset);
			}
			for (const Vertex &vertex : model.vertices)
				for (unsigned style = 0; style < Styles; ++style)
				{
					for (float value : vertex.light[style])
					{
						WriteFloat(p, value);
						p += 4;
					}
					for (float value : vertex.direction[style])
					{
						WriteFloat(p, value);
						p += 4;
					}
				}
			first += uint32_t(model.vertices.size());
		}
		return true;
	}

	inline bool Parse(const BspExtData::ChunkView &chunk, Field &out)
	{
		using namespace BspExtData;
		if (chunk.type != Chunk || chunk.version != HdrVertexLighting::Version || chunk.flags || !chunk.data ||
			chunk.size < HeaderBytes)
			return false;
		const uint8_t *h = chunk.data;
		const uint32_t models = Read32(h + 4), samples = Read32(h + 16), count = Read32(h + 20);
		if (Read32(h) != FormatFloat32WorldDirection || models > 65536 || Read32(h + 8) != ModelBytes ||
			Read32(h + 12) != HeaderBytes || samples != HeaderBytes + uint64_t(models) * ModelBytes ||
			uint64_t(samples) + uint64_t(count) * VertexBytes != chunk.size || chunk.size > INT32_MAX)
			return false;
		Field field;
		field.models.resize(models);
		uint32_t next = 0;
		const uint8_t *p = h + samples;
		for (uint32_t i = 0; i < models; ++i)
		{
			const uint8_t *entry = h + HeaderBytes + size_t(i) * ModelBytes;
			Model &model = field.models[i];
			model.crc = Read32(entry);
			const uint32_t vertices = Read32(entry + 4);
			if (Read32(entry + 8) != next || vertices > count - next)
				return false;
			std::memcpy(model.styles.data(), entry + 12, Styles);
			for (unsigned j = 0; j < Submodels; ++j)
				model.submodels[j] = { Read32(entry + 16 + j * 8), Read32(entry + 20 + j * 8) };
			model.vertices.resize(vertices);
			for (Vertex &vertex : model.vertices)
				for (unsigned style = 0; style < Styles; ++style)
				{
					for (float &value : vertex.light[style])
					{
						value = ReadFloat(p);
						p += 4;
					}
					for (float &value : vertex.direction[style])
					{
						value = ReadFloat(p);
						p += 4;
					}
				}
			if (!Validate(model))
				return false;
			next += vertices;
		}
		if (next != count)
			return false;
		out = std::move(field);
		return true;
	}
}
