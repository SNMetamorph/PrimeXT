/*
 * Validated HDR vertex-cache lookup, independent of legacy VLIT storage.
 * Copyright (C) 2026 PrimeXT contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "gl_common.h"
#include "gl_local.h"
#include "gl_world.h"
#include "hdr_vertexlight.h"

static std::vector<bool> invalidBindings;

const HdrVertexLighting::Model *R_HdrVertexModel(const dmodelvertlight_t *legacy)
{
	if (!legacy || !world->hdrVertexLighting || !world->vertex_lighting)
		return nullptr;
	const dvlightlump_t *vl = world->vertex_lighting;
	for (int cache = 0; cache < vl->nummodels; ++cache)
	{
		if (vl->dataofs[cache] < 0 || (const byte *)legacy != (const byte *)vl + vl->dataofs[cache])
			continue;
		const HdrVertexLighting::Model &hdr = world->hdrVertexLighting->models[cache];
		std::array<HdrVertexLighting::Submodel, HdrVertexLighting::Submodels> submodels;
		for (unsigned i = 0; i < HdrVertexLighting::Submodels; ++i)
			submodels[i] = { uint32_t(legacy->submodels[i].submodel_offset),
							 uint32_t(legacy->submodels[i].vertex_offset) };
		const bool matches =
			HdrVertexLighting::Matches(hdr, legacy->modelCRC, uint32_t(legacy->numverts), legacy->styles, submodels);
		if (!matches && !hdr.vertices.empty())
		{
			if (invalidBindings.size() != world->hdrVertexLighting->models.size())
				invalidBindings.assign(world->hdrVertexLighting->models.size(), false);
			if (!invalidBindings[cache])
				ALERT(at_warning, "HDR vertex cache %d does not match VLIT CRC/vertices/styles/submodels; using LDR\n",
					  cache);
			invalidBindings[cache] = true;
		}
		return matches ? &hdr : nullptr;
	}
	return nullptr;
}

void R_FreeHdrVertexLighting()
{
	delete world->hdrVertexLighting;
	world->hdrVertexLighting = nullptr;
	invalidBindings.clear();
}
