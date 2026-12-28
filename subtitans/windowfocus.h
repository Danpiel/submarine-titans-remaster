#pragma once

// What happens when the player leaves the game with Alt+Tab and comes back. The game replaces the message function
// of its window while it plays a video and then swallows these messages, so they are handled before the game sees them.
namespace WindowFocus {
	bool Apply();
	void Attach(HWND window); // The window of the game, as soon as it exists
	void OnDelivered(); // The game itself has got the last WM_ACTIVATEAPP

	bool HasPlayerLeft(); // For another program, the game must not come to the front on its own then
	void HoldCursor(); // Any thread, for every picture: the system frees the mouse whenever another window is activated
}
