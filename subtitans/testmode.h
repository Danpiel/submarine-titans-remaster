#pragma once
#include <functional>

// Lets a script play the game without disturbing whoever uses the computer. Never active for a player:
// the environment variable SUBTITANS_TEST has to name the folder for the pictures.
// The window of the game stays hidden, the picture is drawn outside of the screen, there is no sound,
// and the input consists of the window messages the script posts.
namespace TestMode {
	constexpr UINT CaptureMessage = WM_APP + 0x53; // wParam: number of the picture, saved as shot<number>.bmp
	constexpr LPARAM FocusMark = 0x5453; // lParam of a WM_ACTIVATEAPP of the script: the game behaves as if it had lost or got the focus
	constexpr WPARAM WindowPositionMark = 0x8000; // wParam of a WM_MOUSEMOVE of the script: a place in the window as for a player, not one in the picture of the game
	constexpr const char* WindowClassName = "SubTitansTest"; // The game looks for its own window class to prevent running twice

	bool IsActive();
	void HideMessages(); // To the log, from the start on
	bool Apply();
	void ReplaceScreenSize(int32_t& width, int32_t& height); // With SUBTITANS_TEST_SCREEN, for example 3440x1440

	HWND CreateGameWindow(DWORD exStyle, LPCSTR className, LPCSTR title, DWORD style, int width, int height, HWND parent, HMENU menu, HINSTANCE instance, LPVOID parameter);
	int GetRenderWindowPosition();

	void OnKey(WPARAM key, bool isPressed);
	void SetFocus(bool hasFocus);
	bool HasFocus();
	void RequestCapture(uint32_t number);

	// Render thread, before the buffers are swapped. The same picture is saved twice, first without the HD pixels
	void SaveRequestedCapture(const std::function<void(bool)>& draw);
}
