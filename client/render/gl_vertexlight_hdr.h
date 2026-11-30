/*
 * Copyright (C) 2026 PrimeXT contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * HDR attributes reuse only slots inactive in studio VERTEX_LIGHTING variants.
 * Position/TBN/UV0 and bone indices/weights remain untouched. Requires 15 slots,
 * below the OpenGL 3.0 minimum of 16. Legacy and HDR use separate VAOs.
 */
#pragma once

namespace HdrVertexAttributes
{
	constexpr unsigned Light[4] = { 5, 6, 9, 10 };
	constexpr unsigned Direction[4] = { 11, 12, 13, 14 };
}
