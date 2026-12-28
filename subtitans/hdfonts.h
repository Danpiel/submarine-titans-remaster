#pragma once
#include "hdlayer.h"

// Texts in high resolution
namespace HdFonts {
	void Initialize(bool isLogging);

	// Fills the blocks of a character on a page of the font. The pixels are the ones of the game, the key is the color around the character
	void DrawCharacter(const uint8_t* font, uint8_t character, int32_t color, HdLayer& page, int32_t x, int32_t y, int32_t width, int32_t height, const uint8_t* pixels, int32_t stride, uint8_t key);
}
