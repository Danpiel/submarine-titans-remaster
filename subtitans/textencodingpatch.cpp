#include "subtitans.h"
#include "importtable.h"
#include "textencodingpatch.h"

namespace TextEncoding {
	static uint32_t CodePage = 0;

	static std::wstring ToWide(const char* text, int length)
	{
		if (text == nullptr)
			return std::wstring();

		if (length < 0)
			length = (int)strlen(text);

		if (length == 0)
			return std::wstring();

		std::wstring result((size_t)length, L'\0'); // Single byte code pages never need more
		const int written = MultiByteToWideChar(CodePage, 0, text, length, &result[0], length);
		result.resize(written > 0 ? written : 0);
		return result;
	}

	static wchar_t ToWide(UINT character)
	{
		const char narrow = (char)character;
		wchar_t wide = L'?';
		MultiByteToWideChar(CodePage, 0, &narrow, 1, &wide, 1);
		return wide;
	}

	static int WINAPI LoadStringReplacement(HINSTANCE instance, UINT id, LPSTR buffer, int bufferSize)
	{
		// A size of zero makes LoadStringW return a pointer to the resource itself
		const wchar_t* resource = nullptr;
		const int length = LoadStringW(instance, id, (LPWSTR)&resource, 0);

		if (buffer == nullptr || bufferSize <= 0)
			return 0;

		buffer[0] = '\0';
		if (length <= 0 || resource == nullptr)
			return 0;

		const int copied = WideCharToMultiByte(CodePage, 0, resource, min(length, bufferSize - 1), buffer, bufferSize - 1, nullptr, nullptr);
		buffer[copied] = '\0';
		return copied;
	}

	static BOOL WINAPI TextOutReplacement(HDC deviceContext, int x, int y, LPCSTR text, int length)
	{
		const std::wstring wide = ToWide(text, length);
		return TextOutW(deviceContext, x, y, wide.c_str(), (int)wide.length());
	}

	static BOOL WINAPI GetTextExtentPoint32Replacement(HDC deviceContext, LPCSTR text, int length, LPSIZE size)
	{
		const std::wstring wide = ToWide(text, length);
		return GetTextExtentPoint32W(deviceContext, wide.c_str(), (int)wide.length(), size);
	}

	static BOOL WINAPI GetCharWidth32Replacement(HDC deviceContext, UINT first, UINT last, LPINT widths)
	{
		for (UINT character = first; character <= last; ++character)
		{
			const wchar_t wide = ToWide(character);
			if (!GetCharWidth32W(deviceContext, wide, wide, &widths[character - first]))
				return FALSE;
		}

		return TRUE;
	}

	static BOOL WINAPI GetCharABCWidthsReplacement(HDC deviceContext, UINT first, UINT last, LPABC widths)
	{
		for (UINT character = first; character <= last; ++character)
		{
			const wchar_t wide = ToWide(character);
			if (!GetCharABCWidthsW(deviceContext, wide, wide, &widths[character - first]))
				return FALSE;
		}

		return TRUE;
	}

	static int WINAPI DrawTextReplacement(HDC deviceContext, LPSTR text, int length, LPRECT rectangle, UINT format)
	{
		const std::wstring wide = ToWide(text, length);
		return DrawTextW(deviceContext, wide.c_str(), (int)wide.length(), rectangle, format & ~DT_MODIFYSTRING);
	}

	static int WINAPI MessageBoxReplacement(HWND window, LPCSTR text, LPCSTR caption, UINT type)
	{
		return MessageBoxW(window, ToWide(text, -1).c_str(), caption ? ToWide(caption, -1).c_str() : nullptr, type);
	}

	// Windows ships its bitmap fonts for every script, but only registers the ones of the system locale.
	// The game uses "Small Fonts" and "System", their Cyrillic versions are made available to this process only.
	static void AddBitmapFonts()
	{
		if (CodePage != 1251)
			return;

		wchar_t windowsPath[MAX_PATH];
		const UINT length = GetSystemWindowsDirectoryW(windowsPath, MAX_PATH);
		if (length == 0 || length >= MAX_PATH)
			return;

		for (const wchar_t* fileName : { L"\\Fonts\\smaller.fon", L"\\Fonts\\vgasysr.fon" })
		{
			const std::wstring path = std::wstring(windowsPath) + fileName;
			if (AddFontResourceExW(path.c_str(), FR_PRIVATE, nullptr) == 0)
				GetLogger()->Warning("%s %s %ls\n", __FUNCTION__, "failed to add", path.c_str());
		}
	}

	static HFONT WINAPI CreateFontIndirectReplacement(const LOGFONTA* description)
	{
		static std::once_flag fontsAdded;
		std::call_once(fontsAdded, AddBitmapFonts);

		LOGFONTA result = *description;

		CHARSETINFO information;
		if ((result.lfCharSet == ANSI_CHARSET || result.lfCharSet == DEFAULT_CHARSET)
			&& TranslateCharsetInfo((DWORD*)(DWORD_PTR)CodePage, &information, TCI_SRCCODEPAGE))
			result.lfCharSet = (BYTE)information.ciCharset;

		return CreateFontIndirectA(&result);
	}

	// File names and registry values. Paths that Windows gave to the game are in the system code page,
	// names typed in the game are in the code page of the game. With a UTF-8 system locale they can be told apart.
	static std::wstring ToWideName(const char* text, int length = -1)
	{
		if (text == nullptr)
			return std::wstring();

		if (length < 0)
			length = (int)strlen(text);

		if (length > 0 && GetACP() == CP_UTF8)
		{
			const int needed = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, length, nullptr, 0);
			if (needed > 0)
			{
				std::wstring result((size_t)needed, L'\0');
				MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, length, &result[0], needed);
				return result;
			}
		}

		return ToWide(text, length);
	}

	static std::string FromWideName(const wchar_t* text, int length = -1)
	{
		if (length < 0)
			length = (int)wcslen(text);

		if (length == 0)
			return std::string();

		std::string result((size_t)length, '\0');
		BOOL lossy = FALSE;
		int written = WideCharToMultiByte(CodePage, WC_NO_BEST_FIT_CHARS, text, length, &result[0], length, nullptr, &lossy);
		if (written > 0 && !lossy)
			return result;

		// Not a name the game can spell, leave it to the system code page
		written = WideCharToMultiByte(CP_ACP, 0, text, length, nullptr, 0, nullptr, nullptr);
		result.assign((size_t)written, '\0');
		if (written > 0)
			WideCharToMultiByte(CP_ACP, 0, text, length, &result[0], written, nullptr, nullptr);
		return result;
	}

	static HANDLE WINAPI CreateFileReplacement(LPCSTR fileName, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES security, DWORD disposition, DWORD flags, HANDLE templateFile)
	{
		return CreateFileW(ToWideName(fileName).c_str(), access, share, security, disposition, flags, templateFile);
	}

	static BOOL WINAPI DeleteFileReplacement(LPCSTR fileName) { return DeleteFileW(ToWideName(fileName).c_str()); }
	static BOOL WINAPI MoveFileReplacement(LPCSTR from, LPCSTR to) { return MoveFileW(ToWideName(from).c_str(), ToWideName(to).c_str()); }
	static DWORD WINAPI GetFileAttributesReplacement(LPCSTR fileName) { return GetFileAttributesW(ToWideName(fileName).c_str()); }
	static BOOL WINAPI SetFileAttributesReplacement(LPCSTR fileName, DWORD attributes) { return SetFileAttributesW(ToWideName(fileName).c_str(), attributes); }
	static BOOL WINAPI CreateDirectoryReplacement(LPCSTR path, LPSECURITY_ATTRIBUTES security) { return CreateDirectoryW(ToWideName(path).c_str(), security); }
	static BOOL WINAPI RemoveDirectoryReplacement(LPCSTR path) { return RemoveDirectoryW(ToWideName(path).c_str()); }
	static HANDLE WINAPI FindFirstChangeNotificationReplacement(LPCSTR path, BOOL subtree, DWORD filter) { return FindFirstChangeNotificationW(ToWideName(path).c_str(), subtree, filter); }

	static void CopyFindData(const WIN32_FIND_DATAW& from, WIN32_FIND_DATAA* to)
	{
		to->dwFileAttributes = from.dwFileAttributes;
		to->ftCreationTime = from.ftCreationTime;
		to->ftLastAccessTime = from.ftLastAccessTime;
		to->ftLastWriteTime = from.ftLastWriteTime;
		to->nFileSizeHigh = from.nFileSizeHigh;
		to->nFileSizeLow = from.nFileSizeLow;
		to->dwReserved0 = from.dwReserved0;
		to->dwReserved1 = from.dwReserved1;
		strncpy_s(to->cFileName, FromWideName(from.cFileName).c_str(), _TRUNCATE);
		strncpy_s(to->cAlternateFileName, FromWideName(from.cAlternateFileName).c_str(), _TRUNCATE);
	}

	static HANDLE WINAPI FindFirstFileReplacement(LPCSTR fileName, LPWIN32_FIND_DATAA result)
	{
		WIN32_FIND_DATAW data;
		HANDLE handle = FindFirstFileW(ToWideName(fileName).c_str(), &data);
		if (handle != INVALID_HANDLE_VALUE)
			CopyFindData(data, result);

		return handle;
	}

	static BOOL WINAPI FindNextFileReplacement(HANDLE handle, LPWIN32_FIND_DATAA result)
	{
		WIN32_FIND_DATAW data;
		if (!FindNextFileW(handle, &data))
			return FALSE;

		CopyFindData(data, result);
		return TRUE;
	}

	static DWORD WINAPI GetFullPathNameReplacement(LPCSTR fileName, DWORD bufferSize, LPSTR buffer, LPSTR* filePart)
	{
		const std::wstring name = ToWideName(fileName);
		std::wstring wide(MAX_PATH, L'\0');
		DWORD length = GetFullPathNameW(name.c_str(), (DWORD)wide.size(), &wide[0], nullptr);
		if (length > wide.size())
		{
			wide.resize(length);
			length = GetFullPathNameW(name.c_str(), (DWORD)wide.size(), &wide[0], nullptr);
		}

		if (length == 0)
			return 0;

		const std::string narrow = FromWideName(wide.c_str(), (int)length);
		if (buffer == nullptr || bufferSize <= narrow.size())
			return (DWORD)narrow.size() + 1;

		memcpy(buffer, narrow.c_str(), narrow.size() + 1);
		if (filePart != nullptr)
		{
			char* separator = strrchr(buffer, '\\');
			*filePart = separator != nullptr && separator[1] != '\0' ? separator + 1 : nullptr;
		}

		return (DWORD)narrow.size();
	}

	static bool IsRegistryText(DWORD type) { return type == REG_SZ || type == REG_EXPAND_SZ; }

	static LSTATUS WINAPI RegQueryValueExReplacement(HKEY key, LPCSTR valueName, LPDWORD reserved, LPDWORD type, LPBYTE data, LPDWORD dataSize)
	{
		const std::wstring name = ToWideName(valueName);
		const wchar_t* wideName = valueName != nullptr ? name.c_str() : nullptr;

		DWORD valueType = 0;
		DWORD byteCount = 0;
		LSTATUS status = RegQueryValueExW(key, wideName, nullptr, &valueType, nullptr, &byteCount);
		if (status != ERROR_SUCCESS || dataSize == nullptr || !IsRegistryText(valueType))
			return RegQueryValueExW(key, wideName, reserved, type, data, dataSize);

		std::wstring wide(byteCount / sizeof(wchar_t), L'\0');
		if (!wide.empty())
		{
			status = RegQueryValueExW(key, wideName, nullptr, &valueType, (LPBYTE)&wide[0], &byteCount);
			if (status != ERROR_SUCCESS)
				return status;

			wide.resize(byteCount / sizeof(wchar_t));
		}

		const std::string narrow = FromWideName(wide.c_str(), (int)wide.size());
		if (type != nullptr)
			*type = valueType;

		const DWORD available = *dataSize;
		*dataSize = (DWORD)narrow.size();
		if (data == nullptr)
			return ERROR_SUCCESS;
		if (available < narrow.size())
			return ERROR_MORE_DATA;

		memcpy(data, narrow.data(), narrow.size());
		return ERROR_SUCCESS;
	}

	static LSTATUS WINAPI RegSetValueExReplacement(HKEY key, LPCSTR valueName, DWORD reserved, DWORD type, const BYTE* data, DWORD dataSize)
	{
		const std::wstring name = ToWideName(valueName);
		const wchar_t* wideName = valueName != nullptr ? name.c_str() : nullptr;
		if (!IsRegistryText(type) || data == nullptr)
			return RegSetValueExW(key, wideName, reserved, type, data, dataSize);

		const std::wstring wide = ToWideName((const char*)data, (int)dataSize);
		return RegSetValueExW(key, wideName, reserved, type, (const BYTE*)wide.data(), (DWORD)(wide.size() * sizeof(wchar_t)));
	}

	struct Import {
		const char* Library;
		const char* Name;
		void* Replacement;
	};

	static const Import Imports[] = {
		{ "USER32.dll", "LoadStringA", (void*)LoadStringReplacement },
		{ "USER32.dll", "DrawTextA", (void*)DrawTextReplacement },
		{ "USER32.dll", "MessageBoxA", (void*)MessageBoxReplacement },
		{ "GDI32.dll", "CreateFontIndirectA", (void*)CreateFontIndirectReplacement },
		{ "GDI32.dll", "TextOutA", (void*)TextOutReplacement },
		{ "GDI32.dll", "GetTextExtentPoint32A", (void*)GetTextExtentPoint32Replacement },
		{ "GDI32.dll", "GetCharWidth32A", (void*)GetCharWidth32Replacement },
		{ "GDI32.dll", "GetCharABCWidthsA", (void*)GetCharABCWidthsReplacement },
		{ "KERNEL32.dll", "CreateFileA", (void*)CreateFileReplacement },
		{ "KERNEL32.dll", "DeleteFileA", (void*)DeleteFileReplacement },
		{ "KERNEL32.dll", "MoveFileA", (void*)MoveFileReplacement },
		{ "KERNEL32.dll", "GetFileAttributesA", (void*)GetFileAttributesReplacement },
		{ "KERNEL32.dll", "SetFileAttributesA", (void*)SetFileAttributesReplacement },
		{ "KERNEL32.dll", "CreateDirectoryA", (void*)CreateDirectoryReplacement },
		{ "KERNEL32.dll", "RemoveDirectoryA", (void*)RemoveDirectoryReplacement },
		{ "KERNEL32.dll", "FindFirstFileA", (void*)FindFirstFileReplacement },
		{ "KERNEL32.dll", "FindNextFileA", (void*)FindNextFileReplacement },
		{ "KERNEL32.dll", "FindFirstChangeNotificationA", (void*)FindFirstChangeNotificationReplacement },
		{ "KERNEL32.dll", "GetFullPathNameA", (void*)GetFullPathNameReplacement },
		{ "ADVAPI32.dll", "RegQueryValueExA", (void*)RegQueryValueExReplacement },
		{ "ADVAPI32.dll", "RegSetValueExA", (void*)RegSetValueExReplacement },
	};
}

TextEncodingPatch::TextEncodingPatch(uint32_t codePage)
	: CodePage(codePage)
{
	GetLogger()->Informational("Constructing %s\n", __func__);
}

TextEncodingPatch::~TextEncodingPatch()
{
	GetLogger()->Informational("Destructing %s\n", __func__);
}

bool TextEncodingPatch::Validate()
{
	CPINFO information;
	return GetCPInfo(CodePage, &information) && information.MaxCharSize == 1;
}

bool TextEncodingPatch::Apply()
{
	GetLogger()->Informational("%s %u\n", __FUNCTION__, CodePage);

	TextEncoding::CodePage = CodePage;
	for (const auto& import : TextEncoding::Imports)
	{
		if (!ImportTable::Replace(import.Library, import.Name, import.Replacement))
		{
			GetLogger()->Error("%s %s %s\n", __FUNCTION__, "failed to replace", import.Name);
			return false;
		}
	}

	return true;
}
