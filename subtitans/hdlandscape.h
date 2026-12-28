#pragma once
#include "patch.h"
#include "hdlayer.h"
#include <functional>

// Draws the landscape a second time, in the resolution of the HdLayer and with the textures of hd\land.hdp.
// The game keeps its picture of the landscape in a buffer: when the camera moves, the buffer is moved and only the new edges are drawn.
// The copy made here does the same, but it's a ring: nothing has to be moved.
class Surface;

class HdLandscapePatch : public Patch {
public:
	HdLandscapePatch();
	virtual ~HdLandscapePatch();

	bool Validate() override;
	bool Apply() override;

	const wchar_t* ErrorMessage() override { return L"Failed to apply the HD landscape patch"; }

	// Calls that are replaced
	unsigned long DrawEverythingCallAddress; // Draws what's within the clip rectangle of the map
	unsigned long DrawEdgeCallAddresses[2];
	unsigned long DrawFaceCallAddress;
	unsigned long MoveCallAddress;
	unsigned long DrawDecorationCallAddresses[4]; // Plants, stones and their shadows, on the landscape
	unsigned long DrawDecorationOnSceneCallAddress;
	unsigned long DrawShadowCallAddress; // Of a boat, a polygon
	unsigned long AddHazeCallAddress; // Makes a copy of the upper part of the landscape, with the colors of the distance
	unsigned long CopyDarkCallAddress; // From one surface to the other, for the parts of the scene that can't be seen
	unsigned long CopyFogCallAddress; // The same with a value for every pixel

	unsigned long VerticesAddress; // Of the face that has been drawn: 3 times x, y, depth and light
	unsigned long TextureCoordinatesAddress; // 3 times u and v
	unsigned long PartlyShadedTableAddress;
	unsigned long FullyShadedTableAddress;
	bool LogDrawing; // Write what has been drawn to hd\land.txt
};

namespace HdLandscape {
	// The game copies a part of the landscape to a surface. False when the pixels don't belong to the landscape
	bool Show(HdLayer* layer, const RECT& destination, const uint8_t* source, int32_t pitch);

	// If the surface has the map and everything on it, before the fog of war is added. It's copied from there by several parts of the game
	bool IsScene(const Surface* surface);
	void ForgetScene(const Surface* surface); // It's about to be deleted

	// The block of a pixel of a surface the way it's shown, nullptr when it isn't there anymore. Stays the same until the next call
	const uint8_t* ReadBlock(const HdLayer& layer, int32_t x, int32_t y, int32_t* stride);

	// The same without the haze and whatever is in front of it: the color in the original resolution and the block, which is nullptr when it's missing
	bool ReadLandscape(const HdLayer& layer, int32_t x, int32_t y, uint8_t* color, const uint8_t** block, int32_t* stride);

	// What the game does with the colors of the landscape in the distance (the first HdLayer::HazeLevels rows) and in the fog of war.
	// The haze of a high resolution pixel is the one of the row minus a part of its position: x % 4 in even rows, 3 - x % 4 in odd ones
	constexpr int32_t TableRows = HdLayer::HazeLevels + HdLayer::FogLevels;

	// Render thread: brings its copy of the ring up to date.
	// The copy keeps the previous landscape as long as the picture still shows that one. False when it can't show the view
	struct Copy {
		uint32_t Generation = 0;
		int32_t Width = 0; // In high resolution pixels
		int32_t Height = 0;
		int32_t OffsetX = 0; // Of the view, always within the ring
		int32_t OffsetY = 0;
		uint32_t TablesVersion = 0;
	};
	typedef std::function<void(const uint8_t* pixels, int32_t stride, const RECT& area)> UploadFunction; // No pixels: the size has changed
	bool Update(const HdLayer::View& view, Copy* copy, const UploadFunction& upload);

	// Render thread: the tables, if they have changed. TableRows rows of 256 colors
	bool UpdateTables(Copy* copy, std::vector<uint8_t>* tables);
}
