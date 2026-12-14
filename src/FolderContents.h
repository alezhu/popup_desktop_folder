#pragma once

#include <string>
#include <vector>

struct FolderEntry
{
	std::wstring name;
	std::wstring path;
	bool isDirectory = false;
};

// Enumerates a folder for display: hidden items are skipped, folders
// come first, names are sorted naturally (logically) within a group.
bool EnumerateFolderContents(const std::wstring& folderPath, std::vector<FolderEntry>& entries);
