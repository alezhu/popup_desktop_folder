#pragma once

#include <windows.h>
#include <cstring>
#include <string>
#include <vector>

#ifndef VERSION_STRING
#define VERSION_STRING "0.0.0"
#endif

// Retrieves the version string from the running executable's version
// resource (file properties). Falls back to VERSION_STRING.
inline std::wstring GetExecutableVersionString()
{
	WCHAR modulePath[MAX_PATH] = {};
	if (GetModuleFileNameW(nullptr, modulePath, ARRAYSIZE(modulePath)) > 0)
	{
		DWORD dummy = 0;
		const DWORD size = GetFileVersionInfoSizeW(modulePath, &dummy);
		if (size > 0)
		{
			std::vector<BYTE> data(size);
			if (GetFileVersionInfoW(modulePath, 0, size, data.data()))
			{
				VS_FIXEDFILEINFO* fileInfo = nullptr;
				UINT length = 0;
				if (VerQueryValueW(data.data(), L"\\", reinterpret_cast<LPVOID*>(&fileInfo), &length) &&
					fileInfo != nullptr && length >= sizeof(VS_FIXEDFILEINFO))
				{
					const int major = HIWORD(fileInfo->dwProductVersionMS);
					const int minor = LOWORD(fileInfo->dwProductVersionMS);
					const int patch = HIWORD(fileInfo->dwProductVersionLS);
					return std::to_wstring(major) + L"." + std::to_wstring(minor) + L"." + std::to_wstring(patch);
				}
			}
		}
	}
	return std::wstring(VERSION_STRING, VERSION_STRING + std::strlen(VERSION_STRING));
}
