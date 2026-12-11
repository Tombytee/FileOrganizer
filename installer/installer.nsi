; Per-user installer: no administrator rights needed.
Unicode True
!include "MUI2.nsh"
!include "x64.nsh"
!include "FileFunc.nsh"
!ifndef VERSION
  !define VERSION "0.0.0"
!endif
!define APP "File Organizer"
!define UNKEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\FileOrganizer"
Name "${APP}"
OutFile "..\dist\FileOrganizer-Setup.exe"
InstallDir "$LOCALAPPDATA\Programs\FileOrganizer"
RequestExecutionLevel user
SetCompressor /SOLID lzma
ManifestDPIAware true
ManifestSupportedOS Win10
VIProductVersion "${VERSION}.0"
VIAddVersionKey "ProductName" "${APP}"
VIAddVersionKey "FileDescription" "${APP} Setup"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" "${APP}"

!define MUI_ICON "..\res\app.ico"
!define MUI_UNICON "..\res\app.ico"
!define MUI_FINISHPAGE_RUN "$INSTDIR\FileOrganizer.exe"
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

!macro RequireClosed ID
  retry_${ID}:
  FindWindow $0 "FileOrganizerMainWindow"
  StrCmp $0 0 done_${ID}
  MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "Please close ${APP} first." /SD IDCANCEL IDRETRY retry_${ID}
  Abort
  done_${ID}:
!macroend

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_ICONSTOP "${APP} needs 64-bit Windows 10 or 11." /SD IDOK
    Abort
  ${EndIf}
FunctionEnd

Section "Install"
  ; started by the app's own updater: give the old process a moment to exit and release its file
  ${GetParameters} $R0
  ClearErrors
  ${GetOptions} $R0 "/UPDATE" $R1
  ${IfNot} ${Errors}
    StrCpy $R2 0
    ${While} $R2 < 40
      ${IfNot} ${FileExists} "$INSTDIR\FileOrganizer.exe"
        ${Break}
      ${EndIf}
      ClearErrors
      FileOpen $0 "$INSTDIR\FileOrganizer.exe" a
      ${IfNot} ${Errors}
        FileClose $0
        ${Break}
      ${EndIf}
      Sleep 500
      IntOp $R2 $R2 + 1
    ${EndWhile}
  ${EndIf}
  !insertmacro RequireClosed install
  SetOutPath "$INSTDIR"
  File "..\build\FileOrganizer.exe"
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  CreateShortcut "$DESKTOP\${APP}.lnk" "$INSTDIR\FileOrganizer.exe"
  CreateDirectory "$SMPROGRAMS\${APP}"
  CreateShortcut "$SMPROGRAMS\${APP}\${APP}.lnk" "$INSTDIR\FileOrganizer.exe"
  CreateShortcut "$SMPROGRAMS\${APP}\Uninstall ${APP}.lnk" "$INSTDIR\Uninstall.exe"
  WriteRegStr HKCU "${UNKEY}" "DisplayName" "${APP}"
  WriteRegStr HKCU "${UNKEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${UNKEY}" "DisplayIcon" "$INSTDIR\FileOrganizer.exe"
  WriteRegStr HKCU "${UNKEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${UNKEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegStr HKCU "${UNKEY}" "QuietUninstallString" '"$INSTDIR\Uninstall.exe" /S'
  WriteRegDWORD HKCU "${UNKEY}" "NoModify" 1
  WriteRegDWORD HKCU "${UNKEY}" "NoRepair" 1
  ; right-click menu on folders and on folder backgrounds (per user, no admin needed)
  WriteRegStr HKCU "Software\Classes\Directory\shell\FileOrganizer" "" "Organize with File Organizer"
  WriteRegStr HKCU "Software\Classes\Directory\shell\FileOrganizer" "Icon" "$INSTDIR\FileOrganizer.exe"
  WriteRegStr HKCU "Software\Classes\Directory\shell\FileOrganizer\command" "" '"$INSTDIR\FileOrganizer.exe" "%1"'
  WriteRegStr HKCU "Software\Classes\Directory\Background\shell\FileOrganizer" "" "Organize this folder with File Organizer"
  WriteRegStr HKCU "Software\Classes\Directory\Background\shell\FileOrganizer" "Icon" "$INSTDIR\FileOrganizer.exe"
  WriteRegStr HKCU "Software\Classes\Directory\Background\shell\FileOrganizer\command" "" '"$INSTDIR\FileOrganizer.exe" "%V"'
  SectionGetSize 0 $0
  WriteRegDWORD HKCU "${UNKEY}" "EstimatedSize" $0
  ${GetParameters} $R0
  ClearErrors
  ${GetOptions} $R0 "/RESTART" $R1
  ${IfNot} ${Errors}
    Exec '"$INSTDIR\FileOrganizer.exe"'
  ${EndIf}
SectionEnd

; Removes only what the installer created. Undo history and the user's files are left alone.
Section "Uninstall"
  !insertmacro RequireClosed uninstall
  Delete "$INSTDIR\FileOrganizer.exe"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"
  Delete "$DESKTOP\${APP}.lnk"
  Delete "$SMPROGRAMS\${APP}\${APP}.lnk"
  Delete "$SMPROGRAMS\${APP}\Uninstall ${APP}.lnk"
  RMDir "$SMPROGRAMS\${APP}"
  DeleteRegKey HKCU "${UNKEY}"
  DeleteRegKey HKCU "Software\FileOrganizer"
  DeleteRegKey HKCU "Software\Classes\Directory\shell\FileOrganizer"
  DeleteRegKey HKCU "Software\Classes\Directory\Background\shell\FileOrganizer"
SectionEnd
