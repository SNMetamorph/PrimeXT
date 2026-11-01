/*
 * gl_lightmap_hdr.cpp - validated HDR BSP lightmap loading
 * Copyright (C) 2026 PrimeXT contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "gl_common.h"
#include "gl_local.h"
#include "gl_world.h"
#include "gl_cvars.h"
#include "bsp_extdata.h"
#include "hdr_probe_field.h"
#include "hdr_vertexlight.h"
#include "filesystem_utils.h"

const uint16_t *R_HdrLightmapSamples(const msurface_t *surf)
{
	if (!world->hdrLightmaps || !world->hdrFirstSample || !worldmodel || !surf)
		return nullptr;

	// Standalone brush models need not belong to the world's surface array.
	const uintptr_t address = reinterpret_cast<uintptr_t>(surf);
	const uintptr_t base = reinterpret_cast<uintptr_t>(worldmodel->surfaces);
	if (address < base || (address - base) % sizeof(msurface_t))
		return nullptr;
	const size_t index = (address - base) / sizeof(msurface_t);
	if (index >= size_t(worldmodel->numsurfaces))
		return nullptr;
	const uint32_t firstSample = world->hdrFirstSample[index];
	return firstSample == BspExtData::NoSamples ? nullptr : world->hdrLightSamples + size_t(firstSample) * 3;
}

static bool Mod_ValidateHdrBindings(const BspExtData::HdrView &hdr, size_t ldrSize)
{
	if (hdr.faceCount != uint32_t(worldmodel->numsurfaces) || (hdr.sampleCount && !worldmodel->lightdata))
		return false;

	for (uint32_t i = 0; i < hdr.faceCount; ++i)
	{
		const BspExtData::HdrFace face = hdr.Face(i);
		msurface_t *surf = &worldmodel->surfaces[i];
		if (memcmp(face.styles, surf->styles, MAXLIGHTMAPS))
			return false;
		if (face.firstSample == BspExtData::NoSamples)
		{
			if (surf->samples && surf->styles[0] != LS_NONE && !FBitSet(surf->flags, SURF_DRAWSKY))
				return false;
			continue;
		}
		if (!surf->samples || !surf->info || face.lightOffset < 0)
			return false;
		const int step = Mod_SampleSizeForFace(surf);
		if (step <= 0 || face.width != uint32_t(surf->info->lightextents[0] / step + 1) ||
			face.height != uint32_t(surf->info->lightextents[1] / step + 1))
			return false;
		unsigned styles = 0;
		while (styles < MAXLIGHTMAPS && surf->styles[styles] != LS_NONE)
			++styles;
		const size_t bytes = size_t(face.width) * face.height * styles * 3;
		if (!BspExtData::Contains(ldrSize, size_t(face.lightOffset), bytes) ||
			reinterpret_cast<uintptr_t>(surf->samples) !=
				reinterpret_cast<uintptr_t>(worldmodel->lightdata) + size_t(face.lightOffset))
			return false;
	}
	return true;
}

static bool Mod_ReadHdrLightmaps(const uint8_t *data, size_t size, size_t ldrSize)
{
	using namespace BspExtData;
	std::vector<ChunkView> chunks;
	if (!Parse(data, size, chunks))
		return false;
	// Load independent extensions before validating lightmap bindings. A bad
	// HPRB must not disable a valid HLMP (and vice versa).
	const ChunkView *probes = nullptr;
	bool duplicateProbes = false;
	for (const ChunkView &chunk : chunks)
	{
		if (chunk.type != HdrProbes::Chunk)
			continue;
		if (probes)
			duplicateProbes = true;
		probes = &chunk;
	}
	if (probes)
	{
		HdrProbes::Field field;
		if (!duplicateProbes && HdrProbes::Parse(*probes, field) &&
			field.faceCount == uint32_t(worldmodel->numsurfaces) && field.leafCount == uint32_t(world->totalleafs))
		{
			R_FreeHdrProbes();
			world->hdrProbes = new HdrProbes::Field(std::move(field));
			ALERT(at_aiconsole, "Loaded %u HDR SH probes, %u spatial nodes\n",
				  unsigned(world->hdrProbes->probes.size()), unsigned(world->hdrProbes->nodes.size()));
		}
		else
			ALERT(at_warning, "Invalid or unsupported HDR probes; using legacy studio lighting\n");
	}
	const ChunkView *vertices = nullptr;
	bool duplicateVertices = false;
	for (const ChunkView &chunk : chunks)
	{
		if (chunk.type != HdrVertexLighting::Chunk)
			continue;
		if (vertices)
			duplicateVertices = true;
		vertices = &chunk;
	}
	if (vertices)
	{
		HdrVertexLighting::Field field;
		if (!duplicateVertices && HdrVertexLighting::Parse(*vertices, field)
			&& world->vertex_lighting && field.models.size() == size_t(world->vertex_lighting->nummodels))
		{
			R_FreeHdrVertexLighting();
			world->hdrVertexLighting = new HdrVertexLighting::Field(std::move(field));
			ALERT(at_aiconsole, "Loaded HDR vertex lighting for %u static-model caches\n",
				unsigned(world->hdrVertexLighting->models.size()));
		}
		else
			ALERT(at_warning, "Invalid or unsupported HDR vertex lighting; using VLIT\n");
	}
	const ChunkView *lighting = nullptr;
	for (const ChunkView &chunk : chunks)
	{
		if (chunk.type != HdrLightmaps)
			continue;
		if (lighting)
			return false; // ambiguous duplicate
		lighting = &chunk;
	}
	if (!lighting)
		return true; // a valid container with other extensions only
	HdrView hdr;
	if (!ParseHdr(*lighting, hdr) || !Mod_ValidateHdrBindings(hdr, ldrSize))
		return false;
	if (!hdr.sampleCount)
		return true;

	world->hdrFirstSample = static_cast<uint32_t *>(Mem_Alloc(size_t(hdr.faceCount) * sizeof(uint32_t)));
	world->hdrLightSamples = static_cast<uint16_t *>(Mem_Alloc(size_t(hdr.sampleCount) * 3 * sizeof(uint16_t)));
	for (uint32_t i = 0; i < hdr.faceCount; ++i)
		world->hdrFirstSample[i] = hdr.Face(i).firstSample;
	for (size_t i = 0; i < size_t(hdr.sampleCount) * 3; ++i)
		world->hdrLightSamples[i] = Read16(hdr.samples + i * 2);
	world->hdrLightmapScale = hdr.decodeScale;
	world->hdrLightmaps = CVAR_TO_BOOL(gl_hdr);
	ALERT(at_aiconsole, "Loaded %u HDR lightmap samples (RGB16F, decode scale %g)\n", hdr.sampleCount, hdr.decodeScale);
	return true;
}

static bool Mod_ReadHdrLightmapLump(model_t *mod)
{
	using namespace BspExtData;
	// The engine callback supplies no buffer length. Its filesystem interface
	// provides bounded reads without loading a second copy of the entire BSP.
	fs::File file(mod->name, "rb");
	if (!file.IsOpen())
		return false;
	const int32_t length = file.Size();
	uint8_t headers[sizeof(dheader_t) + sizeof(dextrahdr_t)];
	const int32_t headerSize = int32_t(sizeof(headers));
	if (length < headerSize || file.Read(headers, headerSize) != headerSize)
		return false;
	const uint8_t *extra = headers + sizeof(dheader_t);
	if (Read32(extra) != IDEXTRAHEADER || Read32(extra + 4) != EXTRA_VERSION)
		return false;
	const uint8_t *lump = extra + 8 + LUMP_EXTDATA_PRIMEXT * sizeof(dlump_t);
	const uint32_t offset = Read32(lump);
	const uint32_t size = Read32(lump + 4);
	if (size < HeaderSize || !Contains(size_t(length), offset, size))
		return false;
	lump = headers + 4 + LUMP_LIGHTING * sizeof(dlump_t);
	const uint32_t ldrSize = Read32(lump + 4);
	if (!Contains(size_t(length), Read32(lump), ldrSize))
		return false;

	std::vector<uint8_t> data(size);
	file.Seek(int32_t(offset), fs::SeekType::Set);
	if (file.Read(data.data(), int32_t(size)) != int32_t(size))
		return false;
	return Mod_ReadHdrLightmaps(data.data(), data.size(), ldrSize);
}

void Mod_LoadHdrLightmaps(model_t *mod)
{
	if (!Mod_ReadHdrLightmapLump(mod))
		ALERT(at_warning, "Invalid or unsupported HDR lightmaps in %s; using LDR\n", mod->name);
}
