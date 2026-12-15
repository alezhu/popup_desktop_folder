#include "pch.h"
#include "FolderContents.h"

#include <windows.h>
#include <shlwapi.h>
#include <algorithm>

bool EnumerateFolderContents(const std::wstring& folderPath, std::vector<FolderEntry>& entries,
	const FolderEnumerationOptions& options)
{
	entries.clear();

	std::wstring pattern = folderPath;
	if (!pattern.empty() && pattern.back() != L'\\' && pattern.back() != L'/')
	{
		pattern += L'\\';
	}
	pattern += L'*';

	WIN32_FIND_DATAW data{};
	HANDLE hFind = FindFirstFileW(pattern.c_str(), &data);
	if (hFind == INVALID_HANDLE_VALUE)
	{
		return false;
	}

	std::wstring base = folderPath;
	if (!base.empty() && base.back() != L'\\' && base.back() != L'/')
	{
		base += L'\\';
	}

	do
	{
		if (wcscmp(data.cFileName, L".") == 0 || wcscmp(data.cFileName, L"..") == 0)
		{
			continue;
		}
		if (!options.showHiddenFiles &&
			(data.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) != 0)
		{
			continue;
		}
		if (!options.showSystemFiles &&
			(data.dwFileAttributes & FILE_ATTRIBUTE_SYSTEM) != 0)
		{
			continue;
		}
		if (MatchesAnyExclusionPattern(data.cFileName, options.exclusionPatterns))
		{
			continue;
		}

		FolderEntry entry;
		entry.name = data.cFileName;
		entry.path = base + data.cFileName;
		entry.isDirectory = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
		entries.push_back(entry);
	}
	while (FindNextFileW(hFind, &data));

	FindClose(hFind);

	std::sort(entries.begin(), entries.end(), [](const FolderEntry& a, const FolderEntry& b)
	{
		if (a.isDirectory != b.isDirectory)
		{
			return a.isDirectory && !b.isDirectory;
		}
		const int comparison = StrCmpLogicalW(a.name.c_str(), b.name.c_str());
		if (comparison != 0)
		{
			return comparison < 0;
		}
		return _wcsicmp(a.name.c_str(), b.name.c_str()) < 0;
	});

	return true;
}
