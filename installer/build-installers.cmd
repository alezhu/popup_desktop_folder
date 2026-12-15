@echo off
setlocal

:: Builds both installers (x86 and x64) from the Release binaries in
:: bin\Release. Run "build.cmd release" first. Requires NSIS 3 (makensis).

cd /d "%~dp0.."

if not exist "bin\Release\PopupDesktopFolders.exe" (
    echo [ERROR] bin\Release\PopupDesktopFolders.exe not found. Run build.cmd release first.
    exit /b 1
)
if not exist "bin\Release\PopupDesktopFolders64.exe" (
    echo [ERROR] bin\Release\PopupDesktopFolders64.exe not found. Run build.cmd release first.
    exit /b 1
)
if not exist "bin\Release\locales\en.ini" (
    echo [ERROR] bin\Release\locales\en.ini not found. Run build.cmd release first.
    exit /b 1
)

set "MAKENSIS="
where makensis >nul 2>nul && set "MAKENSIS=makensis"
if not defined MAKENSIS if exist "C:\Program Files (x86)\NSIS\makensis.exe" set "MAKENSIS=C:\Program Files (x86)\NSIS\makensis.exe"
if not defined MAKENSIS (
    echo [ERROR] makensis not found. Install NSIS 3 and make sure makensis.exe is in PATH.
    exit /b 1
)

echo.
echo --- Building x86 installer ---
"%MAKENSIS%" /DARCH=x86 installer\installer.nsi
if errorlevel 1 (
    echo [ERROR] makensis failed for the x86 installer.
    exit /b 1
)

echo.
echo --- Building x64 installer ---
"%MAKENSIS%" /DARCH=x64 installer\installer.nsi
if errorlevel 1 (
    echo [ERROR] makensis failed for the x64 installer.
    exit /b 1
)

echo.
echo ========================================================
echo  Installers built:
for %%F in (installer\Popup-Desktop-Folders-Installer_*-x86.exe installer\Popup-Desktop-Folders-Installer_*-x64.exe) do echo   %%F
echo ========================================================

endlocal
exit /b 0
