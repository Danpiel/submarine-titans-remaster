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

	// The part of the window with the picture of the game. The mouse of the system stays where the player sees the
	// pointer, so it is still there after Alt+Tab, in whatever size the game draws its picture.
	static RECT GetPictureArea()
	{
		const int32_t left = max(Global::GetPadding(), 0);
		const int32_t width = max(min(Global::GetAspectRatioCompensatedWidth(), Global::MonitorWidth - left), 1);
		return { left, 0, left + width, max(Global::MonitorHeight, 1) };
	}

	static int32_t ToGame(int32_t position, int32_t start, int32_t end, int32_t size)
	{
		if (position >= end - 1)
			return size - 1; // The last pixel moves the map, also when several of the game share one of the screen

		return max(min((int32_t)((int64_t)(position - start) * size / (end - start)), size - 1), 0);
	}

	static std::mutex PointerMutex;
	static POINT Pointer = {}; // In the window
	static bool HasPointer = false;

	static void SetPointer(int32_t x, int32_t y)
	{
		const RECT area = GetPictureArea();
		Pointer = { x, y };
		HasPointer = true;

		const int32_t gameX = ToGame(x, area.left, area.right, Global::InternalWidth);
		const int32_t gameY = ToGame(y, area.top, area.bottom, Global::InternalHeight);
		Global::MouseInformation.x = gameX;

		// (BUG) Workaround for cursor issue when moving to 0, 0.
		// Requires further investigation.
		Global::MouseInformation.y = gameX == 0 && gameY == 0 ? 1 : gameY;
	}

	void MovePointer(int32_t x, int32_t y, WPARAM keys)
	{
		std::lock_guard<std::mutex> lock(PointerMutex);

		if (TestMode::IsActive() && !(keys & TestMode::WindowPositionMark))
		{
			const RECT area = GetPictureArea();
			x = area.left + ((2 * x + 1) * (area.right - area.left)) / (2 * max(Global::InternalWidth, 1));
			y = area.top + ((2 * y + 1) * (area.bottom - area.top)) / (2 * max(Global::InternalHeight, 1));
		}

		SetPointer(x, y);
	}

	void OnResolution()
	{
		std::lock_guard<std::mutex> lock(PointerMutex);
		if (HasPointer)
			SetPointer(Pointer.x, Pointer.y);
	}

	// The player may come back with the mouse far away, on another monitor or over the taskbar: at the edge of the
	// picture it would move the map, so it returns to where it has been
	static void ReturnPointer(const RECT& area)
	{
		POINT position = {};
		if (!GetCursorPos(&position) || PtInRect(&area, position))
			return;

		std::lock_guard<std::mutex> lock(PointerMutex);
		if (!HasPointer)
			Pointer = { (area.left + area.right) / 2, (area.top + area.bottom) / 2 };

		SetCursorPos(max(min(Pointer.x, area.right - 1), area.left), max(min(Pointer.y, area.bottom - 1), area.top));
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
			const RECT area = GetPictureArea();
			if (TestMode::IsActive()) // The mouse belongs to the user
			{
				if (!isHeld || !EqualRect(&held, &area))
					GetLogger()->Informational("%s %i,%i %ix%i\n", __FUNCTION__, area.left, area.top, area.right - area.left, area.bottom - area.top);
			}
			else
			{
				if (!isHeld)
					ReturnPointer(area);

				if (!GetClipCursor(&current) || !EqualRect(&current, &area))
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
