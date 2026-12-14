#pragma once

#include <windows.h>
#include <string>

#include "AppSettings.h"
#include "Localization.h"

class CApp
{
public:
	static CApp& getInstance();

	int start(HINSTANCE hInstance);
	HINSTANCE handle() const;
	Settings& settings();
	const Localization& localization() const;
	// Reloads the UI strings for the language currently stored in
	// m_settings (the Localization object identity is stable, so
	// references held by dialogs stay valid).
	void reloadLocalization();

	CApp(const CApp&) = delete;
	CApp& operator=(const CApp&) = delete;

private:
	CApp() = default;

	HINSTANCE m_hInstance = nullptr;
	Settings m_settings{};
	Localization m_localization = DefaultLocalization();
};
