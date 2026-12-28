#pragma once
#include "hdlayer.h"

#include <cstdint>
#include <vector>

// The fog of war of the high resolution picture, for the renderer.
// The game has 24 steps between clear and black, and looks up the color of every step in its palette. The edge of the fog
// jumps by a whole tile when a unit has moved. This keeps the fog as a coarse grid that follows the game with a short delay,
// the shader mixes neighbouring cells and darkens the colors directly instead of using the palette.
class HdFog {
public:
	static constexpr int32_t CellSize = 4; // Pixels of the game
	static constexpr int32_t Border = 3; // Cells around the picture, the shader needs 2
	static constexpr int32_t Levels = 25; // 0: clear, 16: seen before, 24: never seen
	static constexpr int32_t LevelSteps = 8; // Of a value for a level
	static constexpr uint8_t Unknown = 255;

	// Rows of values for the texture
	std::vector<uint8_t> Values;
	int32_t Width = 0; // In cells
	int32_t Height = 0;

	// The first cell on the picture, in pixels
	int32_t X = 0;
	int32_t Y = 0;

	// The states are those of the picture: kind, level * 4, 128 for pixels below the fog and haze * 256
	static constexpr uint16_t StateKind = 3;
	static constexpr uint16_t StateLevel = 31;
	static constexpr uint16_t StateIsFogged = 128;

	// False when there's no landscape
	bool Update(const std::vector<uint16_t>& states, int32_t width, int32_t height, const HdLayer::View& view);

	// How much of red, green and blue is left for every level, measured with the colors the game uses.
	// Tables: 256 colors for every level, palette: blue, green, red and an unused value. Unchanged when the palette is too dark to tell
	static bool GetGains(const uint8_t* tables, const uint8_t* palette, float* gains);

private:
	std::vector<float> Cells;
	std::vector<float> Previous;
	int32_t FirstX = 0; // Cell of the landscape
	int32_t FirstY = 0;
	uint32_t Generation = 0;
	int64_t Time = 0;
};
