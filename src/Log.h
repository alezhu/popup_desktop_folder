#pragma once

#include <windows.h>
#include <cstdarg>
#include <cstdio>

// Optional diagnostic logging to %TEMP%\PopupDesktopFolders.log.
// Compiled in only for Debug builds; a no-op in Release.
inline void DebugLog(const wchar_t* format, ...)
{
#ifdef _DEBUG
	WCHAR buffer[1024] = {};
	va_list args;
	va_start(args, format);
	_vsnwprintf_s(buffer, ARRAYSIZE(buffer), _TRUNCATE, format, args);
	va_end(args);

	WCHAR tempPath[MAX_PATH] = {};
	if (GetTempPathW(ARRAYSIZE(tempPath), tempPath) == 0)
	{
		return;
	}
	WCHAR logPath[MAX_PATH] = {};
	wsprintfW(logPath, L"%sPopupDesktopFolders.log", tempPath);

	HANDLE file = CreateFileW(logPath, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
		nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE)
	{
		return;
	}
	DWORD written = 0;
	char utf8[2048] = {};
	const int utf8Length = WideCharToMultiByte(CP_UTF8, 0, buffer, -1, utf8, static_cast<int>(sizeof(utf8)), nullptr, nullptr);
	if (utf8Length > 0)
	{
		WriteFile(file, utf8, static_cast<DWORD>(utf8Length - 1), &written, nullptr);
		const char* newline = "\r\n";
		WriteFile(file, newline, 2, &written, nullptr);
	}
	CloseHandle(file);
#else
	(void)format;
#endif
}
