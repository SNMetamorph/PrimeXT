/*
 * photometry.h - photometric input for HDR environment lights
 * Copyright (C) 2026 PrimeXT contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <array>
#include <cerrno>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <limits>

namespace Photometry
{
	using Color = std::array<float, 3>;

	enum class LightInput
	{
		Invalid,
		White,
		Colored
	};

	inline double SrgbToLinear(double value)
	{
		return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
	}

	inline double Luminance(const Color &color)
	{
		return 0.2126 * color[0] + 0.7152 * color[1] + 0.0722 * color[2];
	}

	// RGB specifies chromaticity; its photometric Y must equal the requested lux.
	inline bool IlluminanceFromLinearColor(const Color &color, double lux, Color &result)
	{
		const Color input = color; // allow result to alias color
		result = {};
		if (!std::isfinite(lux) || lux < 0.0)
			return false;
		for (float channel : input)
		{
			if (!std::isfinite(channel) || channel < 0.0f)
				return false;
		}
		if (lux == 0.0)
			return true;
		const double luminance = Luminance(input);
		if (!(luminance > 0.0))
			return false;
		Color illuminance;
		for (size_t i = 0; i < illuminance.size(); ++i)
		{
			const double value = input[i] * (lux / luminance);
			if (!std::isfinite(value) || value > std::numeric_limits<float>::max())
				return false;
			illuminance[i] = float(value);
		}
		result = illuminance;
		return true;
	}

	// Accept either a scalar (white lux) or editor RGB8 + lux. Unlike sscanf,
	// strict tokenization rejects trailing junk and partial/nonfinite numbers.
	inline LightInput ParseIlluminance(const char *text, Color &result)
	{
		result = {};
		if (!text)
			return LightInput::Invalid;
		std::array<double, 4> values = {};
		size_t count = 0;
		while (true)
		{
			while (std::isspace(static_cast<unsigned char>(*text)))
				++text;
			if (!*text)
				break;
			if (count == values.size())
				return LightInput::Invalid;
			char *end;
			errno = 0;
			const double value = std::strtod(text, &end);
			if (end == text || errno == ERANGE || !std::isfinite(value) ||
				(*end && !std::isspace(static_cast<unsigned char>(*end))))
				return LightInput::Invalid;
			values[count++] = value;
			text = end;
		}
		if (count == 1)
		{
			return IlluminanceFromLinearColor({ 1.0f, 1.0f, 1.0f }, values[0], result) ? LightInput::White
																					   : LightInput::Invalid;
		}
		if (count != 4)
			return LightInput::Invalid;
		Color linear;
		for (size_t i = 0; i < linear.size(); ++i)
		{
			if (values[i] < 0.0 || values[i] > 255.0)
				return LightInput::Invalid;
			linear[i] = float(SrgbToLinear(values[i] / 255.0));
		}
		return IlluminanceFromLinearColor(linear, values[3], result) ? LightInput::Colored : LightInput::Invalid;
	}
}
