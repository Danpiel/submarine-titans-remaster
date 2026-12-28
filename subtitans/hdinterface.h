#pragma once
#include "patch.h"

// Menus, windows, panels and texts in high resolution.
// The game draws them with 8 bit bitmaps in its own memory, which end up on a surface at some point. Those bitmaps get a HdLayer as
// well, so the high resolution pixels go the same way as the original ones.
class HdInterfacePatch : public Patch {
public:
	HdInterfacePatch();

	bool Validate() override;
	bool Apply() override;

	const wchar_t* ErrorMessage() override { return L"Failed to apply the HD interface patch"; }

	// Functions of the game
	unsigned long CreateBitmapAddress; // width, height, bits, colors, has pixels
	unsigned long FreeAddress; // memory
	unsigned long FillBitmapAddress; // bitmap, pixels, x, y, width, height, color
	unsigned long CopyBitmapAddress; // bitmap, pixels, x, y, source bitmap, source pixels, x, y, width, height
	unsigned long CopyBitmapWithKeyAddress; // The same and the color that isn't copied
	unsigned long DrawSpriteOnBitmapAddress; // bitmap, pixels, x, y, frame
	unsigned long CopyGlassAddress; // screen, x, y, bitmap, pixels, x, y, width, height, table, ...
	unsigned long CopyAnimationAddress; // The same
	unsigned long CopyWithKeyAddress; // destination, pitch, source, pitch, width, height, key
	unsigned long CopyWithShadeAddress; // destination, pitch, source, pitch, width, height, table, key of the shade, key
	unsigned long DrawSpriteAddress; // destination, pitch, frame, x, y, width, height, table, mask, ...
	unsigned long MakeSpriteAddress; // result, bitmap, pixels, key
	unsigned long MakeColoredSpriteAddress; // result, bitmap, pixels, first color, number of colors, key
	unsigned long DrawCharacterAddress; // Member of a font: character, color
	unsigned long DrawAnimationAddress; // Unpacks the next picture of an animation into a surface or a bitmap
	unsigned long GetPixelsAddress; // bitmap
	bool LogPictures; // Write the pictures that have been drawn to hd\pictures.txt
};

namespace HdInterface {
	// Call this before the game copies a rectangle. Returns false when neither of the pictures belongs to the interface
	bool BeforeCopy(const uint8_t* destination, int32_t destinationPitch, const uint8_t* source, int32_t sourcePitch, int32_t width, int32_t height);
}
