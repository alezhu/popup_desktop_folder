#pragma once

#include "targetver.h"
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN             // Exclude rarely-used stuff from Windows headers
#endif
#ifndef NOMINMAX
#define NOMINMAX                        // Don't let windows.h define min/max macros
#endif
// Windows Header Files
#include <windows.h>
// ATL Header Files
#include <commctrl.h>
#include <atlbase.h>
#include <atlwin.h>
#include <atlcomcli.h>

#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
