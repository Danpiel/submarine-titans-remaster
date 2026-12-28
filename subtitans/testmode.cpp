#include "subtitans.h"
#include "importtable.h"
#include "testmode.h"

#include <GL/glew.h>
#include <mmdeviceapi.h>
#include <audiopolicy.h>

#pragma comment(lib, "ole32.lib")

namespace TestMode {
	static std::atomic<int64_t> RequestedCapture = -1;
	static std::atomic<bool> Keys[256];
	static std::atomic<bool> IsFocused = true;

	static const std::wstring& GetFolder()
	{
		static const std::wstring folder = []() {
			wchar_t buffer[MAX_PATH] = {};
			const DWORD length = GetEnvironmentVariableW(L"SUBTITANS_TEST", buffer, MAX_PATH);
			return length < MAX_PATH ? std::wstring(buffer, length) : std::wstring();
		}();
		return folder;
	}

	bool IsActive()
	{
		static const bool isActive = !GetFolder().empty();
		return isActive;
	}

	// The default audio session of this process, everything the game plays belongs to it
	static bool Mute()
	{
		bool isMuted = false;
		IMMDeviceEnumerator* enumerator = nullptr;
		IMMDevice* device = nullptr;
		IAudioSessionManager* manager = nullptr;
		ISimpleAudioVolume* volume = nullptr;

		if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&enumerator))
			&& SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eRender, eMultimedia, &device))
			&& SUCCEEDED(device->Activate(__uuidof(IAudioSessionManager), CLSCTX_ALL, nullptr, (void**)&manager))
			&& SUCCEEDED(manager->GetSimpleAudioVolume(nullptr, FALSE, &volume))
			&& SUCCEEDED(volume->SetMute(TRUE, nullptr)))
		{
			BOOL state = FALSE;
			isMuted = SUCCEEDED(volume->GetMute(&state)) && state;
		}

		if (volume) volume->Release();
		if (manager) manager->Release();
		if (device) device->Release();
		if (enumerator) enumerator->Release();

		return isMuted;
	}

	static void MuteAndWait()
	{
		// A separate thread, as the game decides itself how COM is initialized on its own thread
		bool isMuted = false;
		std::thread([&isMuted]() {
			if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
				return;
			isMuted = Mute();
			CoUninitialize();
		}).join();

		GetLogger()->Informational("%s sound is %s\n", __FUNCTION__, isMuted ? "off" : "NOT off");
	}

	// The game turns every crash into an "Internal error", this tells where it was
	static LONG CALLBACK LogCrash(EXCEPTION_POINTERS* information)
	{
		static std::atomic<int> count = 0;
		const EXCEPTION_RECORD* record = information->ExceptionRecord;
		if ((record->ExceptionCode >> 30) != 3 || ++count > 8)
			return EXCEPTION_CONTINUE_SEARCH;

		const uint32_t base = (uint32_t)GetModuleHandleW(L"subtitans.dll");
		const CONTEXT* context = information->ContextRecord;
		GetLogger()->Error("%s %x at %x, access to %x, subtitans.dll at %x\n", __FUNCTION__, (unsigned int)record->ExceptionCode, (unsigned int)context->Eip,
			(unsigned int)(record->NumberParameters > 1 ? record->ExceptionInformation[1] : 0), base);

		// Everything on the stack that looks like code
		const uint32_t* stack = (const uint32_t*)context->Esp;
		for (int i = 0, found = 0; i < 400 && found < 24 && !IsBadReadPtr(stack + i, 4); ++i)
		{
			if ((stack[i] > 0x401000 && stack[i] < 0x79B000) || (stack[i] > base + 0x1000 && stack[i] < base + 0x60000))
			{
				GetLogger()->Error("%s stack %i: %x\n", __FUNCTION__, i, stack[i]);
				++found;
			}
		}

		return EXCEPTION_CONTINUE_SEARCH;
	}

	static BOOL WINAPI ShowWindowReplacement(HWND, int)
	{
		return FALSE; // The window stays hidden
	}

	static BOOL WINAPI SetForegroundWindowReplacement(HWND)
	{
		return TRUE;
	}

	static HWND WINAPI FindWindowReplacement(LPCSTR, LPCSTR)
	{
		return nullptr;
	}

	static SHORT WINAPI GetAsyncKeyStateReplacement(int key)
	{
		return key >= 0 && key < 256 && Keys[key] ? (SHORT)0x8000 : 0;
	}

	static int Answer(const char* title, const char* text, UINT type)
	{
		// Nobody is there to answer, and the window would appear in front of what the user is doing
		GetLogger()->Error("TestMode message '%s': %s\n", title, text);

		const UINT buttons = type & MB_TYPEMASK;
		return buttons == MB_YESNO || buttons == MB_YESNOCANCEL ? IDNO : buttons == MB_ABORTRETRYIGNORE ? IDABORT : IDOK;
	}

	static int WINAPI MessageBoxAReplacement(HWND, LPCSTR text, LPCSTR title, UINT type)
	{
		return Answer(title ? title : "", text ? text : "", type);
	}

	static int WINAPI MessageBoxWReplacement(HWND, LPCWSTR text, LPCWSTR title, UINT type)
	{
		char narrowTitle[256] = {};
		char narrowText[1024] = {};
		WideCharToMultiByte(CP_UTF8, 0, title ? title : L"", -1, narrowTitle, sizeof(narrowTitle) - 1, nullptr, nullptr);
		WideCharToMultiByte(CP_UTF8, 0, text ? text : L"", -1, narrowText, sizeof(narrowText) - 1, nullptr, nullptr);
		return Answer(narrowTitle, narrowText, type);
	}

	// The game finds its message function at run time and the library has messages too, so the function itself is replaced
	static void Redirect(const char* name, void* replacement)
	{
		uint8_t* function = (uint8_t*)GetProcAddress(GetModuleHandleW(L"user32.dll"), name);
		DWORD protection = 0;
		if (function == nullptr || !VirtualProtect(function, 5, PAGE_EXECUTE_READWRITE, &protection))
		{
			GetLogger()->Warning("%s %s can't be replaced\n", __FUNCTION__, name);
			return;
		}

		function[0] = 0xE9;
		*(int32_t*)(function + 1) = (int32_t)((uint8_t*)replacement - (function + 5));
		VirtualProtect(function, 5, protection, &protection);
		FlushInstructionCache(GetCurrentProcess(), function, 5);
	}

	void HideMessages()
	{
		AddVectoredExceptionHandler(1, LogCrash);

		SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX); // No windows of the system either
		Redirect("MessageBoxA", (void*)MessageBoxAReplacement);
		Redirect("MessageBoxW", (void*)MessageBoxWReplacement);
	}

	bool Apply()
	{
		GetLogger()->Informational("%s\n", __FUNCTION__);

		return ImportTable::Replace("USER32.dll", "ShowWindow", (void*)ShowWindowReplacement)
			&& ImportTable::Replace("USER32.dll", "SetForegroundWindow", (void*)SetForegroundWindowReplacement)
			&& ImportTable::Replace("USER32.dll", "FindWindowA", (void*)FindWindowReplacement)
			&& ImportTable::Replace("USER32.dll", "GetAsyncKeyState", (void*)GetAsyncKeyStateReplacement);
	}

	void ReplaceScreenSize(int32_t& width, int32_t& height)
	{
		wchar_t buffer[32] = {};
		int newWidth = 0;
		int newHeight = 0;
		const DWORD length = GetEnvironmentVariableW(L"SUBTITANS_TEST_SCREEN", buffer, 32);
		if (length > 0 && length < 32 && swscanf_s(buffer, L"%dx%d", &newWidth, &newHeight) == 2)
		{
			width = newWidth;
			height = newHeight;
		}
	}

	int GetRenderWindowPosition()
	{
		return GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN) + 100;
	}

	HWND CreateGameWindow(DWORD exStyle, LPCSTR className, LPCSTR title, DWORD style, int width, int height, HWND parent, HMENU menu, HINSTANCE instance, LPVOID parameter)
	{
		MuteAndWait();

		// The game draws relative to the position of its window, which is why it can't be moved away
		HWND window = CreateWindowExA((exStyle & ~WS_EX_TOPMOST) | WS_EX_NOACTIVATE, WindowClassName, title, style & ~WS_VISIBLE, 0, 0, width, height, parent, menu, instance, parameter);

		// The game waits until it is the active application
		PostMessageA(window, WM_ACTIVATEAPP, TRUE, 0);

		return window;
	}

	void OnKey(WPARAM key, bool isPressed)
	{
		Keys[key & 0xFF] = isPressed;
	}

	void SetFocus(bool hasFocus)
	{
		IsFocused = hasFocus;
	}

	bool HasFocus()
	{
		return IsFocused;
	}

	void RequestCapture(uint32_t number)
	{
		RequestedCapture = number;
	}

	static void Save(int64_t number, const wchar_t* suffix)
	{
		const int32_t width = Global::MonitorWidth;
		const int32_t height = Global::MonitorHeight;
		std::vector<uint8_t> pixels((size_t)width * height * 4);
		glReadBuffer(GL_BACK);
		glPixelStorei(GL_PACK_ALIGNMENT, 4);
		glReadPixels(0, 0, width, height, GL_BGRA, GL_UNSIGNED_BYTE, pixels.data());

		BITMAPINFOHEADER info = {};
		info.biSize = sizeof(info);
		info.biWidth = width;
		info.biHeight = height;
		info.biPlanes = 1;
		info.biBitCount = 32;
		info.biSizeImage = (DWORD)pixels.size();

		BITMAPFILEHEADER header = {};
		header.bfType = 0x4D42;
		header.bfOffBits = sizeof(header) + sizeof(info);
		header.bfSize = header.bfOffBits + info.biSizeImage;

		const std::wstring path = GetFolder() + L"\\shot" + std::to_wstring(number) + suffix + L".bmp";
		const std::wstring temporaryPath = path + L".part";
		HANDLE file = CreateFileW(temporaryPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE)
			return;

		DWORD written = 0;
		const bool isWritten = WriteFile(file, &header, sizeof(header), &written, nullptr)
			&& WriteFile(file, &info, sizeof(info), &written, nullptr)
			&& WriteFile(file, pixels.data(), info.biSizeImage, &written, nullptr);
		CloseHandle(file);

		if (isWritten) // The script never sees a half written picture
			MoveFileExW(temporaryPath.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
	}

	void SaveRequestedCapture(const std::function<void(bool)>& draw)
	{
		const int64_t number = RequestedCapture.exchange(-1);
		if (number < 0)
			return;

		// The script waits for the second one
		draw(false);
		Save(number, L"-plain");
		draw(true);
		Save(number, L"");
	}
}
