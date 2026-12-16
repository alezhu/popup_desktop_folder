#include "TestHarness.h"
#include "DesktopViewTests.h"
#include "LayoutEngineTests.h"
#include "AppSettingsTests.h"
#include "LocalizationTests.h"
#include "FolderContentsTests.h"
#include "IconCacheTests.h"
#include "RoundedRectMaskTests.h"

#include <cstdio>

int wmain()
{
	std::printf("========================================\n");
	std::printf("   PopupDesktopFolders Test Suite       \n");
	std::printf("========================================\n\n");

	runDesktopViewTests();
	std::printf("\n");
	runLayoutEngineTests();
	std::printf("\n");

	runAppSettingsTests();
	std::printf("\n");

	runLocalizationTests();
	std::printf("\n");

	runFolderContentsTests();
	std::printf("\n");

	runIconCacheTests();
	std::printf("\n");
	runRoundedRectMaskTests();
	std::printf("\n");

	std::printf("========================================\n");
	std::printf("Total: %d checks, %d failures\n", ::TestHarness::g_checks, ::TestHarness::g_failures);
	std::printf("========================================\n");

	return ::TestHarness::g_failures == 0 ? 0 : 1;
}
