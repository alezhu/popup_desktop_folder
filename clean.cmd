@echo off
setlocal enabledelayedexpansion

:: Clean PopupDesktopFolders build artifacts.
:: Default mode removes intermediate build directories and stray
:: intermediate files but preserves the ready binaries in bin\ and
:: the installers in installer\. Pass --all to remove those too.
:: Sources, .git, .idea, .agent and CMakeUserPresets.json are never touched.

set "ROOT=%~dp0"
set "FULL=0"
set "FAILED=0"

:parse_args
if "%~1"=="" goto :args_done
if /i "%~1"=="-h" goto :help
if /i "%~1"=="--help" goto :help
if /i "%~1"=="/help" goto :help
if "%~1"=="/?" goto :help
set "ARG_FULL=0"
if /i "%~1"=="--all" set "ARG_FULL=1"
if /i "%~1"=="/all" set "ARG_FULL=1"
if "!ARG_FULL!"=="1" (
    set "FULL=1"
    shift
    goto :parse_args
)
echo [ERROR] Unknown option: "%~1"
echo Usage: %~nx0 [--all]
endlocal
exit /b 1

:args_done
echo ========================================================
echo  Cleaning PopupDesktopFolders project artifacts
if "!FULL!"=="1" (
    echo  Mode: full -- bin and installer executables are removed too
) else (
    echo  Mode: default -- bin and installer executables are preserved
    echo        ^(run "%~nx0 --all" to remove them as well^)
)
echo ========================================================

echo.
echo --- [1/6] Build directories ---
for /d %%D in ("%ROOT%build*") do call :remove_dir "%%~fD" "%%~nxD"
for /d %%D in ("%ROOT%cmake-build-*") do call :remove_dir "%%~fD" "%%~nxD"

echo.
echo --- [2/6] Intermediate directories ---
for %%D in (obj lib out publish packages .vs) do call :remove_dir "%ROOT%%%D" "%%D"

echo.
echo --- [3/6] Legacy per-project directories and stray files ---
for %%P in (src tests) do (
    for %%D in (Debug Release x64 x86 ARM64 obj) do call :remove_dir "%ROOT%%%P\%%D" "%%P\%%D"
)
for %%P in (src tests) do (
    for %%E in (aps obj pdb ilk exp tlog) do (
        if exist "%ROOT%%%P\*.%%E" (
            echo [FILE] Removing %%P\*.%%E...
            del /f /q "%ROOT%%%P\*.%%E" >nul 2>nul
            if exist "%ROOT%%%P\*.%%E" (
                echo [WARN] Could not remove all %%P\*.%%E ^(file in use?^)
                set "FAILED=1"
            )
        )
    )
)

echo.
echo --- [4/6] Python caches ---
for /d /r "%ROOT%tools" %%D in (__pycache__) do call :remove_dir "%%~fD" "%%~fD"

echo.
echo --- [5/6] Stray intermediate files in project root ---
set "ROOT_EXTS=obj aps pch ipch tlog idb ilk exp pdb lib tmp d suo user opensdf sdf VC.db VC.opendb"
if "!FULL!"=="1" set "ROOT_EXTS=!ROOT_EXTS! exe dll"
for %%E in (!ROOT_EXTS!) do (
    if exist "%ROOT%*.%%E" (
        echo [FILE] Removing *.%%E from project root...
        del /f /q "%ROOT%*.%%E" >nul 2>nul
        if exist "%ROOT%*.%%E" (
            echo [WARN] Could not remove all *.%%E ^(file in use?^)
            set "FAILED=1"
        )
    )
)
if exist "%ROOT%release_notes.md" (
    echo [FILE] Removing release_notes.md...
    del /f /q "%ROOT%release_notes.md" >nul 2>nul
    if exist "%ROOT%release_notes.md" (
        echo [WARN] Could not remove release_notes.md ^(file in use?^)
        set "FAILED=1"
    )
)

if "!FULL!"=="1" (
    echo.
    echo --- [6/6] Binaries and installers ^(--all^) ---
    call :remove_dir "%ROOT%bin" "bin"
    if exist "%ROOT%installer\Popup-Desktop-Folders-Installer_*.exe" (
        echo [FILE] Removing installer\Popup-Desktop-Folders-Installer_*.exe...
        del /f /q "%ROOT%installer\Popup-Desktop-Folders-Installer_*.exe" >nul 2>nul
        if exist "%ROOT%installer\Popup-Desktop-Folders-Installer_*.exe" (
            echo [WARN] Could not remove all installer executables ^(file in use?^)
            set "FAILED=1"
        )
    )
)

echo.
echo ========================================================
if "!FAILED!"=="1" (
    echo  Clean finished with warnings: some items could not be removed.
    echo  Close the running application or IDE and run clean.cmd again.
) else (
    echo  Clean completed successfully!
)
echo ========================================================

set "RC=0"
if "!FAILED!"=="1" set "RC=1"
endlocal & exit /b %RC%

:: ---------------------------------------------------------------------------
:: Subroutines
:: ---------------------------------------------------------------------------

:remove_dir
:: %~1 = full path of directory, %~2 = display name
if not exist "%~1\" exit /b 0
echo [DIR]  Removing %~2...
attrib -r -s -h "%~1" /s /d >nul 2>nul
rd /s /q "%~1" >nul 2>nul
if exist "%~1\" (
    echo [WARN] Could not fully remove %~2 ^(file in use?^)
    set "FAILED=1"
)
exit /b 0

:help
echo Usage: %~nx0 [--all]
echo.
echo Removes build artifacts from the project folder (the folder containing
echo this script). Run it from anywhere; it always cleans its own folder.
echo.
echo   - build\ and cmake-build-* build directories
echo   - intermediate directories: lib, obj, out, publish, packages, .vs
echo   - legacy Debug/Release/x64/x86/ARM64/obj folders under src\ and tests\
echo   - Python __pycache__ folders under tools\
echo   - stray intermediate files (*.obj, *.aps, *.pdb, ...) in the project
echo     root and in src\ and tests\, plus release_notes.md
echo.
echo Preserved by default: bin\ with the built executables and the installer
echo executables in installer\.
echo.
echo Options:
echo   --all            Also remove bin\, the installer executables in
echo                    installer\, and stray *.exe / *.dll files in the root.
echo   -h, --help, /?   Show this help.
echo.
echo Never touched: sources, .git, .idea, .agent, CMakeUserPresets.json.
endlocal
exit /b 0
