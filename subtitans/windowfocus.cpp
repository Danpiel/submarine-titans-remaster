#include "subtitans.h"
#include "importtable.h"
#include "testmode.h"
#include "windowfocus.h"

namespace WindowFocus {
	static WNDPROC GameProc = nullptr; // What the game believes to be the message function of the window
	static std::atomic<bool> HasLeft = false;
	static bool IsUndelivered = false;
	static LPARAM LastParameter = 0;

	bool HasPlayerLeft()
	{
		return HasLeft;
	}

	void OnDelivered()
	{
		IsUndelivered = false;
	}

	static void OnActivate(bool isActive)
	{
		HasLeft = !isActive;

		// The keys and buttons are released in another window
		memset(&Global::KeyboardInformation, 0, sizeof(Global::_KeyboardInformation));
		Global::MouseInformation.lPressed = Global::KeyReleasedFlag;
		Global::MouseInformation.rPressed = Global::KeyReleasedFlag;
		Global::MouseInformation.mPressed = Global::KeyReleasedFlag;
		Global::MouseInformation.xPressed = Global::KeyReleasedFlag;

		HoldCursor();
	}

	static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
	{
		if (TestMode::IsActive())
		{
			if (message == TestMode::CaptureMessage)
				TestMode::RequestCapture((uint32_t)wParam);
			else if (message == WM_KEYDOWN || message == WM_KEYUP)
				TestMode::OnKey(wParam, message == WM_KEYDOWN);
			else if (message == WM_ACTIVATEAPP && lParam == TestMode::FocusMark)
				TestMode::SetFocus(wParam != 0);
			else if (message == WM_ACTIVATEAPP && wParam == 0)
				return 0; // The user does something else, that doesn't concern the test
		}

		switch (message)
		{
			case WM_ACTIVATEAPP:
				OnActivate(wParam != 0);
				IsUndelivered = true;
				LastParameter = lParam;
				break;
			case WM_ACTIVATE: // Gives the window the keyboard
			case WM_NCACTIVATE:
			case WM_MOUSEACTIVATE:
			case WM_NCHITTEST:
				// The game has no use for these, but its videos answer them with 0: no keyboard and no clicks after the return
				return DefWindowProcA(window, message, wParam, lParam);
			case WM_SYSCOMMAND:
				if ((wParam & 0xFFF0) == SC_KEYMENU)
					return 0; // Alt and F10 would wait for a choice in a menu the window doesn't have
				break;
			default:
				break;
		}

		return CallWindowProcA(GameProc, window, message, wParam, lParam);
	}

	static LONG WINAPI SetWindowLongReplacement(HWND window, int index, LONG value)
	{
		if (window != Global::GameWindow || index != GWL_WNDPROC || GameProc == nullptr)
			return SetWindowLongA(window, index, value);

		const LONG previous = (LONG)GameProc;
		GameProc = (WNDPROC)value;

		// The player left or came back during a video, which has just ended or is about to begin
		if (IsUndelivered)
		{
			IsUndelivered = false;
			PostMessageA(window, WM_ACTIVATEAPP, HasLeft ? FALSE : TRUE, LastParameter);
		}

		return previous;
	}

	void Attach(HWND window)
	{
		if (window != nullptr)
			GameProc = (WNDPROC)SetWindowLongA(window, GWL_WNDPROC, (LONG)WindowProc);
	}

	void HoldCursor()
	{
		static std::mutex mutex;
		static RECT held = {};
		static bool isHeld = false;

		std::lock_guard<std::mutex> lock(mutex);

		RECT current = {};
		if (Global::IsGameInFront())
		{
			// The mouse of the game uses the internal resolution
			const RECT area = { 0, 0, Global::InternalWidth, Global::InternalHeight };
			if (TestMode::IsActive()) // The mouse belongs to the user
			{
				if (!isHeld || !EqualRect(&held, &area))
					GetLogger()->Informational("%s %ix%i\n", __FUNCTION__, area.right, area.bottom);
			}
			else if (!GetClipCursor(&current) || !EqualRect(&current, &area))
			{
				ClipCursor(&area);
			}

			held = area;
			isHeld = true;
		}
		else if (isHeld)
		{
			isHeld = false;
			if (TestMode::IsActive())
				GetLogger()->Informational("%s free\n", __FUNCTION__);
			else if (GetClipCursor(&current) && EqualRect(&current, &held)) // Not the area of another program
				ClipCursor(nullptr);
		}
	}

	bool Apply()
	{
		return ImportTable::Replace("USER32.dll", "SetWindowLongA", (void*)SetWindowLongReplacement);
	}
}
