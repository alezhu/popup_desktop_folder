XPStyle on

!include "LogicLib.nsh"
!include "x64.nsh"
!include "nsProcess.nsh"
; Version.nsh lives in the repository root, one level above this script.
!addincludedir ".."
!include "Version.nsh"

; Per-user installer: no elevation. The install dir, Start menu shortcut,
; uninstall key and autostart entry all live in the current user's
; profile/hive (the app itself only uses HKCU settings).
RequestExecutionLevel user

; One script builds both installers; the architecture is selected at compile
; time: makensis /DARCH=x86 installer.nsi | makensis /DARCH=x64 installer.nsi
!ifndef ARCH
!error "ARCH is not defined: pass /DARCH=x86 or /DARCH=x64 to makensis"
!endif
!if ${ARCH} != "x86"
!if ${ARCH} != "x64"
!error "ARCH must be x86 or x64, got '${ARCH}'"
!endif
!endif

!define VERSION "${VERSION_STRING}"
!define DISPLAY_NAME "Popup Desktop Folders"
!define EXE32 "PopupDesktopFolders.exe"
!define EXE64 "PopupDesktopFolders64.exe"
!define UNINSTALLER_NAME "uninstaller.exe"
!define REG_UNINSTALL_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall"
!define REG_RUN_KEY "Software\Microsoft\Windows\CurrentVersion\Run"

!if ${ARCH} == "x64"
!define EXE "${EXE64}"
!else
!define EXE "${EXE32}"
!endif

; Directory with the built binaries (relative to this script). Override with
; /DSOURCE_DIR=<path> to package a build that is not in bin\Release\.
!ifndef SOURCE_DIR
!define SOURCE_DIR "..\bin\Release"
!endif

Name "${DISPLAY_NAME} Installer"
OutFile "Popup-Desktop-Folders-Installer_${VERSION}-${ARCH}.exe"
Icon "..\src\app.ico"

InstallDir "$LOCALAPPDATA\Programs\${DISPLAY_NAME}"

VIProductVersion "${VERSION_STRING}.0"
VIAddVersionKey "CompanyName" "alezhu"
VIAddVersionKey "FileDescription" "${DISPLAY_NAME} Installer (${ARCH})"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "ProductName" "${DISPLAY_NAME}"
VIAddVersionKey "ProductVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" "Copyright (C) 2026 Alexandr Zhuravlev"

Var FULLPATH

!macro KillExe UN
Function ${UN}KillExe
    Exch $0
    Push $R0
    DetailPrint "Searching process: $0"
    nsProcess::_FindProcess "$0"
    Pop $R0
    ${If} $R0 = 0
        DetailPrint "Found. Close process:$0"
        nsProcess::_CloseProcess "$0"
        Pop $R0

    ${EndIf}
    Pop $R0
    Pop $0
FunctionEnd
!macroend

!insertmacro KillExe ""
!insertmacro KillExe un.

!macro UninstallExisting exitcode uninstcommand
Push `${uninstcommand}`
Call UninstallExisting
Pop ${exitcode}
!macroend

Function UninstallExisting
Exch $1 ; uninstcommand
Push $2 ; Uninstaller
Push $3 ; Len
StrCpy $3 ""
StrCpy $2 $1 1
StrCmp $2 '"' qloop sloop
sloop:
	StrCpy $2 $1 1 $3
	IntOp $3 $3 + 1
	StrCmp $2 "" +2
	StrCmp $2 ' ' 0 sloop
	IntOp $3 $3 - 1
	Goto run
qloop:
	StrCmp $3 "" 0 +2
	StrCpy $1 $1 "" 1 ; Remove initial quote
	IntOp $3 $3 + 1
	StrCpy $2 $1 1 $3
	StrCmp $2 "" +2
	StrCmp $2 '"' 0 qloop
run:
	StrCpy $2 $1 $3 ; Path to uninstaller
	StrCpy $1 161 ; ERROR_BAD_PATHNAME
	GetFullPathName $3 "$2\.." ; $InstDir
	IfFileExists "$2" 0 +4
    DetailPrint "Uninstalling previous version..."
	ExecWait '"$2" /S _?=$3' $1 ; This assumes the existing uninstaller is a NSIS uninstaller, other uninstallers don't support /S nor _?=
	IntCmp $1 0 "" fail fail ; Don't delete the installer if it was aborted
    DetailPrint "Done"
	Delete "$2" ; Delete the uninstaller
	RMDir "$3" ; Try to delete $InstDir
	RMDir "$3\.." ; (Optional) Try to delete the parent of $InstDir
    Return
fail:
    DetailPrint "Fail. =("
    Pop $3
    Pop $2
    Exch $1 ; exitcode
FunctionEnd

Function .onInit
    !if ${ARCH} == "x64"
    ${If} ${RunningX64}
    ${Else}
        MessageBox MB_OK|MB_ICONSTOP "${DISPLAY_NAME} (${ARCH}) requires 64-bit Windows.$\r$\nPlease use the x86 installer instead."
        Abort
    ${EndIf}
    !endif
FunctionEnd

Section
    ; Close a running copy so its files are not locked during the copy.
    Push "${EXE32}"
    Call KillExe
    Push "${EXE64}"
    Call KillExe
    ${nsProcess::Unload}

    SetOutPath $INSTDIR

    ReadRegStr $0 HKCU "${REG_UNINSTALL_KEY}\${DISPLAY_NAME}" "UninstallString"
    ${If} $0 != ""
        !insertmacro UninstallExisting $0 $0
    ${EndIf}

    WriteUninstaller "$INSTDIR\${UNINSTALLER_NAME}"

    File "${SOURCE_DIR}\${EXE}"
    File /r "${SOURCE_DIR}\locales"
    File "..\LICENSE"

    StrCpy $FULLPATH "$INSTDIR\${EXE}"

    CreateDirectory "$SMPROGRAMS\${DISPLAY_NAME}"
    CreateShortcut "$SMPROGRAMS\${DISPLAY_NAME}\${DISPLAY_NAME}.lnk" "$FULLPATH"


    Push $0
    StrCpy $0 "${REG_UNINSTALL_KEY}\${DISPLAY_NAME}"

    WriteRegStr HKCU $0 "DisplayName" "${DISPLAY_NAME}"
    WriteRegStr HKCU $0 "UninstallString" '"$INSTDIR\${UNINSTALLER_NAME}"'
    WriteRegStr HKCU $0 "DisplayIcon" '"$FULLPATH"'
    WriteRegStr HKCU $0 "Publisher" "alezhu"
    WriteRegStr HKCU $0 "DisplayVersion" "${VERSION}"

    Pop $0

    WriteRegStr HKCU "${REG_RUN_KEY}" "${DISPLAY_NAME}" '"$FULLPATH"'
    Exec '"$FULLPATH"'

SectionEnd

Section "Uninstall"
    DeleteRegValue HKCU "${REG_RUN_KEY}" "${DISPLAY_NAME}"

    Delete "$SMPROGRAMS\${DISPLAY_NAME}\*.lnk"
    RMDir "$SMPROGRAMS\${DISPLAY_NAME}"

    Push "${EXE32}"
    Call un.KillExe
    Push "${EXE64}"
    Call un.KillExe

    ${nsProcess::Unload}
    Push $0
    ${For} $0 1 10
       ${If} $0 > 1
         DetailPrint "Waiting unlock exe. Try: $0/10"
         Sleep 500
       ${EndIf}
        ClearErrors
        Delete "$INSTDIR\${EXE32}"
        Delete "$INSTDIR\${EXE64}"
        IfFileExists "$INSTDIR\${EXE}" next
        ${Break}
    next:
    ${Next}
    Pop $0

    Delete "$INSTDIR\locales\*.*"
    RMDir "$INSTDIR\locales"
    Delete "$INSTDIR\LICENSE"
    Delete "$INSTDIR\${UNINSTALLER_NAME}" ; delete self
    RMDir "$INSTDIR"
    DeleteRegKey HKCU "${REG_UNINSTALL_KEY}\${DISPLAY_NAME}"
SectionEnd
