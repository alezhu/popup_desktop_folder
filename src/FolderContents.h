#pragma once

#include <cwctype>
#include <string>
#include <vector>

struct FolderEntry
{
	std::wstring name;
	std::wstring path;
	bool isDirectory = false;
};

struct FolderEnumerationOptions
{
	// Entries with FILE_ATTRIBUTE_HIDDEN / FILE_ATTRIBUTE_SYSTEM are
	// skipped unless the matching flag is set (both off by default,
	// like Explorer).
	bool showHiddenFiles = false;
	bool showSystemFiles = false;
	// DOS-style wildcard patterns (`*`/`?`, case-insensitive) matched
	// against entry names; a matching entry is excluded. A pattern
	// without wildcards matches the exact name only.
	const std::vector<std::wstring>* exclusionPatterns = nullptr;
};

// Case-insensitive DOS wildcard match: `*` matches any run of
// characters, `?` matches a single character, everything else must
// match literally. Used for the exception patterns (e.g. `*.ico`,
// `.*`, or a plain name like `Thumbs.db`).
inline bool WildcardMatchCaseInsensitive(const std::wstring& pattern, const std::wstring& value)
{
	size_t p = 0;
	size_t v = 0;
	size_t starPattern = std::wstring::npos;
	size_t starValue = 0;
	while (v < value.size())
	{
		if (p < pattern.size() && pattern[p] == L'*')
		{
			starPattern = p++;
			starValue = v;
		}
		else if (p < pattern.size() &&
			(pattern[p] == L'?' ||
				std::towlower(pattern[p]) == std::towlower(value[v])))
		{
			++p;
			++v;
		}
		else if (starPattern != std::wstring::npos)
		{
			p = starPattern + 1;
			v = ++starValue;
		}
		else
		{
			return false;
		}
	}
	while (p < pattern.size() && pattern[p] == L'*')
	{
		++p;
	}
	return p == pattern.size();
}

inline bool MatchesAnyExclusionPattern(
	const std::wstring& name, const std::vector<std::wstring>* patterns)
{
	if (patterns == nullptr)
	{
		return false;
	}
	for (const std::wstring& pattern : *patterns)
	{
		if (!pattern.empty() && WildcardMatchCaseInsensitive(pattern, name))
		{
			return true;
		}
	}
	return false;
}

// Enumerates a folder for display: hidden/system items are skipped
// unless requested via options, entries matching an exclusion
// pattern are skipped, folders come first, names are sorted
// naturally (logically) within a group.
bool EnumerateFolderContents(const std::wstring& folderPath, std::vector<FolderEntry>& entries,
	const FolderEnumerationOptions& options = FolderEnumerationOptions{});
