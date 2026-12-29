#pragma once
#include "patch.h"
#include "menumotion.h"
#include "menudots.h"
#include <cstdint>
#include <mutex>
#include <vector>

class Surface;
namespace Sprites { struct Frame; struct Image; }

// The game draws a menu in three steps: the background with its animations is on a surface of its own, a second one gets the buttons
// and the pointer on top of it, and the screen gets parts of that. This keeps a copy of the background, so the renderer can show pictures
// between two steps of the animations and continue the background to the left and the right on a wide screen, see menurenderer.h.
namespace MenuBackground {
	constexpr int32_t Width = 800; // All menus have this size
	constexpr int32_t Height = 600;

	// How a background fills a wide screen: its middle stays as it is, where the buttons are, and from there on everything gets larger towards
	// the left and the right, like in the picture of a wide lens. Nothing has to be invented this way
	struct SideView {
		float CenterY = 300.f; // This height stays where it is
		float Start = 0.f; // Distance from the middle where it starts, in pixels
		float Ramp = 250.f; // From there to the full enlargement
		float Upwards = 1.f; // How much of the enlargement also goes up and down, 1: straight lines to the middle stay straight
		float LeftEdge = 0.f; // Columns of the picture that are damaged
		float RightEdge = 0.f;
		bool HasSprites = false; // Its moving parts are sprites on top of it, see OnDrawSprite
		float Label[4] = {}; // Left, top, right, bottom of a text that would be hard to read because something bright gets behind it. It gets a soft shadow
	};

	struct Change {
		MenuMotion::Area Area;
		bool IsStep; // Of an animation, a Step follows. Otherwise it's shown at once
	};

	// See State::Drawn
	constexpr uint8_t Opaque = 1;
	constexpr uint8_t Shaded = 2;

	// The movement between two pictures of an animation
	struct Step {
		MenuMotion::Area Area = {}; // In pixels
		double Start = 0.; // See Now
		double Period = 0.; // Until the next step, in milliseconds
		MenuMotion::Area Cells = {}; // Of the area
		std::vector<MenuMotion::Vector> Vectors; // Of the cells
		bool IsCut = false; // Nothing in between, the new picture replaces the old one in the middle of the step
		std::vector<uint8_t> Moving; // 255 for everything that isn't something in front of the scene. Empty when it's the same as before
		MenuMotion::Area DotArea = {}; // Of the whole scene, the last one of its steps has the dots
		std::vector<MenuDots::Path> Dots; // The renderer takes them out of the pictures and draws them itself
	};

	// A window that the background can be seen through, the table has the color for every color behind it
	struct Glass {
		MenuMotion::Area Area;
		uint8_t Table[256];
	};

	struct State {
		uint32_t Generation = 0; // Another one is another background, 0: there's none
		SideView Sides;
		std::vector<uint8_t> Pixels; // Width * Height
		bool HasHd = false;
		std::vector<uint8_t> HdPixels; // The high resolution blocks as in HdLayer
		std::vector<uint16_t> States; // 1 for a pixel with a block
		std::vector<uint8_t> OlderPixels; // Before the last change, the screen can be one step behind
		std::vector<uint8_t> OlderHdPixels;
		std::vector<uint16_t> OlderStates;
		std::vector<uint16_t> Covered; // The high resolution pixels of each block that are in front of the background, a bit for each one, see Drawn
		std::vector<uint8_t> Drawn; // What is known to be in front of the background, it can have the same color: 0, Opaque or Shaded
		std::vector<Glass> Glasses; // All that were drawn in front of this background, not all of them have to be there anymore
		std::vector<Change> Changes; // Since the renderer has looked
		std::vector<Step> Steps;
		std::vector<uint8_t> Moving; // As in Step, all of them together
		float Brightness[256] = {}; // Of the colors, set by the renderer
	};

	// The game writes into it, the renderer reads it
	extern std::mutex Mutex;
	extern State Shared;

	double Now(); // Milliseconds

	void Enable(bool isWide, bool isSmooth);
	bool IsEnabled();
	bool IsWide();

	// The game is about to copy pixels to a surface, the high resolution blocks are there already
	void BeforeCopy(Surface* target, int32_t x, int32_t y, int32_t width, int32_t height, const uint8_t* pixels, int32_t stride);

	// The game has drawn the next picture of an animation. It also writes titles and draws windows on the surface of the background,
	// they belong to the menu like the buttons and have to stay straight
	void OnAnimation(Surface* target, int32_t x, int32_t y, int32_t width, int32_t height);

	// A sprite. The moving parts of the briefing rooms are drawn after the background is there, on the surface that gets the buttons
	void OnDrawSprite(Surface* target, int32_t x, int32_t y, int32_t width, int32_t height, const Sprites::Frame* frame, int32_t frameX, int32_t frameY, const Sprites::Image* detailed = nullptr);

	// A bitmap that lets the pixels with the colors of the key and the shade through, -1: there's none
	void OnDrawBitmap(Surface* target, int32_t x, int32_t y, int32_t width, int32_t height, const uint8_t* pixels, int32_t stride, int32_t key, int32_t shade, const uint16_t* covered = nullptr);

	// One surface gets a part of another one, usually to remove what has been drawn there
	void OnRestore(Surface* target, const Surface* source, int32_t x, int32_t y, int32_t width, int32_t height);

	// The game has made a part of a surface darker for a window
	void OnShade(Surface* target, int32_t x, int32_t y, int32_t width, int32_t height, const uint8_t* table, const uint8_t* pixels, int32_t stride, int32_t shade);

	void OnDestroy(const Surface* surface);
}

// Finds the background without the high resolution interface, which has its own hooks at these places
class MenuBackgroundPatch : public Patch {
public:
	MenuBackgroundPatch();

	bool Validate() override;
	bool Apply() override;

	const wchar_t* ErrorMessage() override { return L"Failed to apply the menu background patch"; }

	unsigned long CopyAddress; // destination, pitch, source, pitch, width, height
	unsigned long DrawAnimationAddress; // Unpacks the next picture of an animation into a surface or a bitmap
	unsigned long DrawSpriteAddress; // destination, pitch, frame, x, y, width, height, table, mask, ...
	unsigned long CopyWithShadeAddress; // destination, pitch, source, pitch, width, height, table, key of the shade, key
};
