; MViewer.nsi - M11.3 Release Engineering
;
; NSIS installer for MViewer. Expects a pre-deployed application directory
; (produced by scripts/package_portable.ps1 staging: MViewer.exe + Qt DLLs +
; plugins + VC runtime). Run from repo root:
;
;   makensis /DAPP_DIR=dist\staging\MViewer /DVERSION=0.11.0 /DVI_VERSION=0.11.0.0 installer\MViewer.nsi
;
; Output: dist\MViewer-<version>-Setup.exe

!define APPNAME "MViewer"
!ifndef VERSION
  !error "VERSION is required (pass the release display version)"
!endif
!ifndef VI_VERSION
  !error "VI_VERSION is required as four numeric components (X.X.X.X)"
!endif
!ifndef APP_DIR
  !define APP_DIR "dist\staging\MViewer"
!endif
!ifndef OUTFILE
  !define OUTFILE "dist\MViewer-${VERSION}-Setup.exe"
!endif

Name "${APPNAME} ${VERSION}"
OutFile "${OUTFILE}"
Icon "..\resources\mviewer.ico"
UninstallIcon "..\resources\mviewer.ico"
InstallDir "$PROGRAMFILES64\${APPNAME}"
InstallDirRegKey HKLM "Software\${APPNAME}" "InstallDir"

RequestExecutionLevel admin
Unicode True

!include "LogicLib.nsh"
!include "WinMessages.nsh"

VIProductVersion "${VI_VERSION}"
VIAddVersionKey "ProductName" "${APPNAME}"
VIAddVersionKey "CompanyName" "MViewer contributors"
VIAddVersionKey "FileVersion" "${VI_VERSION}"
VIAddVersionKey "ProductVersion" "${VI_VERSION}"
VIAddVersionKey "LegalCopyright" "(c) MViewer contributors"
VIAddVersionKey "FileDescription" "${APPNAME} installer"

Page directory
Page instfiles

UninstPage uninstConfirm
UninstPage instfiles

Section "Install"
  SetOutPath "$INSTDIR"
  ; Clean stale Qt6 DLLs and plugin folders before deploying so upgrades from
  ; Qt 6.8/6.11/6.12.0 cannot leave mismatched binaries next to 6.12.1
  ; (QTBUG-152918 breaks forward ABI compatibility between 6.12.0 and 6.12.1).
  Delete "$INSTDIR\Qt6*.dll"
  RMDir /r "$INSTDIR\platforms"
  RMDir /r "$INSTDIR\imageformats"
  RMDir /r "$INSTDIR\sqldrivers"
  RMDir /r "$INSTDIR\styles"
  RMDir /r "$INSTDIR\tls"
  RMDir /r "$INSTDIR\generic"
  RMDir /r "$INSTDIR\iconengines"
  RMDir /r "$INSTDIR\networkinformation"
  ; Deploy the entire pre-built app directory verbatim.
  File /r "${APP_DIR}\*.*"

  ; Shortcuts. On upgrade, delete any existing .lnk first (both the per-user
  ; and all-users locations) so Explorer does not keep showing the icon it
  ; cached for the old shortcut, then recreate them with an explicit icon.
  SetShellVarContext all
  Delete "$SMPROGRAMS\${APPNAME}\${APPNAME}.lnk"
  Delete "$SMPROGRAMS\${APPNAME}\Uninstall ${APPNAME}.lnk"
  Delete "$DESKTOP\${APPNAME}.lnk"
  SetShellVarContext current
  Delete "$SMPROGRAMS\${APPNAME}\${APPNAME}.lnk"
  Delete "$SMPROGRAMS\${APPNAME}\Uninstall ${APPNAME}.lnk"
  Delete "$DESKTOP\${APPNAME}.lnk"

  ; Start-menu shortcut
  CreateDirectory "$SMPROGRAMS\${APPNAME}"
  CreateShortcut "$SMPROGRAMS\${APPNAME}\${APPNAME}.lnk" "$INSTDIR\MViewer.exe" "" "$INSTDIR\MViewer.exe" 0
  CreateShortcut "$SMPROGRAMS\${APPNAME}\Uninstall ${APPNAME}.lnk" "$INSTDIR\Uninstall.exe" "" "$INSTDIR\Uninstall.exe" 0

  ; Desktop shortcut
  CreateShortcut "$DESKTOP\${APPNAME}.lnk" "$INSTDIR\MViewer.exe" "" "$INSTDIR\MViewer.exe" 0

  ; ── P2 #⑩: File associations ────────────────────────────────────────
  ; Native workspace/project associations. These extensions are the only
  ; serialized document formats understood by the application.
  WriteRegStr HKCR ".mvws" "" "MViewer.Workspace"
  WriteRegStr HKCR "MViewer.Workspace" "" "MViewer Workspace"
  WriteRegStr HKCR "MViewer.Workspace\DefaultIcon" "" "$INSTDIR\MViewer.exe,0"
  WriteRegStr HKCR "MViewer.Workspace\shell\open\command" "" '"$INSTDIR\MViewer.exe" "%1"'
  WriteRegStr HKCR ".mvws\OpenWithProgids" "MViewer.Workspace" ""
  WriteRegStr HKCR ".mvproj" "" "MViewer.Project"
  WriteRegStr HKCR "MViewer.Project" "" "MViewer Project"
  WriteRegStr HKCR "MViewer.Project\DefaultIcon" "" "$INSTDIR\MViewer.exe,0"
  WriteRegStr HKCR "MViewer.Project\shell\open\command" "" '"$INSTDIR\MViewer.exe" "%1"'
  WriteRegStr HKCR ".mvproj\OpenWithProgids" "MViewer.Project" ""

  ; Register common image extensions for Open-With context menu
  !macro AssocExt ext
    WriteRegStr HKCR "MViewer.${ext}" "" "MViewer Image (.${ext})"
    WriteRegStr HKCR "MViewer.${ext}\shell\open" "FriendlyAppName" "MViewer"
    WriteRegStr HKCR "MViewer.${ext}\shell\open\command" "" '"$INSTDIR\MViewer.exe" "%1"'
    WriteRegStr HKCR ".${ext}\OpenWithProgids" "MViewer.${ext}" ""
  !macroend
  !insertmacro AssocExt "jpg"
  !insertmacro AssocExt "jpeg"
  !insertmacro AssocExt "png"
  !insertmacro AssocExt "bmp"
  !insertmacro AssocExt "tif"
  !insertmacro AssocExt "tiff"
  !insertmacro AssocExt "webp"
  !insertmacro AssocExt "cr2"
  !insertmacro AssocExt "nef"
  !insertmacro AssocExt "arw"
  !insertmacro AssocExt "dng"
  !insertmacro AssocExt "raf"
  !insertmacro AssocExt "rw2"
  !insertmacro AssocExt "orf"
  !insertmacro AssocExt "raw"
  ; Refresh shell associations and shortcut/file icons (SHCNE_ASSOCCHANGED).
  ; Run in silent mode too: silent upgrades also need the icon refresh.
  System::Call 'shell32.dll::SHChangeNotify(i 0x08000000, i 0, i 0, i 0)'

  ; Uninstaller
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  WriteRegStr HKLM "Software\${APPNAME}" "InstallDir" "$INSTDIR"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}" "DisplayName" "${APPNAME}"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}" "UninstallString" "$INSTDIR\Uninstall.exe"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}" "DisplayVersion" "${VERSION}"
  WriteRegDWORD HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}" "NoModify" 1
  WriteRegDWORD HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}" "NoRepair" 1
SectionEnd

Section "Uninstall"
  RMDir /r "$INSTDIR"
  Delete "$SMPROGRAMS\${APPNAME}\${APPNAME}.lnk"
  Delete "$SMPROGRAMS\${APPNAME}\Uninstall ${APPNAME}.lnk"
  RMDir "$SMPROGRAMS\${APPNAME}"
  Delete "$DESKTOP\${APPNAME}.lnk"
  ; Remove file associations
  DeleteRegKey HKCR ".mvws"
  DeleteRegKey HKCR ".mvproj"
  DeleteRegKey HKCR "MViewer.Workspace"
  DeleteRegKey HKCR "MViewer.Project"
  ; Legacy pre-M51 registration. MViewer never reads .mviewer; remove only
  ; the obsolete association on uninstall so upgrades do not leave a ghost.
  DeleteRegKey HKCR ".mviewer"
  !macro UnassocExt ext
    DeleteRegKey HKCR "MViewer.${ext}"
    DeleteRegValue HKCR ".${ext}\OpenWithProgids" "MViewer.${ext}"
  !macroend
  !insertmacro UnassocExt "jpg"
  !insertmacro UnassocExt "jpeg"
  !insertmacro UnassocExt "png"
  !insertmacro UnassocExt "bmp"
  !insertmacro UnassocExt "tif"
  !insertmacro UnassocExt "tiff"
  !insertmacro UnassocExt "webp"
  !insertmacro UnassocExt "cr2"
  !insertmacro UnassocExt "nef"
  !insertmacro UnassocExt "arw"
  !insertmacro UnassocExt "dng"
  !insertmacro UnassocExt "raf"
  !insertmacro UnassocExt "rw2"
  !insertmacro UnassocExt "orf"
  !insertmacro UnassocExt "raw"
  DeleteRegKey HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}"
  DeleteRegKey HKLM "Software\${APPNAME}"
  ; Same shell refresh the install path does: without it Explorer keeps the
  ; stale icons and the removed associations look still-registered.
  System::Call 'shell32.dll::SHChangeNotify(i 0x08000000, i 0, i 0, i 0)'
SectionEnd
