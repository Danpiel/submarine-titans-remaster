#pragma once
#include "patch.h"
#include <cstdint>
#include <mutex>
#include <Windows.h>

class Surface;

// The panel, the bars and the windows of a mission always have the same size in pixels, which makes them tiny in a high resolution.
// This shows them larger while the map keeps its resolution. The game doesn't know about it: it draws everything where it always was, the
// renderer enlarges these parts of the picture afterwards, and the position of the mouse is translated back.
class InterfaceScalePatch : public Patch {
public:
	InterfaceScalePatch();
	virtual ~InterfaceScalePatch();

	bool Validate() override;
	bool Apply() override;

	const wchar_t* ErrorMessage() override { return L"Failed to apply the interface scale patch"; }

	// Places to change
	unsigned long ShowPictureCallAddress; // The finished picture is copied to the screen
	unsigned long DrawFrameCallAddress; // Draws a picture of the interface that is a sprite
	unsigned long DrawOwnCallAddress; // Same for those that have a function to draw them
	unsigned long BriefingDetourAddress; // The windows of the briefing have got their places

	// Functions of the game
	unsigned long DrawSpriteAddress;
	unsigned long SetClipAddress;
	unsigned long DrawTooltipAddress;
	unsigned long DrawMessageAddress;
	unsigned long DrawWindowAddress;
	unsigned long PlacePictureAddress;

	// Memory of the game
	unsigned long SceneAddress;
	unsigned long ScreenAddress;
	unsigned long ViewStateAddress;
	unsigned long CurrentScreenAddress;
	unsigned long CurrentPictureAddress;
	unsigned long CurrentFrameAddress;

	int Percent;
	bool LogParts;
};

namespace InterfaceScale {
	// A rectangle of the surface that is shown somewhere else on the screen, in another size
	struct Part {
		RECT Source;
		float X; // Where the upper left corner of the surface would be
		float Y;
		float Scale;
		int32_t Transparent; // Color that isn't shown, or None
		bool TakesMouse;
		POINT Original; // Where the upper left corner of the source is for the game
	};

	constexpr int32_t None = -1;
	constexpr int32_t MaxParts = 48;

	// From front to back. The map is shown wherever there's none of them
	struct Layout {
		int32_t Width; // Of the surface, there are no parts as long as it has another size
		int32_t Height;
		int32_t Count;
		Part Parts[MaxParts];
	};

	// Pictures that would leave something behind on the map aren't drawn on the surface but here. The renderer puts it below the surface
	constexpr int32_t LooseWidth = 1280;
	constexpr int32_t LooseHeight = 998;

	void Allow(); // Called by the renderer that can show it, before the game draws anything
	bool IsActive();

	// The renderer has to lock this while it copies the primary surface, the layout and the loose pictures
	extern std::mutex Mutex;
	const Layout& GetLayout();
	const Surface* GetLoose();

	// Where the game has to see the mouse. Returns whether the mouse has moved on the screen since the last picture
	bool TranslateMouse(int32_t* x, int32_t* y);
}
