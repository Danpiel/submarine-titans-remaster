#include "subtitans.h"
#include "hdfog.h"

#include <cmath>

static int32_t GetCell(int32_t position)
{
	return position >= 0 ? position / HdFog::CellSize : -((HdFog::CellSize - 1 - position) / HdFog::CellSize);
}

bool HdFog::Update(const std::vector<uint16_t>& states, int32_t width, int32_t height, const HdLayer::View& view)
{
	constexpr float Nothing = -1.f;
	constexpr float Duration = 0.18f; // Seconds until about two thirds of a change can be seen
	constexpr float Smallest = 0.02f; // Levels

	if (view.Generation == 0 || width <= 0 || height <= 0 || states.size() < (size_t)width * height)
	{
		Generation = 0;
		return false;
	}

	LARGE_INTEGER frequency;
	LARGE_INTEGER now;
	QueryPerformanceFrequency(&frequency);
	QueryPerformanceCounter(&now);
	const float seconds = min(1.f, (float)(now.QuadPart - Time) / (float)frequency.QuadPart);
	const float part = 1.f - std::exp(-seconds / Duration);
	Time = now.QuadPart;

	const int32_t firstX = GetCell(view.X) - Border;
	const int32_t firstY = GetCell(view.Y) - Border;
	const int32_t cellsX = width / CellSize + 2 * Border + 1;
	const int32_t cellsY = height / CellSize + 2 * Border + 1;
	const bool isKnown = Generation == view.Generation && Width == cellsX && Height == cellsY;
	const int32_t moveX = firstX - FirstX;
	const int32_t moveY = firstY - FirstY;
	std::swap(Cells, Previous);
	Cells.resize((size_t)cellsX * cellsY);
	Values.resize((size_t)cellsX * cellsY);
	Width = cellsX;
	Height = cellsY;
	FirstX = firstX;
	FirstY = firstY;
	Generation = view.Generation;
	X = firstX * CellSize - view.X;
	Y = firstY * CellSize - view.Y;

	// A cell takes the first of these pixels that shows the landscape or something on it. Close to the middle, the shader expects it there
	const int32_t samples[][2] = { { 2, 2 }, { 1, 1 }, { 2, 1 }, { 1, 2 } };
	for (int32_t y = 0; y < cellsY; ++y)
	{
		const int32_t previousY = y + moveY;
		const float* previous = isKnown && previousY >= 0 && previousY < cellsY ? &Previous[(size_t)previousY * cellsX] : nullptr;
		float* cells = &Cells[(size_t)y * cellsX];
		uint8_t* values = &Values[(size_t)y * cellsX];
		for (int32_t x = 0; x < cellsX; ++x)
		{
			const int32_t previousX = x + moveX;
			float value = previous && previousX >= 0 && previousX < cellsX ? previous[previousX] : Nothing;
			for (const int32_t* sample : samples)
			{
				const int32_t left = X + x * CellSize + sample[0];
				const int32_t top = Y + y * CellSize + sample[1];
				if (left < 0 || top < 0 || left >= width || top >= height)
					continue;

				const uint16_t state = states[(size_t)top * width + left];
				if ((state & StateKind) == 0 || (state & StateIsFogged) == 0)
					continue;

				const float level = (float)(state >> 2 & StateLevel);
				const float difference = level - value;
				value = value < 0.f || std::fabs(difference) < Smallest ? level : value + difference * part;
				break;
			}

			cells[x] = value;
			values[x] = value < 0.f ? Unknown : (uint8_t)(value * LevelSteps + 0.5f);
		}
	}

	return true;
}

bool HdFog::GetGains(const uint8_t* tables, const uint8_t* palette, float* gains)
{
	constexpr int32_t First = 10; // The others belong to Windows
	constexpr int32_t Last = 245;
	constexpr float Darkest = 2000.f;
	constexpr int32_t SeenBefore = 16;

	float result[Levels][3];
	for (int32_t channel = 0; channel < 3; ++channel)
	{
		for (int32_t level = 0; level < Levels; ++level)
		{
			float before = 0.f;
			float after = 0.f;
			for (int32_t i = First; i <= Last; ++i)
			{
				before += palette[i * 4 + 2 - channel];
				after += palette[tables[level * 256 + i] * 4 + 2 - channel];
			}

			if (before < Darkest)
				return false;

			result[level][channel] = max(0.f, min(1.f, after / before));
		}

		result[0][channel] = 1.f;

		// The game has no colors for the darkest steps: they are all the same until it's suddenly black
		for (int32_t level = SeenBefore + 1; level < Levels; ++level)
			result[level][channel] = result[SeenBefore][channel] * (Levels - 1 - level) / (Levels - 1 - SeenBefore);

		for (int32_t level = 1; level < SeenBefore; ++level)
			gains[level * 3 + channel] = (result[level - 1][channel] + 2.f * result[level][channel] + result[level + 1][channel]) / 4.f;

		gains[channel] = 1.f;
		for (int32_t level = SeenBefore; level < Levels; ++level)
			gains[level * 3 + channel] = result[level][channel];

		// Every level is at most as bright as the one before it
		for (int32_t level = 1; level < Levels; ++level)
			gains[level * 3 + channel] = min(gains[level * 3 + channel], gains[(level - 1) * 3 + channel]);
	}

	return true;
}
