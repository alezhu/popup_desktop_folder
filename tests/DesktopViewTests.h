#pragma once

#include "TestHarness.h"

#include <windows.h>
#include <commctrl.h>
#include <cstdint>
#include <cstring>
#include <vector>

#include "../src/DesktopView.h"

namespace
{
template <typename T>
T ReadAt(const std::vector<unsigned char>& image, size_t offset)
{
	T value{};
	std::memcpy(&value, image.data() + offset, sizeof(value));
	return value;
}
} // namespace

inline void runDesktopViewTests()
{
	std::printf("DesktopView tests (remote LVITEMW layout)\n");

	constexpr std::uintptr_t kTextAddress = 0x00000269D0000ULL + 8192;
	constexpr int kIndex = 7;
	constexpr int kCapacity = 1024;

	// 64-bit target (x86 build under WOW64 against 64-bit Explorer):
	// 88-byte LVITEMW, pszText (8 bytes) at 24, cchTextMax at 32.
	{
		std::vector<unsigned char> image;
		CHECK(DesktopView::BuildRemoteLvItemText(8, kIndex, kTextAddress, kCapacity, image));
		CHECK_EQUAL(image.size(), static_cast<size_t>(88));
		CHECK_EQUAL(ReadAt<uint32_t>(image, 0), static_cast<uint32_t>(LVIF_TEXT));
		CHECK_EQUAL(ReadAt<int32_t>(image, 4), kIndex);
		CHECK_EQUAL(ReadAt<uint64_t>(image, 24), static_cast<uint64_t>(kTextAddress));
		CHECK_EQUAL(ReadAt<int32_t>(image, 32), kCapacity);
		// The padding before pszText and the tail must stay zeroed.
		CHECK_EQUAL(ReadAt<uint32_t>(image, 20), 0u);
		CHECK_EQUAL(ReadAt<uint64_t>(image, 40), 0ull);
		CHECK_EQUAL(ReadAt<uint64_t>(image, 80), 0ull);
	}

	// 32-bit target: 60-byte LVITEMW, pszText (4 bytes) at 20,
	// cchTextMax at 24, address truncated to 32 bits.
	{
		std::vector<unsigned char> image;
		CHECK(DesktopView::BuildRemoteLvItemText(4, kIndex, kTextAddress, kCapacity, image));
		CHECK_EQUAL(image.size(), static_cast<size_t>(60));
		CHECK_EQUAL(ReadAt<uint32_t>(image, 0), static_cast<uint32_t>(LVIF_TEXT));
		CHECK_EQUAL(ReadAt<int32_t>(image, 4), kIndex);
		CHECK_EQUAL(ReadAt<uint32_t>(image, 20), static_cast<uint32_t>(kTextAddress));
		CHECK_EQUAL(ReadAt<int32_t>(image, 24), kCapacity);
		CHECK_EQUAL(ReadAt<uint32_t>(image, 36), 0u);
		CHECK_EQUAL(ReadAt<uint32_t>(image, 56), 0u);
	}

	// Unsupported target pointer sizes are rejected, not guessed.
	{
		std::vector<unsigned char> image{ 1, 2, 3 };
		CHECK_FALSE(DesktopView::BuildRemoteLvItemText(0, kIndex, kTextAddress, kCapacity, image));
		CHECK(image.empty());
		CHECK_FALSE(DesktopView::BuildRemoteLvItemText(16, kIndex, kTextAddress, kCapacity, image));
	}
}
