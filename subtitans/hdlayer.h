#pragma once
#include <cstdint>
#include <vector>
#include <Windows.h>

// High resolution pixels that belong to an 8 bit surface.
// Every pixel of the surface can have a block of Scale x Scale pixels, which is only shown as long as the surface still
// has the value that was drawn together with the block: anything drawn on top of it hides the block by itself.
class HdLayer {
public:
	HdLayer(int32_t width, int32_t height);

	static int32_t Scale; // 2 or 4, doesn't change anymore once there's a layer

	// What a pixel has
	static constexpr uint8_t Nothing = 0;
	static constexpr uint8_t Own = 1; // A block in Pixels
	static constexpr uint8_t Landscape = 2; // A block of the landscape, which is kept by HdLandscape

	static constexpr int32_t HazeLevels = 192;
	static constexpr int32_t FogLevels = 32;
	static constexpr uint8_t IsFogged = 0x80; // Added to the level of the fog: the pixel belongs to the map and isn't something in front of it

	const int32_t Width; // Of the surface
	const int32_t Height;

	std::vector<uint8_t> Pixels; // (Scale * Width) * (Scale * Height)
	std::vector<uint8_t> Expected; // Width * Height
	std::vector<uint8_t> Valid; // Width * Height

	// The game makes the landscape darker in the distance, and later everything that no unit can see at the moment.
	// Rows of the tables of HdLandscape, 0: the colors stay as they are
	std::vector<uint8_t> Haze; // Only for Landscape
	std::vector<uint8_t> Fog;

	// The position of the upper left corner of the surface on the landscape
	struct View {
		int32_t X = 0;
		int32_t Y = 0;
		uint32_t Generation = 0; // 0: there's no landscape

		bool operator==(const View& other) const { return X == other.X && Y == other.Y && Generation == other.Generation; }
	};
	View LandscapeView;

	// Area that can have blocks, right and bottom are exclusive
	RECT Bounds;

	bool IsEmpty() const { return Bounds.left >= Bounds.right || Bounds.top >= Bounds.bottom; }
	void Include(int32_t left, int32_t top, int32_t right, int32_t bottom);
	void Clear(const RECT& rectangle);

	// Forgets the pixels that show another part of the landscape, there can only be one
	void SetLandscapeView(const View& view);

	// Forgets the blocks within the rectangle that something else has been drawn over
	void RemoveOverwritten(const uint8_t* surfaceBuffer, int32_t stride, const RECT& rectangle);

	void CopyFrom(const HdLayer& source, const RECT& sourceRectangle, int32_t left, int32_t top);

	// Call this after CopyFrom, when the game has changed the colors while it copied the pixels. A pitch of 0 is the same value for everything
	void SetFog(const RECT& rectangle, const uint8_t* fog, int32_t fogPitch, const uint8_t* source, int32_t sourcePitch, const uint8_t* result, int32_t resultPitch);

	// The same for a part of the map without fog
	void SetClear(const RECT& rectangle);

	// If there's any pixel with a block of its own
	static bool HasOwn(const uint8_t* valid, int32_t count);

	uint8_t* GetBlock(int32_t x, int32_t y) { return &Pixels[((size_t)y * Scale * Width + x) * Scale]; }
	const uint8_t* GetBlock(int32_t x, int32_t y) const { return &Pixels[((size_t)y * Scale * Width + x) * Scale]; }
	int32_t GetStride() const { return Width * Scale; }

private:
	void Move(const RECT& sourceRectangle, int32_t left, int32_t top);
};
