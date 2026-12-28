#pragma once
#include "patch.h"
#include "spriteframe.h"
#include "hdcompose.h"
#include <functional>

// Draws high resolution versions of the sprites found in hd\sprites.hdp.
// The game itself keeps drawing its own sprites, the result is stored next to them in the HdLayer of the surface.
class HdSpritesPatch : public Patch {
public:
	HdSpritesPatch();
	virtual ~HdSpritesPatch();

	bool Validate() override;
	bool Apply() override;

	const wchar_t* ErrorMessage() override { return L"Failed to apply the HD sprites patch"; }

	unsigned long BeforeDrawDetourAddress; // The visible part of a sprite is known, it's about to be drawn
	unsigned long AfterDrawDetourAddress; // The visible part of a sprite has been drawn
	unsigned long CopyDetourAddress; // Copies a rectangle: destination, pitch, source, pitch, width, height
	unsigned long ClipRectangleAddress; // x, y, width, height within the scene
	unsigned long SurfaceBufferAddress;
	unsigned long SurfacePitchAddress;
	unsigned long IsZoomedAddress;
	bool LogFrames; // Write the sprites that have been drawn to hd\seen.txt
};

namespace HdSprites {
	// Half the size, for internal resolutions that would need too much memory otherwise
	void Shrink(Sprites::Image* image);

	// For a frame the game has made itself
	void AddPicture(const Sprites::Frame* frame, Sprites::Picture&& picture);

	// Draws on a layer with the functions of HdCompose
	struct LayerTarget {
		HdLayer& Layer;
		int32_t Left; // Of the drawing, on the surface
		int32_t Top;

		bool Locate(int32_t x, int32_t y, uint8_t before, HdCompose::Blocks* blocks);
		void Finish(int32_t x, int32_t y, uint8_t after);

		// The surface has another value there now, that's enough
		void Forget(int32_t, int32_t) {}
	};

	// The high resolution version of a frame, nullptr when there's none
	const Sprites::Picture* FindPicture(const Sprites::Frame* frame);

	// For the pictures that aren't drawn as a part of a sprite. The position and the clip rectangle are relative to the pixels
	// The same for shadows without a picture: the landscape with the colors of a table. The area belongs to what the pixels point to
	void ShadeOnSurface(uint8_t* pixels, int32_t pitch, const RECT& area, const uint8_t* table, const std::function<void()>& draw);

	void DrawOnSurface(const Sprites::Frame* frame, uint8_t* pixels, int32_t pitch, int32_t x, int32_t y, const RECT& clip, const std::function<void()>& draw);
}
