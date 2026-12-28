#pragma once
#include <cstdint>
#include <vector>

// Draws the characters of the game again with a font of the system that has the same shape
namespace HdGlyph {
	struct Glyph {
		std::vector<uint8_t> Pixels; // (Scale * width) * (Scale * height), the key where nothing is
		const char* Face; // nullptr when no font has this shape, the original pixels are smoothed then
		float Quality; // How well the original pixels are covered, 1 is perfect
	};

	// What the game has added to the text
	enum class Border {
		None,
		Around,
		Sides,
		Shadow, // On the right
		Unknown // Has to be found from the pixels, the font comes from a file
	};

	struct Style {
		Border Border;
		const uint8_t* TextColors; // From the upper to the lower rows. The others are the border and the smoothed corners
		int32_t TextColorCount;
	};

	struct Bitmap {
		const uint8_t* Pixels;
		int32_t Stride;
		int32_t Width;
		int32_t Height;
	};

	// The page has all characters of the font. It tells the colors of the text and the border from the ones of the smoothed corners
	Glyph Make(uint8_t character, const Bitmap& bitmap, uint8_t key, const Style& style, const Bitmap& page, int32_t scale);
}
