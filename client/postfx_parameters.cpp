/*
postfx_parameters.cpp - class for descripting post effects state
Copyright (C) 2022 SNMetamorph

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.
*/

#include "render_api/postfx_parameters.h"
#include "parsemsg.h"
#include "mathlib.h"

void CPostFxParameters::ParseMessage()
{
	m_flFadeDuration = READ_FLOAT();
	m_flBrightness = READ_FLOAT();
	m_flSaturation = READ_FLOAT();
	m_flContrast = READ_FLOAT();
	m_flRedLevel = READ_FLOAT();
	m_flGreenLevel = READ_FLOAT();
	m_flBlueLevel = READ_FLOAT();
	m_flVignetteScale = READ_FLOAT();
	m_flFilmGrainScale = READ_FLOAT();
	m_flColorAccentScale = READ_FLOAT();
	m_vecAccentColor.x = READ_FLOAT();
	m_vecAccentColor.y = READ_FLOAT();
	m_vecAccentColor.z = READ_FLOAT();
}
